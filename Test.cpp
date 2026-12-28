#include "poe_lootPicker.cpp"
#include <iostream>
#include <sstream>
#define CHECK(x) if(!(x)){std::cerr<<"Failed line "<<__LINE__<<": "<<#x<<"\n";return 1;}
using namespace loot;
using namespace PluginSDK;
using namespace PickMyLoot;
int main(){
    {
        CursorTravel path;
        std::mt19937 random(7),untouched=random;
        path.begin({10,20},{510,320},0,20,10,100,random);
        CHECK(path.duration==0 && path.position(100).x==510 && path.position(100).y==320 && random==untouched);
        int last=0;
        for(int level=1;level<=5;++level){
            path.begin({10,20},{510,320},level,0,-1,100,random);
            CHECK(path.duration>last && path.position(100).x==10);
            last=path.duration;
            auto middle=path.position(100+last/2);
            CHECK(middle.x>10 && middle.x<510 && middle.y>20 && middle.y<320);
            CHECK(path.position(100+last).x==510 && path.position(100+last).y==320);
        }
        bool dx=false,dy=false;
        for(int i=0;i<500;i++){
            path.begin({-100,20},{-510,320},5,8,2,100,random);
            CHECK(std::abs(path.end.x+510)<=4 && std::abs(path.end.y-320)<=2);
            dx|=path.end.x!=-510;dy|=path.end.y!=320;
        }
        CHECK(dx && dy);
        path.begin({12,15},{12,15},5,0,0,100,random);
        CHECK(path.duration==0);
    }
    {
        // Two clusters of labels, listed in the alternating order of their distance to the character.
        std::vector<Candidate> drops{{1,{400,300,200,30}},{2,{1500,300,200,30}},{3,{400,332,200,30}},
                                     {4,{1500,332,200,30}},{5,{604,300,200,30}},{6,{1500,364,200,30}}};
        std::vector<uint32_t> order;
        Box last;
        bool have=false;
        while(!drops.empty()){
            int i=chooseTarget(drops,have?&last:nullptr,0);
            CHECK(i>=0);
            order.push_back(drops[i].id);last=drops[i].box;have=true;
            drops.erase(drops.begin()+i);
            // The character walks: every label and the last click shift together.
            for(auto& d:drops){d.box.x-=60;d.box.y+=25;}
            last.x-=60;last.y+=25;
        }
        CHECK((order==std::vector<uint32_t>{1,3,5,2,4,6}));
        CHECK(chooseTarget({},&last,0)==-1);
        // A side-by-side label beats one further down although its centre is further away.
        std::vector<Candidate> two{{1,{100,220,200,30}},{2,{304,100,200,30}}};
        Box at{100,100,200,30};
        CHECK(chooseTarget(two,&at,0)==1 && chooseTarget(two,nullptr,0)==0);
        // An approach under way is not redirected. A vanished target is replaced.
        CHECK(chooseTarget(two,&at,1)==0 && chooseTarget(two,&at,9)==1);
        std::cout<<"PASS - neighbouring labels in a row, camera movement, stable target\n";
    }
    Config c;
    CHECK(c.valid() && c.preview);
    Modes m;
    std::vector<Drop> d{{1,123,4,50,50,"Chaos Orb"},{2,124,3,200,100,"Divine Orb"},{3,125,32,1,1,"Scroll"}};
    std::vector<Label> l{{5,55,50,"2xchaosorb"},{6,20,20,"scroll"}};
    {
        static bool show=true;
        static const char* shown="2x Chaos Orb";
        HostAbi host{};host.size_bytes=sizeof(host);host.version=PLUGIN_SDK_VERSION;
        host.ui.get_game_ui_root=[]()->uintptr_t{return 1;};
        host.ui.is_visible=[](uintptr_t addr){return int(addr!=2 || show);};
        host.ui.enumerate_children=[](uintptr_t addr,PsdkUiChildVisitorFn cb,void* u){
            if(addr==1){cb(2,0,u);cb(3,1,u);}
            if(addr==2)cb(4,0,u);
        };
        host.ui.get_text=[](uintptr_t addr,char* out,size_t n)->size_t{
            const char* text=addr==4?shown:addr==3?"Greater Chaos Orb":"";
            if(out && n>strlen(text))strcpy_s(out,n,text);
            return strlen(text)+1;
        };
        host.compute_screen_rects=[](const uintptr_t*,int n,PsdkScreenRectAbi* rect){
            for(int i=0;i<n;++i){auto& r=rect[i];r.ok=1;r.x=10;r.y=45;r.w=90;r.h=10;}
            return n;
        };
        struct TestPicker:PickMyLootPlugin {using PluginSDK::Plugin::ctx;}; TestPicker picker;
        host.prices.lookup_price=[](const char*,PriceResultAbi* out){
            out->found=1;out->chaos=9;strcpy_s(out->category,"currency");return 1;
        };
        PluginSDK_AttachHost(&picker,&host,".");
        PickMyLootConfig::Settings rules;rules.useRules=rules.valueFilterEnabled=true;
        rules.referenceCurrency=RefCurrency::Chaos;rules.valueThreshold=10;
        PriceBook mock;mock.BeginFrame(picker.ctx(),4,100);
        std::vector<GroundItem> sample(1);sample[0].englishName="Sample";
        MarkWanted(rules,mock,picker.ctx(),sample);CHECK(!sample[0].wanted);
        rules.valueTolerancePct=10;MarkWanted(rules,mock,picker.ctx(),sample);CHECK(sample[0].wanted);
        auto visible=loot::labels(picker.ctx(),d,1920,1080);
        CHECK(visible.size()==1 && visible.front().node==4 && visible.front().x==55);
        for(const auto& name:{"Trarthan Cannon","Falconer's Jacket"}){
            auto caption=std::string(name)+" (Tier 3)";
            if(caption.find('\'')!=std::string::npos)caption.replace(caption.find('\''),1,"\xe2\x80\x99");
            shown=caption.c_str();
            auto drops=d;drops[0].name=name;
            auto scanned=loot::labels(picker.ctx(),drops,1920,1080);
            CHECK(scanned.size()==1 && scanned[0].node==4);
            sample[0].baseName=name;sample[0].onScreen=true;sample[0].labelNode=0;
            AssignLabels(sample,scanned,1);
            CHECK(sample[0].labelNode==4 && labelMatches(shown,normalize(name)));
        }
        shown="2x Chaos Orb";
        CHECK(labelMatches("Rare name\nCannon (TIER 12)\r","cannon"));
        CHECK(!labelMatches("Greater Chaos Orb (Tier 3)","chaosorb"));
        CHECK(!labelMatches("Cannon (Tier 3) Corrupted","cannon"));
        CHECK(!labelMatches("Cannon (Tier X)","cannon"));
        std::cout<<"PASS - tiered equipment scan, assignment and final check\n";
        show=false;
        CHECK(loot::labels(picker.ctx(),d,1920,1080).empty());
        std::cout<<"PASS - SDK visible stack label, hidden parent, unrelated label and rectangle centre\n";
    }
    CHECK(!matches("greaterchaosorb","chaosorb") && matches("12chaosorb","chaosorb"));
    m.update(true,false,false);
    m.update(true,true,false);CHECK(m.automatic && m.blockedByEnemy(true));
    m.update(true,true,true);CHECK(m.holding && m.automatic && !m.blockedByEnemy(true));
    m.update(true,false,false);CHECK(m.automatic && m.blockedByEnemy(true));
    m.update(true,true,false);CHECK(!m.active());
    m.update(false,false,false);m.update(false,true,true);m.update(true,true,true);CHECK(!m.active());
    m.update(true,false,false);m.update(true,false,true);CHECK(m.holding && !m.automatic);
    m.update(true,false,false);CHECK(!m.active());
    CHECK(labelMatches("Rare name\n2x Chaos Orb","chaosorb") && !labelMatches("Greater Chaos Orb","chaosorb"));
    std::unordered_map<uint32_t,int> attempts;
    CHECK(!recordAttempt(attempts,1,2));CHECK(recordAttempt(attempts,1,2));CHECK(!recordAttempt(attempts,2,2));
    Entity monster{};monster.IsValid=true;monster.EntityType=EntityType::Monster;monster.CurrentHP=5;
    CHECK(PfGates::IsHostileMonster(monster));
    monster.EntityState=EntityState::MonsterFriendly;CHECK(!PfGates::IsHostileMonster(monster));
    PickMyLootConfig::Settings cfg;
    PriceBook prices;
    std::vector<GroundItem> items(2);
    items[0].englishName=items[0].baseName="Chaos Orb";items[0].onScreen=true;items[0].id=1;
    items[1]=items[0];items[1].id=2;items[1].screenX=160;
    AssignLabels(items,l,1);CHECK(items[0].labelNode==5 && !items[1].labelNode);
    MarkWanted(cfg,prices,nullptr,items);CHECK(items[0].wanted && items[1].wanted);
    cfg.useRules=true;MarkWanted(cfg,prices,nullptr,items);CHECK(!items[0].wanted);
    cfg.SetNameEnabled("Chaos Orb",true);MarkWanted(cfg,prices,nullptr,items);CHECK(items[0].wanted);
    cfg.holdKey='J';cfg.toggleKey='K';cfg.maxAttempts=4;
    auto dir=std::filesystem::temp_directory_path()/("loot-test-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64()));
    std::filesystem::create_directories(dir);
    std::ofstream(dir/"picker.ini")<<"31 220 0 55 116 1 0 3\n";
    PickMyLootConfig::Settings migrated;migrated.Load(dir);
    CHECK(migrated.maxAttempts==3 && migrated.holdKey==116 && migrated.toggleKey!=116 && !migrated.preview && migrated.pickupRange==31);
    CHECK(migrated.humanizer==0 && cfg.humanizer==0);
    cfg.humanizer=9;cfg.Clamp();CHECK(cfg.humanizer==5);
    CHECK(cfg.Save(dir));PickMyLootConfig::Settings restored;restored.Load(dir);
    CHECK(restored.humanizer==5);
    CHECK(restored.useRules && restored.NameEnabled("Chaos Orb") && restored.holdKey=='J' && restored.toggleKey=='K' && restored.maxAttempts==4);
    std::cout<<"PASS - hold override, toggle edges, enemy gate, labels, optional rules and saved bindings\n";
    std::mt19937 rng{1};
    c.range=2;c.maxAttempts=10;
    c.low=47;c.high=153;
    for(int i=0;i<1000;i++){int ms=c.delay(rng);CHECK(ms>=297 && ms<=403);}
    c.random=false;CHECK(c.delay(rng)==250);
    std::stringstream s;c.write(s);Config loaded;loaded.read(s);
    CHECK(loaded.range==2 && !loaded.random && loaded.low==47 && loaded.maxAttempts==10);
    std::istringstream legacy("2 250 0 100 6 1 0\n");loaded.read(legacy);
    CHECK(loaded.maxAttempts==2 && !loaded.preview);
    std::istringstream invalid("25 250 0 100 6 1 1 11");loaded.read(invalid);
    CHECK(loaded.maxAttempts==2 && loaded.range==2);
    std::istringstream bad("0 10 5 1 1 1 0");loaded.read(bad);CHECK(loaded.range==2);
    auto dll=LoadLibraryW(L"poe_lootPicker.dll");CHECK(dll && GetProcAddress(dll,"CreatePlugin"));
    FreeLibrary(dll);
    std::cout<<"PASS - name and stack matching, visibility, legacy timing, configuration and DLL loading\n";
}

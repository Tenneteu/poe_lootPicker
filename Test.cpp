#include "poe_lootPicker.cpp"
#include <iostream>
#include <sstream>
#define CHECK(x) if(!(x)){std::cerr<<"Failed line "<<__LINE__<<": "<<#x<<"\n";return 1;}
int main(){
    Config c;
    CHECK(c.valid() && c.preview);
    Planner p;
    std::vector<Drop> d{{1,123,4,50,50,"Chaos Orb"},{2,124,3,200,100,"Divine Orb"},{3,125,32,1,1,"Scroll"}};
    std::vector<Label> l{{5,55,50,"2xchaosorb"},{6,20,20,"scroll"}};
    CHECK(p.choose(d,l,1,0,c).drop.id==1);
    CHECK(!p.choose(d,{},1,0,c).drop.id);
    {
        static bool show=true;
        HostAbi host{};host.size_bytes=sizeof(host);host.version=PLUGIN_SDK_VERSION;
        host.ui.get_game_ui_root=[]()->uintptr_t{return 1;};
        host.ui.is_visible=[](uintptr_t addr){return int(addr!=2 || show);};
        host.ui.enumerate_children=[](uintptr_t addr,PsdkUiChildVisitorFn cb,void* u){
            if(addr==1){cb(2,0,u);cb(3,1,u);}
            if(addr==2)cb(4,0,u);
        };
        host.ui.get_text=[](uintptr_t addr,char* out,size_t n)->size_t{
            const char* text=addr==4?"2x Chaos Orb":addr==3?"Greater Chaos Orb":"";
            if(out && n>strlen(text))strcpy_s(out,n,text);
            return strlen(text)+1;
        };
        host.compute_screen_rects=[](const uintptr_t*,int n,PsdkScreenRectAbi* rect){
            for(int i=0;i<n;++i){auto& r=rect[i];r.ok=1;r.x=10;r.y=45;r.w=90;r.h=10;}
            return n;
        };
        Picker picker;
        PluginSDK_AttachHost(&picker,&host,".");
        auto visible=picker.labels(d,1920,1080);
        CHECK(visible.size()==1 && visible.front().node==4 && visible.front().x==55);
        show=false;
        CHECK(picker.labels(d,1920,1080).empty());
        std::cout<<"PASS - SDK visible stack label, hidden parent, unrelated label and rectangle centre\n";
    }
    CHECK(!matches("greaterchaosorb","chaosorb") && matches("12chaosorb","chaosorb"));
    l.push_back({7,200,100,"divineorb"});
    CHECK(p.choose(d,l,1,0,c).drop.id==2);
    p.attempted(2,100,c);
    CHECK(p.next>=350 && p.next<=450 && p.choose(d,l,1,200,c).drop.id==1);
    CHECK(p.choose(d,l,1,1100,c).drop.id==2);
    CHECK(c.maxAttempts==2);
    p.attempted(2,1100,c);
    p.enterArea(0);
    CHECK(p.choose(d,l,1,90000,c).drop.id==1);
    auto twins=d;
    twins.push_back({4,126,2,225,100,"Divine Orb"});
    CHECK(p.choose(twins,l,1,90000,c).drop.id==1);
    auto labels=l;labels.push_back({8,225,100,"divineorb"});
    CHECK(p.choose(twins,labels,1,90000,c).drop.id==4);
    p.enterArea(1);
    CHECK(p.choose(d,l,1,90001,c).drop.id==2);
    c.maxAttempts=1;
    p.attempted(2,90001,c);
    CHECK(p.choose(d,l,1,95000,c).drop.id==1);
    c.maxAttempts=10;CHECK(c.valid());
    std::cout<<"PASS - attempt limits, area changes and independent identical drops\n";
    c.range=2;CHECK(!p.choose(d,l,1,0,c).drop.id);
    c.low=47;c.high=153;
    for(int i=0;i<1000;i++){int ms=c.delay(p.rng);CHECK(ms>=297 && ms<=403);}
    c.random=false;CHECK(c.delay(p.rng)==250);
    std::stringstream s;c.write(s);Config loaded;loaded.read(s);
    CHECK(loaded.range==2 && !loaded.random && loaded.low==47 && loaded.maxAttempts==10);
    std::istringstream legacy("2 250 0 100 6 1 0\n");loaded.read(legacy);
    CHECK(loaded.maxAttempts==2 && !loaded.preview);
    std::istringstream invalid("25 250 0 100 6 1 1 11");loaded.read(invalid);
    CHECK(loaded.maxAttempts==2 && loaded.range==2);
    std::istringstream bad("0 10 5 1 1 1 0");loaded.read(bad);CHECK(loaded.range==2);
    auto dll=LoadLibraryW(L"poe_lootPicker.dll");CHECK(dll && GetProcAddress(dll,"CreatePlugin"));
    FreeLibrary(dll);
    std::cout<<"PASS - name and stack matching, visibility, range, ordering, retries, timing, configuration and DLL loading\n";
}

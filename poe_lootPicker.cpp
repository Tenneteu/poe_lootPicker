#include "Picker.h"
#include "plugin_sdk/PluginSDK.h"
#include "imgui/imgui.h"
#pragma comment(lib,"user32.lib")
using namespace PluginSDK;
using namespace loot;
namespace {
bool down(int key){return (GetAsyncKeyState(key)&0x8000)!=0;}
bool manual(){
    return down(VK_LBUTTON)||down(VK_RBUTTON)||down(VK_CONTROL)||down(VK_SHIFT)||down(VK_MENU);
}
std::string keyName(int v){
    if(v==4)return "Middle mouse";
    if(v==5)return "Mouse 4";
    if(v==6)return "Mouse 5";
    if(v>=112)return "F"+std::to_string(v-111);
    return std::string(1,char(v));
}
struct Picker final : Plugin {
    const char* GetName()const override{return "Loot Picker";}
    bool WantsOverlay()const override{return true;}
    Config cfg;
    Planner plan;
    Time checkAt=0,aimedAt=0,scanAt=0;
    uint64_t area=0;
    bool held=false,bind=false,waitRelease=false,dirty=false;
    POINT aim{},origin{};
    bool moved=false;
    Pick pending{};
    std::string status="Ready";
    int count=0,found=0,visible=0;
    void OnEnable(bool) override {
        if(auto dir=DirectoryPath();!dir.empty()){
            std::ifstream in(dir/"picker.ini");
            cfg.read(in);
        }
        waitRelease=true;
    }
    void SaveSettings() override {
        auto dir=DirectoryPath();
        if(!dirty || dir.empty())return;
        std::ofstream out(dir/"picker.ini");
        cfg.write(out);out.close();dirty=!out;
    }
    void reset() {
        if(moved) {
            POINT p{};
            if(GetCursorPos(&p) && p.x==aim.x && p.y==aim.y && !manual() &&
               ctx()->Game.GetGameWindow()==GetForegroundWindow())SetCursorPos(origin.x,origin.y);
        }
        moved=held=false;pending={};checkAt=scanAt=0;
    }
    void OnDisable() override {reset();SaveSettings();}
    void DrawSettings()override {
        if(!ctx()->ImGuiContext)return;
        ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
        ImGui::TextUnformatted("Visible loot   /   Hold to pick up, release to stop");
        ImGui::TextWrapped("Keep item labels visible and disable other pickup tools. Preview marks the next label without moving the cursor.");
        auto caption=bind?std::string("Press a letter, F-key or mouse button 3-5. Esc cancels"):("Hold key: "+keyName(cfg.key));
        if(ImGui::Button(caption.c_str()))bind=!bind;
        if(bind) {
            if(down(VK_ESCAPE))bind=false;
            for(int key=4;bind && key<=123;++key){
                auto copy=cfg;copy.key=key;
                if(copy.valid() && down(key)){cfg=copy;bind=false;waitRelease=dirty=true;}
            }
        }
        dirty|=ImGui::Checkbox("Preview only",&cfg.preview);
        dirty|=ImGui::SliderInt("Max attempts per item",&cfg.maxAttempts,1,10,"%d",ImGuiSliderFlags_AlwaysClamp);
        ImGui::TextWrapped("Items still on the ground after this many clicks require manual pickup. Counts reset on area change.");
        dirty|=ImGui::SliderInt("Pickup range",&cfg.range,1,100,"%d grid units",ImGuiSliderFlags_AlwaysClamp);
        dirty|=ImGui::SliderInt("Pickup interval",&cfg.interval,100,2000,"%d ms",ImGuiSliderFlags_AlwaysClamp);
        dirty|=ImGui::Checkbox("Add random delay",&cfg.random);
        ImGui::BeginDisabled(!cfg.random);
        if(ImGui::SliderInt("Minimum extra delay",&cfg.low,0,1500,"%d ms",ImGuiSliderFlags_AlwaysClamp)){
            cfg.high=std::max(cfg.low,cfg.high);dirty=true;
        }
        if(ImGui::SliderInt("Maximum extra delay",&cfg.high,0,1500,"%d ms",ImGuiSliderFlags_AlwaysClamp)){
            cfg.low=std::min(cfg.low,cfg.high);dirty=true;
        }
        ImGui::EndDisabled();
        ImGui::Text("Click spacing: %d - %d ms minimum, plus scan time",
            cfg.interval+(cfg.random?cfg.low:0),cfg.interval+(cfg.random?cfg.high:0));
        ImGui::Text("Last scan: %d nearby, %d label matches, %d clicks",found,visible,count);
        ImGui::TextWrapped("%s",status.c_str());
        if(dirty && !ImGui::IsAnyItemActive())SaveSettings();
    }
    bool blocked(HWND window)const {
        auto& g=ctx()->Game;
        return !window || window!=GetForegroundWindow() || !g.IsInGame() || !g.IsForeground() ||
            g.IsMenuVisible() || g.IsHostAutomationActive() || manual();
    }
    bool panel()const {
        auto& c=*ctx();
        if(c.Game.EnumerateStashTabs(StashDomain::Own).IsOpen() ||
           c.Game.EnumerateStashTabs(StashDomain::Guild).IsOpen())return true;
        if(auto a=c.Atlas.GetPanel();a && c.Ui.IsVisible(a))return true;
        for(auto& inv:c.Inventory.GetAll())if(inv.Grid.Valid && inv.TotalBoxesX*inv.TotalBoxesY>=40)return true;
        return c.Inventory.Get(PSDK_INVENTORY_ID_NPC_SHOP).Grid.Valid ||
            c.Inventory.Get(PSDK_INVENTORY_ID_RITUAL_SHOP).Grid.Valid;
    }
    std::vector<Drop> nearby(const Snapshot& s,float w,float h) {
        std::vector<Drop> out;
        for(auto& e:s.Entities){
            if(!e.Id || !e.Address || !e.IsValid || e.IsSleeping || !e.Components.HasWorldItem() ||
               e.EntityType!=EntityType::Item)continue;
            float d=std::hypot(e.GridPositionX-s.Player.GridPositionX,e.GridPositionY-s.Player.GridPositionY);
            float x,y;
            if(!(d<=cfg.range) || !ctx()->Render.WorldToScreen(e.WorldX,e.WorldY,e.WorldZ,x,y)
               || !(x>=0 && y>=0 && x<w && y<h))continue;
            if(e.Components.Targetable) {
                auto flags=ctx()->Components.ReadTargetable(e.Components.Targetable);
                if(flags.Valid && flags.HiddenFromPlayer)continue;
            }
            auto inner=ctx()->Entities.GetWorldItemInner(e.Address);
            if(!inner || !inner->IsValid || !inner->Address)continue;
            auto name=ctx()->Inventory.ReadItemBaseTypeName(inner->Address);
            if(!name.empty())out.push_back({e.Id,e.Address,d,x,y,name});
        }
        return out;
    }
    std::vector<Label> labels(const std::vector<Drop>& items,float w,float h) {
        auto& ui=ctx()->Ui;
        std::vector<Label> result;
        if(items.empty())return result;
        std::vector<uintptr_t> nodes;
        std::unordered_set<uintptr_t> seen;
        auto add=[&](uintptr_t n){
            if(n && nodes.size()<2400 && seen.insert(n).second && ui.IsVisible(n))nodes.push_back(n);
        };
        add(ui.GetGameUiRoot());
        for(size_t i=0;i<nodes.size() && nodes.size()<2400;++i)
            for(auto child:ui.GetChildren(nodes[i]))add(child);
        auto rects=ui.ComputeScreenRects(nodes);
        for(size_t i=0;i<nodes.size();++i){
            auto r=rects[i];
            if(!r.ok || r.w<=0 || r.h<=0 || r.w>w*.45f || r.h>h*.16f)continue;
            float x=r.x+r.w/2,y=r.y+r.h/2;
            if(!(x>=0 && y>=0 && x<w && y<h))continue;
            if(std::none_of(items.begin(),items.end(),[&](auto& d){return std::hypot(d.x-x,d.y-y)<220*h/1440;}))continue;
            auto text=ui.GetText(nodes[i]);
            if(text.empty())text=ui.GetStringId(nodes[i]);
            // Equipment can include a separate rarity or unique-name line.
            for(size_t start=0;start<text.size();) {
                auto end=text.find('\n',start);
                auto label=normalize(text.substr(start,end-start));
                if(!label.empty() && std::any_of(items.begin(),items.end(),[&](const auto& d){
                    return matches(label,normalize(d.name));
                })){
                    result.push_back({nodes[i],x,y,label});break;
                }
                if(end==std::string::npos)break;
                start=end+1;
            }
        }
        return result;
    }
    void DrawUI()override {
        if(!HostCompatible() || !ctx()->ImGuiContext)return;
        auto& g=ctx()->Game;
        if(!down(cfg.key)){if(held)reset();waitRelease=false;return;}
        if(bind || waitRelease)return;
        auto window=g.GetGameWindow();
        if(blocked(window)){
            if(held)reset();
            waitRelease=true;status="Paused. Release the pickup key.";return;
        }
        ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
        Time now=GetTickCount64();
        if(!held) {
            area=g.GetAreaChangeCounter();count=found=visible=0;
            plan.enterArea(area);
            held=true;status="Checking panels";
            ctx()->Inventory.Scan(-1);scanAt=now+350;checkAt=now+150;
        }
        if(now>=scanAt){ctx()->Inventory.Scan(-1);scanAt=now+350;}
        if(now>=checkAt && now>=plan.next) {
            auto snap=g.GetSnapshot(EntityType::Item);
            if(area!=snap.AreaChangeCounter || snap.IsPaused || snap.IsTown || snap.IsHideout ||
               snap.IsSkillTreeVisible || !snap.Player.IsValid ||
               (snap.Player.MaxHP>0 && snap.Player.CurrentHP<=0) ||
               (snap.Vitals.IsValid && snap.Vitals.MaxHP>0 && snap.Vitals.CurrentHP<=0) ||
               (snap.Player.MaxHP<=0 && (!snap.Vitals.IsValid || snap.Vitals.MaxHP<=0)) || panel()){
                reset();waitRelease=true;status="Blocked by game state or panel. Release the key.";return;
            }
            RECT box{};
            if(!GetClientRect(window,&box) || box.right<=0 || box.bottom<=0){reset();return;}
            auto drops=nearby(snap,float(box.right),float(box.bottom));
            auto targets=labels(drops,float(box.right),float(box.bottom));
            found=int(drops.size());visible=int(targets.size());
            auto pick=plan.choose(drops,targets,box.bottom/1440.f,now,cfg);
            if(!pick.drop.id){
                pending={};checkAt=now+180;
                status=found?"No eligible visible label":"No nearby loot";
            } else {
                status=(cfg.preview?"Preview: ":"Picking: ")+pick.drop.name;
                POINT pt{LONG(std::round(pick.label.x)),LONG(std::round(pick.label.y))};
                if(!PtInRect(&box,pt) || !ClientToScreen(window,&pt) || WindowFromPoint(pt)!=window ||
                   blocked(window) || !down(cfg.key)){reset();return;}
                if(cfg.preview){pending=pick;checkAt=now+150;}
                else {
                    POINT cursor{};
                    if(!GetCursorPos(&cursor)){reset();return;}
                    if(moved && (std::abs(cursor.x-aim.x)>3 || std::abs(cursor.y-aim.y)>3)){
                        moved=false;reset();waitRelease=true;status="Manual movement. Release the key.";return;
                    }
                    if(!moved)origin=cursor;
                    bool same=pending.drop.id==pick.drop.id && pending.drop.address==pick.drop.address &&
                        pending.label.node==pick.label.node && pt.x==aim.x && pt.y==aim.y;
                    if(!same || cursor.x!=pt.x || cursor.y!=pt.y){
                        if(!SetCursorPos(pt.x,pt.y)){reset();return;}
                        moved=true;aim=pt;pending=pick;aimedAt=now;checkAt=now+50;
                    } else if(now-aimedAt>=50){
                        if(!ctx()->Ui.IsVisible(pick.label.node) || blocked(window) || !down(cfg.key) ||
                           g.GetAreaChangeCounter()!=area || !GetCursorPos(&cursor) || cursor.x!=aim.x || cursor.y!=aim.y) {
                            reset();return;
                        }
                        INPUT clicks[2]{};
                        clicks[0].type=clicks[1].type=INPUT_MOUSE;
                        clicks[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;
                        clicks[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
                        auto sent=SendInput(2,clicks,sizeof(INPUT));
                        if(sent!=2) {
                            if(sent==1)SendInput(1,&clicks[1],sizeof(INPUT));
                            reset();waitRelease=true;status="Windows input unavailable";return;
                        }
                        ++count;plan.attempted(pick.drop.id,GetTickCount64(),cfg);
                        pending={};
                    }
                }
            }
        }
        auto dl=ImGui::GetForegroundDrawList();
        auto pos=ImGui::GetMainViewport()->Pos;
        if(pending.drop.id)dl->AddCircle({pos.x+pending.label.x,pos.y+pending.label.y},16,IM_COL32(92,246,193,245),32,2);
        dl->AddText({pos.x+24,pos.y+112},IM_COL32(92,246,193,255),status.c_str());
    }
};
}
extern "C" PLUGIN_API Plugin* CreatePlugin(){return new Picker;}
extern "C" PLUGIN_API void DestroyPlugin(Plugin* p){delete p;}
POEFIXER_PLUGIN_INFO("poe_lootPicker","Loot Picker","0.1.1","Tenneteu","Hold to collect nearby labelled items with configurable range, timing and attempt limits.")

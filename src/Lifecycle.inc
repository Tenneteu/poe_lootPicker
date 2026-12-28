// Adapted for Loot Picker by Tenneteu, 2026-12-22. GPL-3.0. See README.md and LICENSE.
// PickMyLoot.cpp - lifecycle and the per-frame pickup tick.
//
// Pick My Loot, originally created by Omer Faruk ARPA
// (https://github.com/omrfarukarpa/poefixer-pickmyloot), maintained by POEFixer.
// Licensed under the GNU General Public License v3.0 (see LICENSE).
//
// Texts follow the program language (PluginI18n.h): lang/<code>.json next to the DLL, English
// compiled in through lang_en.generated.h (python tools/plugin_i18n/gen.py Plugins/PickMyLoot
// after editing lang/en.json). The game's item names stay as the game writes them.
#include "plugin_sdk/PluginSDK.h"
#include "lang_en.generated.h"   // the embedded English: once per DLL, after PluginSDK.h

#include "PickMyLootPlugin.h"

#include "common/GameGates.h"
#include "input/Win32Input.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace I18n = PluginSDK::I18n;

namespace {
unsigned long long NowMs() { return ::GetTickCount64(); }
}  // namespace

const char* PickMyLootPlugin::GetName() const { return PluginSDK_GetInfo()->name; }

bool PickMyLootPlugin::WantsOverlay() const {
    return m_settings.preview || m_settings.showOverlay || m_settings.showRangeCircle || m_settings.showEnemyCircle;
}

const char* PickMyLootPlugin::StateText(State s) {
    switch (s) {
        case State::Off:          return I18n::Tr("state_off");
        case State::Binding:      return I18n::Tr("state_binding");
        case State::NotInGame:    return I18n::Tr("state_waiting_game");
        case State::MenuOpen:     return I18n::Tr("state_paused_menu");
        case State::PanelOpen:    return I18n::Tr("state_paused_panel");
        case State::GamePaused:   return I18n::Tr("state_paused_game");
        case State::Dead:         return I18n::Tr("state_paused_dead");
        case State::TownHideout:  return I18n::Tr("state_paused_town");
        case State::EnemyNear:    return I18n::Tr("state_paused_enemy");
        case State::UserClicking: return I18n::Tr("state_paused_clicking");
        case State::NoTarget:     return I18n::Tr("state_nothing");
        case State::Cooldown:     return I18n::Tr("state_picking");
        case State::Aiming:       return I18n::Tr("state_picking");
        case State::Clicked:      return I18n::Tr("state_picking");
    }
    return "";
}

void PickMyLootPlugin::EnsureLoaded() {
    if (m_loaded) return;
    const std::filesystem::path dir = DirectoryPath();
    if (dir.empty()) return;
    const PfIo::LoadStatus st = m_settings.Load(dir);
    m_saveGuard.OnLoad(st);
    if (st == PfIo::LoadStatus::Corrupt)
        ctx()->Log.Warn("Loot Picker: config/settings.json is not valid JSON - kept as settings.json.corrupt; "
                        "running on defaults, nothing is saved until a setting is changed");
    else if (st == PfIo::LoadStatus::Unreadable)
        ctx()->Log.Warn("Loot Picker: config/settings.json exists but could not be read - running on defaults "
                        "without overwriting it; it is read again later");
    m_catalog.Load(dir);
    m_loaded = true;
}

void PickMyLootPlugin::MarkDirty() {
    m_dirty = true;
    m_dirtyAt = NowMs();
    m_saveGuard.OnUserChange();  // the user's own change may replace an unreadable file
    PushSettings();
}

void PickMyLootPlugin::PushSettings() {
    freshAfter=NowMs();
    m_worker.SetSettings(std::make_shared<const PickMyLootConfig::Settings>(m_settings));
}

void PickMyLootPlugin::RetrySettingsLoad(const std::filesystem::path& dir) {
    PickMyLootConfig::Settings fresh;
    const PfIo::LoadStatus st = fresh.Load(dir);
    if (st == PfIo::LoadStatus::Unreadable) return;  // still locked: try again at the next save
    if (st == PfIo::LoadStatus::Loaded) {
        m_settings = std::move(fresh);
        PushSettings();
        ctx()->Log.Info("Loot Picker: config/settings.json could be read now - its settings are in use");
    }
    m_saveGuard.OnLoad(st);
}

void PickMyLootPlugin::OnKeyBound(int vk) {
    m_waitReleaseVk = vk;
    MarkDirty();
}

void PickMyLootPlugin::OnEnable(bool) {
    if (!HostCompatible()) {
        ctx()->Log.Error("Loot Picker: this POEFixer version is not compatible with the plugin - disabled");
        return;
    }
    if (ctx()->ImGuiContext) ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
    EnsureLoaded();
    m_active = false;
    modes={};  // a key still held at enable time must not start picking
    m_state = State::Off;
    m_areaCounter = ctx()->Game.GetAreaChangeCounter();
    ResetSession();
    m_frame.reset();
    m_learnedSeq = 0;
    m_havePlayer = false;
    m_prices.Clear();
    PushSettings();
    m_worker.Start();

    auto& events = const_cast<PluginSDK::EventsService&>(ctx()->Events);
    if (!m_frameTok.Valid()) m_frameTok = events.OnFrame([this] {
        try {
            FrameTick();
        } catch (...) {
            modes={};
            m_active = false;
            StopPicking(State::Off, NowMs());
        }
    });
    m_enabled = true;
    ctx()->Log.Info("Loot Picker enabled");
}

void PickMyLootPlugin::OnDisable() {
    auto& events = const_cast<PluginSDK::EventsService&>(ctx()->Events);
    if (m_frameTok.Valid()) events.Unsubscribe(m_frameTok);
    m_frameTok = {};
    m_worker.Stop();  // joined: no host call from the worker after this
    m_active = false;
    // Disabling from the POEFixer menu: put the cursor back only if the game is
    // in front, and release the aim plugin at once.
    if (m_haveSaved && ctx()->Game.IsForeground()) PfInput::MoveCursorDesktop(m_saved);
    ForgetCursor();
    m_pickBusy.MarkIdle();
    m_busyMarked = false;
    m_phase = Phase::Idle;
    m_state = State::Off;
    m_enabled = false;
    m_frame.reset();
    m_havePlayer = false;
    m_prices.Clear();
    SaveSettings();
    ctx()->Log.Info("Loot Picker disabled");
}

void PickMyLootPlugin::SaveSettings() {
    if (!m_loaded) return;
    const std::filesystem::path dir = DirectoryPath();
    if (m_saveGuard.ShouldRetryLoad()) RetrySettingsLoad(dir);
    if (m_saveGuard.MayWrite() && m_settings.Save(dir)) m_dirty = false;
    if (m_catalog.Dirty()) m_catalog.Save(dir);
}

void PickMyLootPlugin::ForgetCursor() {
    m_haveSaved = false;
    m_restorePending = false;
}

void PickMyLootPlugin::ResetSession() {
    m_phase = Phase::Idle;
    m_targetId = 0;
    m_lastAction = 0;
    m_lastClick = 0;
    previewMarker=false;
    m_frame.reset();
    retryAt.clear();m_nextClick=0;lastPick={};
    m_attempts.clear();
    m_skipped.clear();
    m_wantedVisible = 0;
}

void PickMyLootPlugin::StopPicking(State s, unsigned long long now) {
    previewMarker=false;
    if(s==State::Off)lastPick={};
    m_state = s;
    m_phase = Phase::Idle;
    m_targetId = 0;
    if (m_busyMarked) {
        m_pickBusy.MarkIdle();
        m_busyMarked = false;
    }
    if (!m_haveSaved) return;
    // Give the game time to take the last click at the item before the cursor
    // goes back; the next tick finishes the restore.
    if (m_lastClick != 0 && now - m_lastClick < kRestoreDelayMs) {
        m_restorePending = true;
        return;
    }
    PfInput::MoveCursorDesktop(m_saved);
    ForgetCursor();
}

void PickMyLootPlugin::LearnFromFrame(const PickMyLoot::LootFrame& frame, unsigned long long now) {
    if (frame.seq == m_learnedSeq) return;
    m_learnedSeq = frame.seq;
    // New league items: a base the catalog does not list joins the category
    // the price service files it under, so it shows up in the lists. Both go by
    // the English identity name; the name the game showed feeds the lists' display.
    for (const auto& g : frame.items) {
        if (g.englishName.empty()) continue;
        m_seenNames.Note(g.englishName, g.baseName);
        if (g.priceCategory == PickMyLoot::Category::Count || m_catalog.Knows(g.englishName)) continue;
        m_catalog.Learn(g.englishName, g.priceCategory);
    }
    if (m_catalog.Dirty() && now - m_catalogSavedAt > 30000) {
        m_catalogSavedAt = now;
        m_catalog.Save(DirectoryPath());
    }
}

// Render thread, every frame. Every game read (inventory listing, entity
// snapshots, names, prices) happens on the worker (game/LootWorker.h); this
// only reads keys and cheap host scalars, picks the target from the latest
// worker frame and sends the cursor move and the click.
void PickMyLootPlugin::FrameTick() {
    if (!HostCompatible()) return;
    const unsigned long long now = NowMs();
    if (m_waitReleaseVk != 0 && !PfInput::IsKeyDown(m_waitReleaseVk)) m_waitReleaseVk = 0;
    const bool keyJustBound = m_waitReleaseVk != 0;

    const bool foreground = ctx()->Game.IsForeground();
    const bool menu = ctx()->Game.IsMenuVisible();

    if(m_haveSaved){
        POINT current{};
        if(!foreground || !GetCursorPos(&current) || std::abs(current.x-aim.x)>3 || std::abs(current.y-aim.y)>3){
            ForgetCursor();
            if(foreground && !menu){modes={};StopPicking(State::UserClicking,now);return;}
        }
    }
    if (m_restorePending && m_phase == Phase::Idle && now - m_lastClick >= kRestoreDelayMs) {
        if (foreground) PfInput::MoveCursorDesktop(m_saved);
        ForgetCursor();
    }

    const bool inGame = foreground && ctx()->Game.IsInGame();
    if(!foreground)ForgetCursor();
    const bool wasHolding=modes.holding;
    modes.update(inGame && !menu && !keyJustBound,PfInput::IsKeyDown(m_settings.toggleKey),PfInput::IsKeyDown(m_settings.holdKey));
    if(!inGame || menu || !m_active || wasHolding!=modes.holding)freshAfter=now;
    if(wasHolding!=modes.holding)StopPicking(State::Off,now);
    m_active=modes.active();
    m_worker.holding.store(modes.holding);
    m_worker.Heartbeat(m_active && !keyJustBound && inGame && !menu);

    if (keyJustBound) { StopPicking(State::Binding, now); return; }
    if (!m_active) { StopPicking(State::Off, now); return; }
    if (!inGame) {
        // Never move the cursor of another window: forget the saved position.
        ForgetCursor();
        StopPicking(State::NotInGame, now);
        return;
    }
    if (menu || ctx()->Game.IsHostAutomationActive()) { StopPicking(State::MenuOpen, now); return; }

    const unsigned long long interval = static_cast<unsigned long long>(m_settings.actionIntervalMs);
    // Advance a pending approach on frame ticks, without accelerating the scan worker.
    if (m_phase==Phase::Idle || !m_settings.humanizer) {
        if (now - m_lastAction < interval) return;
        m_lastAction = now;
    }

    if (now<m_nextClick) {
        m_state = State::Cooldown;
        return;
    }
    // Fail safe: until the worker has read a fresh inventory listing (picking
    // just started, the host has not scanned yet), a panel counts as open.
    if(auto atlas=ctx()->Atlas.GetPanel();atlas && ctx()->Ui.IsVisible(atlas)){StopPicking(State::PanelOpen,now);return;}
    if (m_settings.gatePanelOpen && m_worker.PanelOpen(now)) { StopPicking(State::PanelOpen, now); return; }

    const std::shared_ptr<const PickMyLoot::LootFrame> frame = m_worker.Latest();
    const unsigned long long maxAge = std::max(kFrameMaxAgeMs, interval * 3);
    if (!frame || frame->holdScan!=modes.holding || frame->timeMs<=freshAfter || now < frame->timeMs || now - frame->timeMs > maxAge) {
        // No fresh scan yet (picking just started or the worker is behind).
        StopPicking(State::NoTarget, now);
        return;
    }
    if (!frame->inGame) {
        m_havePlayer = false;
        StopPicking(State::NotInGame, now);
        return;
    }
    m_havePlayer = true;
    m_playerWX = frame->playerWX;
    m_playerWY = frame->playerWY;
    m_playerWZ = frame->playerWZ;

    if (frame->areaCounter != m_areaCounter) {
        m_areaCounter = frame->areaCounter;
        ForgetCursor();
        StopPicking(State::NoTarget, now);
        ResetSession();
    }
    // A frame from the area the player just left: its items and positions
    // belong to another map. Wait for the worker's next pass.
    if (ctx()->Game.GetAreaChangeCounter() != frame->areaCounter) { StopPicking(State::NoTarget, now); return; }
    if (frame->paused) { StopPicking(State::GamePaused, now); return; }
    if (frame->dead) { StopPicking(State::Dead, now); return; }
    if (m_settings.gateTownHideout && frame->townOrHideout) { StopPicking(State::TownHideout, now); return; }
    if (modes.blockedByEnemy(frame->enemyNear)) { StopPicking(State::EnemyNear, now); return; }
    if (m_settings.pauseWhileUserClicks && PfInput::IsKeyDown(VK_LBUTTON)) {
        StopPicking(State::UserClicking, now);
        return;
    }
    if (!frame->itemsScanned) { StopPicking(State::NoTarget, now); return; }

    const PluginSDK::ScreenSize disp = ctx()->Game.GetScreenSize();
    if (disp.Width < 16.f || disp.Height < 16.f) { StopPicking(State::NotInGame, now); return; }

    m_frame=frame;
    LearnFromFrame(*frame, now);

    // Confirm the item's projection and label geometry again before sending input.
    std::vector<const PickMyLoot::GroundItem*> eligible;
    std::vector<loot::Box> projected;
    std::vector<uintptr_t> nodes;
    m_wantedVisible = 0;
    for (const auto& g : frame->items) {
        if (!g.onScreen || !g.wanted || !g.labelNode || g.distance>m_settings.pickupRange) continue;
        if (m_skipped.count(g.id)) continue;
        ++m_wantedVisible;
        if(auto it=retryAt.find(g.id);it!=retryAt.end() && now<it->second) continue;
        float sx = 0.f, sy = 0.f;
        if (!ctx()->Render.WorldToScreen(g.worldX, g.worldY, g.worldZ, sx, sy)) continue;
        if (sx < 0.f || sy < 0.f || sx >= disp.Width || sy >= disp.Height) continue;
        if(!ctx()->Ui.IsVisible(g.labelNode) || std::hypot(sx-g.labelX,sy-g.labelY)>220*disp.Height/1440.f)continue;
        eligible.push_back(&g);
        projected.push_back({sx,sy});
        nodes.push_back(g.labelNode);
    }
    // Order by where the labels are now: they move while the character walks.
    const auto live=ctx()->Ui.ComputeScreenRects(nodes);
    std::vector<loot::Candidate> candidates;
    std::vector<size_t> source;
    for(size_t i=0;i<eligible.size() && i<live.size();++i){
        const auto& r=live[i];
        if(!r.ok || r.w<=0 || r.h<=0)continue;
        candidates.push_back({eligible[i]->id,{r.x+r.w/2,r.y+r.h/2,r.w,r.h}});
        source.push_back(i);
    }
    loot::Box last=lastPick.offset;
    float lastX=0.f,lastY=0.f;
    const bool chained=lastPick.valid && now<=m_nextClick+kChainMs &&
        ctx()->Render.WorldToScreen(lastPick.worldX,lastPick.worldY,lastPick.worldZ,lastX,lastY) &&
        lastX>=0.f && lastY>=0.f && lastX<disp.Width && lastY<disp.Height;
    last.x+=lastX;last.y+=lastY;
    const int choice=loot::chooseTarget(candidates,chained?&last:nullptr,m_targetId);
    if (choice<0) { StopPicking(State::NoTarget, now); return; }
    const PickMyLoot::GroundItem* target=eligible[source[choice]];
    const loot::Box targetAt=projected[source[choice]];
    const float targetX=target->labelX, targetY=target->labelY;

    const int clickX = static_cast<int>(std::lround(targetX));
    const int clickY = std::max(0, static_cast<int>(std::lround(targetY)) - m_settings.labelClickOffsetY);
    const HWND wnd = ctx()->Game.GetGameWindow();

    POINT desk{clickX,clickY},cursor{};
    if(!wnd || GetForegroundWindow()!=wnd || !ClientToScreen(wnd,&desk) || WindowFromPoint(desk)!=wnd ||
       !GetCursorPos(&cursor) || PfInput::IsKeyDown(VK_RBUTTON) || PfInput::IsKeyDown(VK_CONTROL) ||
       PfInput::IsKeyDown(VK_SHIFT) || PfInput::IsKeyDown(VK_MENU)){
        ForgetCursor();StopPicking(State::UserClicking,now);return;
    }
    const auto rects=ctx()->Ui.ComputeScreenRects({target->labelNode});
    if(!rects.empty() && rects[0].ok && m_haveSaved && now-m_lastClick<kSettleMs &&
       (std::abs(rects[0].x+rects[0].w/2-targetX)>2 || std::abs(rects[0].y+rects[0].h/2-targetY)>2)){
        // The label moved since the scan. Between two pickups the cursor waits
        // here for the next scan instead of going back to where it started.
        m_phase=Phase::Idle;m_targetId=0;m_state=State::Aiming;return;
    }
    if(rects.empty() || !rects[0].ok || std::abs(rects[0].x+rects[0].w/2-targetX)>2 ||
       std::abs(rects[0].y+rects[0].h/2-targetY)>2 || std::abs(m_settings.labelClickOffsetY)>=rects[0].h/2){
        StopPicking(State::NoTarget,now);return;
    }
    auto text=ctx()->Ui.GetText(target->labelNode);
    if(text.empty())text=ctx()->Ui.GetStringId(target->labelNode);
    if(!loot::labelMatches(text,loot::normalize(target->baseName))){
        StopPicking(State::NoTarget,now);return;
    }
    if(m_settings.preview){
        StopPicking(State::Aiming,now);
        marker={float(clickX),float(clickY)};previewMarker=true;return;
    }
    previewMarker=false;
    if(m_phase!=Phase::Idle && (std::abs(cursor.x-aim.x)>3 || std::abs(cursor.y-aim.y)>3)){
        modes={};ForgetCursor();StopPicking(State::UserClicking,now);return;
    }
    if (m_phase == Phase::Idle || target->id != m_targetId || aimedLabel!=target->labelNode ||
        desk.x!=travel.center.x || desk.y!=travel.center.y) {
        aimedLabel=target->labelNode;
        m_restorePending=false;
        if(m_settings.restoreCursor && !m_haveSaved)m_haveSaved=PfInput::GetCursorDesktop(m_saved);
        const auto& r=rects[0];
        // Leave space for rounding, click height and the final cursor tolerance.
        int roomX=int(std::floor(std::min(clickX-r.x,r.x+r.w-clickX)))-3;
        int roomY=int(std::floor(std::min(clickY-r.y,r.y+r.h-clickY)))-3;
        travel.begin(cursor,desk,m_settings.humanizer,roomX,roomY,now,rng);
        m_targetId=target->id;
        m_phase=Phase::Moving;
        m_state=State::Aiming;
        m_pickBusy.MarkBusy(750);
        m_busyMarked=true;
    }
    if(m_settings.humanizer){
        const auto& r=rects[0];
        const LONG x=clickX+travel.end.x-desk.x, y=clickY+travel.end.y-desk.y;
        if(x<r.x || x>=r.x+r.w || y<r.y || y>=r.y+r.h || WindowFromPoint(travel.end)!=wnd){
            StopPicking(State::NoTarget,now);return;
        }
    }
    if(m_phase==Phase::Moving){
        aim=travel.position(now);
        if(m_settings.humanizer && WindowFromPoint(aim)!=wnd){
            ForgetCursor();StopPicking(State::UserClicking,now);return;
        }
        PfInput::MoveCursorDesktop(aim);
        if(now<travel.started+travel.duration)return;
        m_armTime=now;
        m_phase=Phase::Armed;
        m_pickBusy.MarkBusy(750);
        if(m_settings.hoverSettleMs>0 || m_settings.humanizer)return;
    }

    if (now - m_armTime >= static_cast<unsigned long long>(m_settings.hoverSettleMs)) {
        if((modes.holding && !PfInput::IsKeyDown(m_settings.holdKey)) ||
           ctx()->Game.IsMenuVisible() || ctx()->Game.GetAreaChangeCounter()!=m_areaCounter ||
           !ctx()->Ui.IsVisible(aimedLabel) || GetForegroundWindow()!=wnd || !GetCursorPos(&cursor) ||
           std::abs(cursor.x-aim.x)>2 || std::abs(cursor.y-aim.y)>2){
            ForgetCursor();StopPicking(State::NoTarget,now);return;
        }
        if(m_settings.humanizer){
            const auto& r=rects[0];
            LONG x=clickX+cursor.x-desk.x,y=clickY+cursor.y-desk.y;
            if(x<r.x || x>=r.x+r.w || y<r.y || y>=r.y+r.h || WindowFromPoint(cursor)!=wnd){
                StopPicking(State::NoTarget,now);return;
            }
        }
        INPUT pair[2]{};
        pair[0].type=pair[1].type=INPUT_MOUSE;
        pair[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;pair[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
        auto sent=SendInput(2,pair,sizeof(INPUT));
        if(sent!=2){
            if(sent==1)SendInput(1,&pair[1],sizeof(INPUT));
            modes={};StopPicking(State::Off,now);return;
        }
        m_nextClick=now+m_settings.pauseBetweenClicksMs+m_settings.ExtraDelay(rng);
        retryAt[target->id]=now+std::max(1000,3*m_settings.pauseBetweenClicksMs);
        m_pickBusy.MarkBusy(750);
        m_busyMarked = true;
        m_lastClick = now;
        const auto& r=rects[0];
        lastPick={true,target->worldX,target->worldY,target->worldZ,
                  {r.x+r.w/2-targetAt.x,r.y+r.h/2-targetAt.y,r.w,r.h}};

        // Count sent clicks. Successful drops disappear from the next scan.
        if (loot::recordAttempt(m_attempts,target->id,m_settings.maxAttempts)) m_skipped.insert(target->id);
        m_phase = Phase::Idle;
        m_targetId = 0;
        m_state = State::Clicked;
    }
}

extern "C" PLUGIN_API PluginSDK::Plugin* CreatePlugin() { return new PickMyLootPlugin(); }
extern "C" PLUGIN_API void DestroyPlugin(PluginSDK::Plugin* p) { delete p; }

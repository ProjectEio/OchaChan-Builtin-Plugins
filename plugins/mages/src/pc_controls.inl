// Methods of Game. The PC presentation and input routes share the same
// player and bookmark format as the touch controls.
static void readerInputs(ocha_session h) {
    auto key = [&](int cmd, const char *code, const char *name) {
        ocha_input(h, cmd, OCHA_DEV_KEY, code, name);
    };
    key(OCHA_ACT_CONFIRM, "Enter", "确认");
    key(OCHA_ACT_CONFIRM, "Space", "确认");
    key(Pc::ExitGame, "Escape", "结束游戏");
    key(OCHA_ACT_BACK, "Backspace", "返回");
    key(OCHA_ACT_UP, "ArrowUp", "上");
    key(OCHA_ACT_DOWN, "ArrowDown", "下");
    key(OCHA_ACT_LEFT, "ArrowLeft", "左");
    key(OCHA_ACT_RIGHT, "ArrowRight", "右");
    key(Pc::Help, "F1", "帮助");
    key(OCHA_ACT_LOG, "F2", "回看");
    key(OCHA_ACT_AUTO, "F3", "自动");
    key(Tabs + int(Tips), "F4", "TIPS");
    key(OCHA_ACT_LOAD, "F5", "读取");
    key(OCHA_ACT_SAVE, "F6", "保存");
    key(Pc::QuickList, "F7", "快速读取");
    key(OCHA_ACT_QSAVE, "F8", "快存");
    key(OCHA_ACT_CONFIG, "F9", "设置");
    key(Pc::OpenTitle, "F10", "返回标题");
    key(Pc::ToggleScreen, "F11", "全屏");
    key(Pc::ScreenShot, "F12", "截图");
    key(Pc::System, "Digit1", "系统菜单 / 数字 1");
    for (int i = 0; i <= 9; ++i) {
        auto label = to_string(i), row = "Digit"+label, padCode = "Numpad"+label;
        if (i != 1)
            key(Pc::Digit+i, row.c_str(), label.c_str());
        key(Pc::Digit+i, padCode.c_str(), label.c_str());
    }
    key(Pc::Digit+10, "NumpadMultiply", "*");
    key(Pc::Digit+11, "NumpadAdd", "#");
    key(Pc::ZoomOut, "KeyZ", "手机 / 缩小");
    key(Pc::ZoomIn, "KeyC", "手机 / 放大");
    key(Pc::LockCell, "Insert", "回看 / 存档锁定 / 播放模式");
    key(Pc::PageEarlier, "KeyQ", "上一页");
    key(Pc::PageEarlier, "PageUp", "上一页 / 回看");
    key(Pc::PageLater, "PageDown", "下一页");
    key(Pc::NormalMode, "Delete", "自动 / 默认值 / 操作指南");
    key(OCHA_ACT_AUTO, "KeyA", "自动");
    key(OCHA_ACT_SKIP, "KeyE", "快进");
    key(Pc::HoldSkip, "ControlLeft", "强制快进");
    key(Pc::HoldSkip, "ControlRight", "强制快进");
    key(OCHA_ACT_SAVE, "KeyS", "保存");
    key(OCHA_ACT_LOAD, "KeyL", "读取");
    for (auto code : {"ShiftLeft", "ShiftRight", "KeyH"})
        key(OCHA_ACT_HIDE_UI, code, "隐藏文字");
    ocha_input(h, OCHA_ACT_BACK, OCHA_DEV_SYSTEM, "Back", "返回");
    auto pad = [&](int cmd, const char *code, const char *name) {
        ocha_input(h, cmd, OCHA_DEV_GAMEPAD, code, name);
    };
    pad(OCHA_ACT_CONFIRM, "GamepadA", "确认");
    pad(OCHA_ACT_BACK, "GamepadB", "返回");
    pad(OCHA_ACT_AUTO, "GamepadX", "自动");
    pad(Pc::System, "GamepadStart", "系统菜单");
    pad(Tabs + int(Tips), "GamepadSelect", "TIPS");
    pad(Pc::Handset, "GamepadL2", "手机");
    pad(Pc::Handset, "GamepadR2", "手机");
    pad(OCHA_ACT_SKIP, "GamepadR1", "快进");
    pad(OCHA_ACT_QSAVE, "GamepadR3", "快速保存");
    pad(OCHA_ACT_UP, "GamepadDpadUp", "上");
    pad(OCHA_ACT_DOWN, "GamepadDpadDown", "下");
    pad(OCHA_ACT_LEFT, "GamepadDpadLeft", "左");
    pad(OCHA_ACT_RIGHT, "GamepadDpadRight", "右");
}
void loadDesktop(const char *directory) {
    pc = Pc{};
    auto &s = pc.settings;
    pc.freshSystem = !runtime::loadSaveFile(directory, Pc::prefs, &s, sizeof s) ||
                     !s.valid(arc.fingerprint);
    if (pc.freshSystem) {
        s = {};
        LegacySettings previous{};
        if (runtime::loadSaveFile(directory, "mages-options-v1", &previous, sizeof previous) &&
            previous.valid(arc.fingerprint)) {
            s.upgrade(previous, saves);
            pc.freshSystem = false;
        }
    }
    s.fingerprint = arc.fingerprint;
    mixSettings();
    applyResolution();
    if (s.fullscreen)
        tell(OCHA_NOTICE_FULLSCREEN, "1");
    if (!runtime::loadSaveFile(directory, Pc::saveFile, pc.book.get(), sizeof(ExtraSlots)) ||
        pc.book->fingerprint != arc.fingerprint || pc.book->head >= ExtraSlots::total)
        pc.book = make_unique<ExtraSlots>();
    pc.book->fingerprint = arc.fingerprint;
    arc.previewDir = directory ? directory : "";
    if (!runtime::loadSaveFile(directory, PcHistory::file, &pc.history, sizeof pc.history) ||
        pc.history.fingerprint != arc.fingerprint)
        pc.history = {};
    pc.history.fingerprint = arc.fingerprint;
    constexpr int native = ExtraSlots::nativePages * ExtraSlots::perPage;
    pc.compatQuick = pc.book->head >= native;
    for (int i = native; i < ExtraSlots::total; ++i) {
        pc.compatManual |= pc.book->spare[i - 12].page != 0;
        pc.compatQuick |= pc.book->quick[i].page != 0;
    }
    if (!pc.book->quick[pc.book->head].page)
        pc.book->quick[pc.book->head] = saves.quick;
}
void storeHistory() {
    if (host && !runtime::writeSaveFile(ocha_save_dir(host), PcHistory::file, &pc.history, sizeof pc.history))
        message("存档信息写入失败");
}
static u32 signature(const StoryMark &mark) {
    return runtime::fnv1a(reinterpret_cast<const u8 *>(&mark), sizeof mark);
}
const StoryMark &physicalMark(int index) const {
    if (index >= ExtraSlots::total)
        return pc.book->quick[index - ExtraSlots::total];
    return index < 12 ? saves.slots[index] : pc.book->spare[index - 12];
}
bool locked(int index) const {
    if (u32(index) >= pc.history.cells.size())
        return false;
    auto &s = pc.history.cells[index];
    auto &mark = physicalMark(index);
    return s.locked == 1 && mark.page && s.signature == signature(mark);
}
void recordStamp(int index,bool capture=true) {
    auto &stamp = pc.history.cells[index];
    u32 previous = stamp.revision;
    stamp = PcHistory::now(signature(physicalMark(index)), pc.history.seconds);
    if (capture) {
        stamp.revision = previous == UINT32_MAX ? 1 : previous + 1;
        if (host) pc.pendingShot = index;
    } else if (pc.pendingShot==index) pc.pendingShot=-1;
    storeHistory();
}
void captureSlot() {
    if (!host || !stage.ready || pc.pendingShot < 0)
        return;
    int index = exchange(pc.pendingShot, -1);
    auto &stamp = pc.history.cells[index];
    if (!player.mark.page || stamp.signature != signature(player.mark))
        return;
    sceneWithMovie(false);
    scriptedPhone();
    auto thumb = make_unique<PcPicture>();
    thumb->signature = stamp.signature;
    thumb->revision = stamp.revision;
    if (thumb->capture(stage))
        runtime::writeSaveFile(ocha_save_dir(host), PcPicture::file(index).c_str(), thumb.get(),
                               sizeof *thumb);
}
bool storeSlots() {
    if (!host || runtime::writeSaveFile(ocha_save_dir(host), Pc::saveFile, pc.book.get(),
                                        sizeof(ExtraSlots)))
        return true;
    message("扩展档位写入失败");
    return false;
}
void applyVoice(u32 voice) {
    auto &s = pc.settings;
    auto it = arc.voices.find(voice);
    auto slot = s.character(it == arc.voices.end() ? "" : it->second);
    lock_guard<mutex> guard(sound.lock);
    sound.volume[1] = float(s.mix[1]) * s.voice[slot] / 10000;
    if (s.skipVoice && (pc.force || automatic == 2))
        sound.tracks[1].reset();
}
void storeSettings() {
    mixSettings();
    if (!host)
        return;
    if (!runtime::writeSaveFile(ocha_save_dir(host), Pc::prefs, &pc.settings, sizeof pc.settings))
        message("设置保存失败");
    persist();
    saveProgress();
}
int onConfig(ocha_session h, ocha_event e) {
    if (stage.handleFillConfig(e->action, e->value)) {
        if (stage.ready) draw();
        return 0;
    }
    if (panel == Panel::Settings && !hasPrompt()) {
        if (e->action == Speed)
            pc.settings.autoRate = u8(clamp(int(e->value), 0, 4) * 10 / 4);
        else if (e->action >= Volume && e->action < Volume + 3)
            pc.settings.mix[e->action - Volume] = u8(clamp(int(e->value), 0, 100));
        else
            return Reader::onConfig(h, e);
        storeSettings();
    }
    return 0;
}
int onInput(ocha_session h, ocha_event e) {
    if (forumKey(e)) return 0;
    if (e->action == Pc::HoldSkip) {
        if (e->phase == OCHA_PHASE_UP || e->phase==OCHA_PHASE_CANCEL) {
            if (pc.force)
                automatic = 0;
            pc.force = false;
        } else if (!atTitle && panel == Panel::None && tab == Closed &&
                   !showing() && !pc.system && pc.help < 0 && fileIndex<0 &&
                   pc.phone==Pc::Off && !pc.mobileRaised && !pc.dialHelp) {
            if (storyBoard()) {
                pc.force=true;
                postMove={};
                resetScroll();
                return 0;
            }
            if (!player.choices.empty()) {
                deferIncoming(2,true);
                if (outgoingEvent()) advanceToCall(true);
                return 0;
            }
            pc.force = true;
            pc.skipTicks=0;
            automatic = 2;
            hidden = false;
        }
        return 0;
    }
    return Reader::onInput(h, e);
}
ExtraSlots::Preview preview() const {
    ExtraSlots::Preview info;
    info.date = player.date;
    unsigned value;
    if (sscanf(player.scene.background.c_str(), "bg/%u", &value) == 1 && value < 512)
        info.bg = value;
    return info;
}
int quickIndex(int n) const {
    int limit = pc.pages(true) * ExtraSlots::perPage;
    return (int(pc.book->head) + limit - n % limit) % limit;
}
const StoryMark &markAt(int n) const {
    return physicalMark(pc.quick ? ExtraSlots::total + quickIndex(n) : n);
}
void saveQuick(bool notify,bool chapter=false) {
    auto &b = *pc.book;
    int limit = pc.pages(true) * ExtraSlots::perPage;
    int slot = int(b.head);
    if (b.quick[b.head].page)
        slot = (slot + 1) % limit;
    int checked = 0;
    while (checked < limit && locked(ExtraSlots::total + slot)) {
        slot = (slot + 1) % limit;
        ++checked;
    }
    if (checked == limit) {
        ask(67);
        return;
    }
    b.head = u32(slot);
    saves.quick = player.mark;
    if (chapter && player.card.active()) saves.quick.line|=StoryMark::chapterOpening;
    b.quick[b.head] = saves.quick;
    b.recent[b.head] = preview();
    if (chapter) b.recent[b.head].bg=player.card.image;
    recordStamp(ExtraSlots::total + slot,!chapter);
    if (storeSlots() && (!host || persist()) && (notify || !automatic))
        pc.quickTick = 1.5f;
}
void saveManual(int n) {
    if (n < 0 || n >= ExtraSlots::total || atTitle || locked(n))
        return;
    pc.writingSlot = n;
    pc.wasEmpty = !physicalMark(n).page;
    (n < 12 ? saves.slots[n] : pc.book->spare[n - 12]) = player.mark;
    pc.book->manual[n] = preview();
    recordStamp(n);
    if (storeSlots() && (!host || persist()))
        pc.saveTick = .6f;
    pc.overwrite = -1;
}
void beginStartup() {
    if (arc.words.startup.size() < 106 || !arc.find("bg/503"))
        return;
    pc.intro = pc.freshSystem && !saves.latest.page ? Pc::Creating : Pc::Reading;
    pc.introTick = 0;
    sound.play(arc, 0, {});
}
void nextStartup() {
    pc.introTick = 0;
    switch (pc.intro) {
    case Pc::Creating:
        pc.intro = Pc::Writing;
        break;
    case Pc::Writing:
    case Pc::Reading:
        if (pc.freshSystem && host)
            storeSettings();
        pc.freshSystem = false;
        pc.intro = Pc::Mages;
        break;
    case Pc::Mages:
    case Pc::Five:
    case Pc::Nitro:
        pc.intro = Pc::Intro(int(pc.intro) + 1);
        break;
    case Pc::Bink:
    case Pc::Ready:
        pc.intro = Pc::Ready;
        pc.splash = true;
        pc.clock = pc.slide = 0;
        sound.play(arc, 0, theme);
        break;
    }
}
bool entering() const {
    return pc.lensLeft>0 || pc.cueTime < pc.cueTicks;
}
// The calendar and the empty message window have independent entrance
// ramps. The first character is printed after the window finishes.
bool windowEntrance() const {
    const auto &t=player.transition;
    bool afterPhoto=!player.holds.empty() && player.holds.back().photoFade<0;
    return ((t.calendarAt && (t.closeBoard || t.reveal || (t.cover && t.resetScene))) || afterPhoto) &&
           player.handset.enabled && !player.restoredPage && !player.card.active();
}
// SEND (210) holds the delivery receipt for 60 ticks. A later
// CLOSE (117) and the actor change share the following interval.
bool foldAfterSend() const {
    const auto &t=player.transition;
    return t.foldPhone && t.foldAt && t.foldAt==player.waitTicks() && !t.total() &&
           player.holds.back().pose.screen==24;
}
// When the scene changes behind an open draft, the window closes
// before the character fade, then reopens with the new background.
bool draftTransition() const {
    const auto &h=player.handset;
    const auto &t=player.transition;
    return h.raised && h.screen==22 && !t.total() && !t.moveTicks && !t.closeBoard &&
           !player.restoredPage && !player.card.active() && player.scene.fadeMs>0 &&
           (player.holds.empty() || player.holds.back().pose.screen==22);
}
float draftFadeStart() const {
    return 16.f+(player.holds.empty()?10.f:float(player.waitTicks()));
}
// These swaps wait for both the ten-tick text fade and the
// sixteen-tick message plate. A click can finish the entrance.
bool windowSwap() const {
    auto &t=player.transition;
    return t.closeWindow && (t.memoryZoom || ((t.focusTicks || t.ticks) && !t.total())) &&
           !player.restoredPage && !player.card.active() && !player.handset.raised &&
           player.holds.empty() && !player.lensTicks && !t.moveTicks;
}
static constexpr float windowOut=26, windowIn=16;
// The address-book popup remains on the handset until the actor has
// disappeared. Only then does MACROSYS2 9 start its outgoing-call wait.
bool dialTransition() const {
    const auto &t=player.transition;
    return t.closeWindow && t.actorMs>0 && !t.total() && !t.moveTicks &&
           !player.restoredPage && player.handset.raised && player.handset.screen==11 &&
           player.holds.size()==1 && player.holds.front().pose.screen==10 &&
           !player.holds.front().gate && player.phone.caller<arc.contacts.size();
}
float dialStart() const {
    return windowOut+max(1.f,roundf(player.transition.actorMs*.06f));
}
float stageDuration() const {
    // An entrance is part of the following line. Fast-forward, a restored
    // bookmark and the script-only runner all use the settled composition.
    if (!stage.ready || automatic == 2 || player.filmActive() || !player.choices.empty() ||
        player.text.empty() || player.lensTicks)
        return 0;
    float duration = float(player.waitTicks() + player.transition.total() + player.card.rise + player.transition.closeBoard);
    if (fade < 1 && !player.transition.total())
        duration += max({float(player.transition.ticks),float(player.transition.moveTicks),
                         player.scene.fadeMs*.06f});
    if (windowSwap())
        return windowOut+float(max({player.transition.total(),player.transition.ticks,
                                    player.transition.focusTicks}))+windowIn;
    if (dialTransition()) return dialStart()+player.waitTicks()+windowIn;
    if (draftTransition())
        return draftFadeStart()+roundf(player.scene.fadeMs*.06f)+16;
    if (foldAfterSend())
        duration=max(duration,float(player.waitTicks())+10);
    return duration + (windowEntrance()?16:0);
}
const Player::Hold *activeHold() const {
    if (pc.cueTime>=pc.cueTicks) {
        // Holding Ctrl shortens the views of the inbox and the letter.
        // The inbox itself is still shown on the first ticks.
        if (fastStep() && pc.skipTicks<2 && player.holds.size()>=2 &&
            player.holds[0].pose.raised && player.holds[0].pose.screen==4 &&
            player.holds[1].pose.screen==5 && !player.holds[0].gate)
            return &player.holds[0];
        return nullptr;
    }
    float ticks=storyTime()-float(player.transition.cover);
    if (ticks<0) return nullptr;
    for (auto &hold:player.holds)
        if (ticks<float(hold.until)) return &hold;
    return nullptr;
}
const Player::Handset &currentPhone() const {
    auto hold=activeHold();
    return hold?hold->pose:player.handset;
}
// MACROSYS2 33/34 scroll the received mail or the unsent draft before
// waiting for a key. Macro 31 waits on the enlarged photo. None of these
// inserts a save-page number, consumes a reply choice or repeats the voice.
const Player::Hold *mailPause() const {
    auto h=activeHold();
    return h && h->gate && h->letter<arc.mail.size()?h:nullptr;
}
float nextPause() const {
    if (automatic==2 || player.restoredPage) return pc.cueTicks;
    for (auto &h:player.holds) {
        if (!h.gate || h.letter>=arc.mail.size()) continue;
        float end=float(h.until+player.transition.cover);
        if (player.card.active() && h.until>player.card.start) end+=player.card.rise;
        if (end>pc.cueTime) return min(pc.cueTicks,end-1);
    }
    return pc.cueTicks;
}
int pauseBottom(const Player::Hold &h) const {
    if (h.gate==31) return 0;
    return max(0,int(layoutMail(arc.mail[h.letter]).size())-(h.gate==34?10:9));
}
int pauseRow(const Player::Hold &h) const {
    return pc.readRow>=0 ? pc.readRow : int(h.pose.row);
}
void readPauseInput(const Player::Hold &h,int cmd) {
    int row=pauseRow(h),bottom=pauseBottom(h);
    bool ok=cmd==OCHA_ACT_CONFIRM || cmd==OCHA_ACT_BACK || cmd==Pc::PhoneReturn ||
            cmd==Pc::Handset;
    int delta=0;
    if (cmd==OCHA_ACT_UP) delta=-1;
    if (cmd==OCHA_ACT_DOWN) delta=1;
    if (cmd==Pc::PhoneTop || cmd==Pc::PageEarlier || cmd==OCHA_ACT_LEFT) delta=-10;
    if (cmd==Pc::PhoneBottom || cmd==Pc::PageLater || cmd==OCHA_ACT_RIGHT) delta=10;
    if (!ok && !delta) return;
    pc.readAuto=0;
    if (ok && row>=bottom) {
        pc.readRow=-1;
        pc.cueTime=min(pc.cueTicks,pc.cueTime+float(h.until)-storyTime()+player.transition.cover);
        if (!entering()) finishLens();
    } else {
        pc.readRow=clamp(row+(ok?10:delta),0,bottom);
    }
}
void readPauseButtons(vector<Button> &b) const {
    auto h=mailPause();
    if (!h) return;
    int row=pauseRow(*h);
    if (row>0) b.push_back(Pc::region(OCHA_ACT_UP,"上滚",{1360,260,414,98}));
    if (row<pauseBottom(*h)) b.push_back(Pc::region(OCHA_ACT_DOWN,"下滚",{1360,595,414,98}));
    b.push_back(Pc::region(OCHA_ACT_CONFIRM,"继续",{1430,896,300,184}));
}
bool deferVoice() const {
    return stage.ready && automatic != 2 && !player.filmActive() &&
           (player.lensTicks || stageDuration()>0);
}
vector<u32> delayedTips;
void deliverPageTips() {
    for (u32 id:delayedTips) pc.enqueueNotice(id);
    delayedTips.clear();
}
void finishLens() {
    deliverPageTips();
    pc.lensLeft = 0;
    pc.cueTime = pc.cueTicks;
    playEffects();
    fade = 1;
    elapsed = 0;
    sound.play(arc, 1, player.scene.voice);
}
void pageDesktop() {
    delayedTips.clear();
    pc.resumeMenu = -1;
    pc.saveTick = 0;
    pc.readRow=-1;
    pc.readAuto=0;
    pc.cueTime = 0;
    pc.cueTicks = stageDuration();
    pc.lensLeft = deferVoice() ? float(player.lensTicks) : 0;
    if (pc.lensLeft)
        fade = 1;
    pc.phone = Pc::Off;
    pc.system = false;
    pc.help = -1;
    pc.overwrite = -1;
    pc.quick = false;
    if (pc.resumeSkip) {
        if (player.menu == Player::Menu::None) {
            if (!player.ended && !player.filmActive())
                automatic = 2;
            pc.resumeSkip = false;
        } else if (player.menu != Player::Menu::Letter && player.menu != Player::Menu::Reply &&
                   player.menu != Player::Menu::Phone)
            pc.resumeSkip = false;
    }
    pc.sub = Pc::Main;
    pc.splash = false;
    pc.letterTime = 0;
    pc.fillTime = Pc::inkTicks;
    pc.lettersPerTick = 1;
    pc.skipTicks=0;
    pc.revealed = false;
    tie(pc.speaker, pc.body) = PcText::split(player.text);
    if (player.text.empty() && !player.backlog.empty() &&
        (outgoingEvent() || player.menu==Player::Menu::Letter || player.menu==Player::Menu::Reply ||
         player.menu==Player::Menu::Timer || player.menu==Player::Menu::Phone)) {
        const auto &last=player.backlog.back();
        auto it=arc.story.find(last.script);
        if (it!=arc.story.end() && last.line<it->second.lines.size())
            tie(pc.speaker,pc.body)=PcText::split(it->second.lines[last.line]);
    }
    pc.edges.clear();
    applyVoice(player.voice);
    if (player.ended) {
        pc.splash = true;
        pc.slide = 0;
        pc.lastChapter = 0;
        pc.force = false;
        return;
    }
    if (player.filmActive() || (!player.choices.empty() && player.menu!=Player::Menu::Forum))
        pc.force = false;
    if (!player.filmActive()) {
        // SC3 has many script files per chapter. The desktop quick list
        // receives one scene save per opening, even when Ctrl is held.
        bool chapter=pc.startPending ||
            (player.card.active() && pc.lastChapter!=player.card.image);
        if (!player.restoredPage) {
            if (pc.settings.autoSave!=0 && chapter) saveQuick(false,true);
            else if (pc.settings.autoSave!=1 && !player.choices.empty() &&
                     player.menu!=Player::Menu::Reply && player.menu!=Player::Menu::Forum) saveQuick(false);
        }
        pc.startPending = false;
        pc.lastChapter = player.chapterPlate;
    }
}
bool isReading() const {
    return !atTitle && pc.phone == Pc::Off && !hidden && panel == Panel::None && tab == Closed &&
           !pc.system && pc.help < 0 && player.choices.empty() && !showing() &&
           !player.text.empty();
}
bool callWindow() const { return player.window==Player::MessageWindow::Phone; }
bool layoutWords() {
    Image dummy;
    return arc.bitmapText(pc.body,dummy,&pc.edges,
                          callWindow()?Book::callWidth:Pc::dialogueWidth,
                          callWindow()?Book::callPitch:Pc::dialoguePitch);
}
bool writesText() const {
    // The phone hides the gear and consumes input, but the message below
    // the handset keeps filling in until it is complete.
    return stage.ready && pc.settings.textSpeed<10 && automatic!=2 &&
           (isReading() || (mobilePanel() && !player.text.empty() &&
                             (player.menu==Player::Menu::None || player.browsing)));
}
bool isTyping() const {
    return !pc.revealed && isReading() && writesText();
}
void tickDesktop(float dt, bool &playing) {
    if (inBackground || !isfinite(dt))
        return;
    dt = clamp(dt, 0.f, .25f);
    pc.clock += dt;
    if (fastStep()) {
        pc.skipTicks+=dt*60;
        playing=true;
    }
    if (pc.intro == Pc::Ready && pc.history.seconds < 35999999) {
        pc.fractionalTime += dt;
        if (pc.fractionalTime >= 1) {
            pc.fractionalTime -= 1;
            ++pc.history.seconds;
        }
    }
    if (pc.intro != Pc::Ready) {
        pc.introTick += dt * 60;
        playing = true;
        // _STARTUP_WIN labels 19..39 fade by 16/256 per tick and
        // allow an input to shorten each 120-tick hold.
        if (pc.intro != Pc::Creating && pc.introTick >= (pc.intro >= Pc::Mages ? 152.f : 45.f))
            nextStartup();
        return;
    }
    if (pc.saveTick > 0) {
        pc.saveTick = max(0.f, pc.saveTick - dt);
        playing = true;
    }
    if (pc.pageTurn > 0) {
        pc.pageTurn = max(0.f, pc.pageTurn - 3.5f * dt);
        playing = true;
    }
    if (pc.tipSeconds > 0 && !atTitle && panel == Panel::None &&
        (tab == Closed || mobilePanel()) && !pc.system && pc.help < 0) {
        pc.tipSeconds = max(0.f, pc.tipSeconds - dt);
        if (!pc.tipSeconds) pc.nextNotice();
        playing = true;
    }
    if (pc.quickTick > 0) {
        pc.quickTick -= dt;
        playing = true;
    }
    if (entering() && !atTitle) {
        if (panel == Panel::None && tab == Closed && !pc.system && pc.phone == Pc::Off) {
            if (pc.lensLeft>0) pc.lensLeft=max(0.f,pc.lensLeft-dt*60);
            else pc.cueTime=min(nextPause(),pc.cueTime+dt*60);
            if (!delayedTips.empty() && pc.cueTime>=pc.cueTicks-windowIn) deliverPageTips();
            if (!entering() || automatic == 2)
                finishLens();
            else if (effectIndex<player.effectCues.size())
                playEffects();
            if (auto h=mailPause();h && automatic==1) {
                pc.readAuto+=dt;
                if (pc.readAuto>=3.f) readPauseInput(*h,OCHA_ACT_CONFIRM);
            }
            playing = true;
        }
        return;
    }
    tickPhone(dt, playing);
    if (atTitle && panel == Panel::None && tab == Closed && pc.help < 0) {
        if (!pc.splash)
            pc.slide = min(1.f, pc.slide + dt * 3.5f);
        playing |= pc.splash || pc.slide < 1;
    }
    if (isReading() && !automatic)
        playing = true;
    if (pc.revealed && pc.fillTime<Pc::inkTicks) {
        pc.fillTime=min(Pc::inkTicks,pc.fillTime+dt*60);
        playing=true;
    }
    if (!pc.revealed && writesText()) {
        if (pc.edges.empty()) {
            if (!layoutWords()) {
                pc.revealed = true;
                return;
            }
        }
        constexpr float rates[] = {10, 16, 24, 30, 36, 42, 50, 60, 80, 100};
        float rate = rates[pc.settings.textSpeed];
        if (pc.settings.sync && player.voice != Player::empty &&
            player.voice < arc.lip.size() / 4 && 8ull + 4ull * player.voice <= arc.lip.size()) {
            u32 ticks = le16(&arc.lip[6 + 4 * player.voice]);
            if (ticks > 2)
                rate = clamp(float(pc.edges.size()) * 6 / ticks, 10.f, 105.f);
        }
        pc.lettersPerTick = rate / 60;
        pc.letterTime += dt * rate;
        if (pc.edges.empty() || pc.letterAlpha(pc.edges.size()-1)==255)
            pc.revealed = true;
        else
            playing = true;
    }
}
void leaveDesktop() {
    show(Panel::None);
    pc.saveTick = 0;
    if (!atTitle && pc.resumeMenu >= 0) {
        pc.system = true;
        focus = exchange(pc.resumeMenu,-1);
    }
}
bool desktopAction(int cmd) {
    if (showing())
        return false;
    if (pc.intro != Pc::Ready) {
        if (cmd == OCHA_ACT_CONFIRM || cmd == Pc::SkipStartup || cmd == Pc::Press ||
            cmd == OCHA_ACT_BACK)
            nextStartup();
        else if (cmd == OCHA_ACT_SKIP) {
            if (pc.freshSystem && host)
                storeSettings();
            pc.intro = Pc::Bink;
            nextStartup();
        }
        return true;
    }
    if (pc.dialHelp) {
        if (cmd==OCHA_ACT_CONFIRM || cmd==OCHA_ACT_BACK || cmd==Pc::Handset)
            pc.dialHelp=false;
        return true;
    }
    if (hasPrompt())
        return questionInput(cmd);
    if (entering() && !atTitle && panel == Panel::None && cmd != Pc::ExitGame) {
        if (auto h=mailPause(); h && cmd!=OCHA_ACT_SKIP) {
            readPauseInput(*h,cmd);
            return true;
        }
        // MACROSYS2 112 checks the confirm key inside each 120-tick
        // wait. One press completes one fragment, including when the
        // script is going to present the final draft for review.
        if (auto h=activeHold(); h && h->typing && cmd==OCHA_ACT_CONFIRM) {
            pc.cueTime=min(pc.cueTicks,pc.cueTime+float(h->until)-storyTime()+player.transition.cover);
            if (!entering()) finishLens();
            else playEffects();
            return true;
        }
        if (cmd==OCHA_ACT_CONFIRM && nextPause()<pc.cueTicks) {
            pc.lensLeft=0;
            pc.cueTime=nextPause();
            fade=1;
            return true;
        }
        if (cmd == OCHA_ACT_CONFIRM || cmd == OCHA_ACT_SKIP)
            finishLens();
        if (cmd != OCHA_ACT_SKIP)
            return true;
    }
    if (cmd == Pc::ExitGame) {
        ask(0);
        return true;
    }
    bool title = atTitle && tab == Closed && panel == Panel::None;
    bool slots = panel == Panel::Load || panel == Panel::Save;
    bool config = panel == Panel::Settings;
    if ((tab == Music || tab == Movies) && mediaInput(cmd))
        return true;
    if (tab == Album && albumInput(cmd == OCHA_ACT_SKIP ? int(Pc::PageLater) : cmd))
        return true;
    // Shift switches the message window independently of the phone.
    // In the inbox Enter and Backspace still act on the handset.
    if (cmd==OCHA_ACT_HIDE_UI && mobilePanel() && !player.text.empty() &&
        player.menu==Player::Menu::None) {
        hidden=!hidden;
        automatic=0;
        return true;
    }
    if (hidden && !mobilePanel() && cmd==OCHA_ACT_CONFIRM)
        return true;
    if (cmd == Pc::ZoomIn || cmd == Pc::ZoomOut) {
        if (mobilePanel() && (tab==Inbox || tab==Sent)) return true;
        cmd = Pc::Handset;
    }
    if (fileIndex>=0 && panel==Panel::None && !hidden) return fileAction(cmd);
    if (forumPanel() && forumAction(cmd)) return true;
    if (pc.pendingMail && (cmd == Pc::Handset || cmd == Pc::PhoneAlert ||
        cmd == OCHA_ACT_CONFIRM) && settleIncoming())
        cmd = Pc::Handset;
    if (mobilePanel() && mobileAction(cmd))
        return true;
    if (cmd == Pc::Handset) {
        if (tab != Closed && fileIndex < 0)
            list(Closed);
        else if (!atTitle && panel == Panel::None && !hidden && fileIndex < 0 && pc.help < 0 &&
                 !pc.system && player.choices.empty() && manualPhone()) {
            u32 signal = player.signal();
            if (signal == 47 && followSignal()) return true;
            if (phoneUnseen()) stopRingtone();
            openPhone(!contactActions(Phone::none).empty()?Pc::PreparedMail:
                      phoneUnseen() ? Pc::NewMail : player.handset.scripted ? Pc::Standby : Pc::Home);
            pc.opening = 0;
        }
        return true;
    }
    if (cmd == OCHA_ACT_SKIP && (slots || config || tab != Closed || pc.help >= 0))
        cmd = Pc::PageLater;
    if (cmd == Pc::PageEarlier || cmd == Pc::PageLater) {
        bool back = cmd == Pc::PageEarlier;
        if (config)
            cmd = back ? Pc::PrevSetting : Pc::NextSetting;
        else if (pc.help >= 0)
            cmd = back ? Pc::HelpPrev : Pc::HelpNext;
        else if (panel == Panel::History || (tab != Closed && tab != Tips)) {
            action(back ? OCHA_ACT_LEFT : OCHA_ACT_RIGHT);
            return true;
        } else if (!slots && tab == Closed) {
            if (!atTitle)
                action(back ? OCHA_ACT_LOG : OCHA_ACT_CONFIRM);
            return true;
        }
    }
    if (tab == Tips && tipAction(cmd))
        return true;
    if (tab == Records) {
        if (cmd == Pc::Achievements || (cmd == OCHA_ACT_BACK && pc.achievements)) {
            focus = page = 0;
            pc.achievements = !pc.achievements;
            return true;
        }
        if (!pc.achievements && (cmd == OCHA_ACT_CONFIRM || cmd == OCHA_ACT_BACK || cmd == Leave)) {
            closeExtra();
            return true;
        }
    }
    if (cmd == Pc::LockCell && !slots && tab == Closed && !config) {
        if (!atTitle)
            action(OCHA_ACT_LOG);
        return true;
    }
    if (config)
        return configInput(cmd);
    if (cmd == Pc::NormalMode) {
        if (!atTitle && tab == Closed && panel == Panel::None)
            action(OCHA_ACT_AUTO);
        return true;
    }
    if (cmd == Pc::ToggleScreen)
        return configChange(cmd);
    if (slots)
        return slotInput(cmd);
    bool modal = pc.help >= 0 || pc.system || title;
    if (modal && (cmd == OCHA_ACT_UP || cmd == OCHA_ACT_DOWN || cmd == OCHA_ACT_CONFIRM)) {
        auto visible = buttons();
        int n = int(visible.size());
        if (!n)
            return true;
        if (cmd == OCHA_ACT_CONFIRM) {
            if (focus >= 0 && focus < n)
                action(visible[focus].command);
        } else if (title && pc.splash) {
            pc.splash = false;
            focus = 0;
        } else
            focus = (focus + (cmd == OCHA_ACT_DOWN ? 1 : n - 1)) % n;
        return true;
    }
    if (pc.help >= 0) {
        if (cmd == Pc::Help || cmd == Pc::HelpBack || cmd == OCHA_ACT_BACK) {
            pc.help = -1;
            focus = atTitle ? 4 : 0;
            if (!atTitle) leaveDesktop();
        } else if (cmd == Pc::HelpPrev || cmd == Pc::HelpNext)
            pc.help = cmd == Pc::HelpNext;
        else if (cmd == OCHA_ACT_LEFT || cmd == OCHA_ACT_RIGHT)
            pc.help ^= 1;
        return true;
    }
    if (cmd == Pc::Help && tab == Closed && !hidden && panel == Panel::None && fileIndex < 0) {
        pc.help = 0;
        if (pc.system) pc.resumeMenu = 8;
        focus = automatic = 0;
        pc.system = false;
        return true;
    }
    if (panel != Panel::None || hidden || fileIndex >= 0 || tab != Closed)
        return false;
    if (title) {
        if (cmd == Pc::Press) {
            pc.splash = false;
            focus = 0;
            return true;
        }
        if (cmd == Pc::TitleLoad || cmd == Pc::TitleExtra) {
            pc.sub = cmd == Pc::TitleLoad ? Pc::Load : Pc::Extra;
            pc.splash = false;
            focus = 0;
            return true;
        }
        if (cmd == OCHA_ACT_BACK || cmd == Pc::CloseTitle) {
            if (pc.sub != Pc::Main) {
                focus = pc.sub == Pc::Load ? 1 : 2;
                pc.sub = Pc::Main;
            } else {
                pc.splash = true;
                focus = 0;
                pc.slide = 0;
            }
            return true;
        }
        if (cmd == OCHA_ACT_RIGHT || cmd == OCHA_ACT_LEFT) {
            if (pc.sub != Pc::Main) {
                action(Pc::CloseTitle);
                return true;
            }
            if (focus == 1 || focus == 2)
                action(focus == 1 ? Pc::TitleLoad : Pc::TitleExtra);
            return true;
        }
        if (cmd == Pc::QuickResume) {
            open(saves.latest);
            return true;
        }
        if (cmd == NewGame) {
            pc.lastChapter = 0;
            pc.reset();
            pc.startPending = true;
        }
        if (cmd == OCHA_ACT_CONFIG || cmd == OCHA_ACT_LOAD || cmd == Pc::QuickList ||
            (cmd >= Tabs && cmd < Tabs + int(Closed))) {
            pc.splash = false;
            pc.sub = Pc::Main;
        }
    }
    if (pc.system) {
        pc.resumeMenu = -1;
        for (int i : {0, 2, 3, 4, 5, 6, 8})
            if (cmd == (i == 5 ? Tabs + int(Tips) : Pc::menuActions[i]))
                pc.resumeMenu = i;
        pc.system = false;
        focus = 0;
        if (cmd == Pc::HideSystem || cmd == OCHA_ACT_BACK || cmd == Pc::System)
            return true;
    } else if (!atTitle && (cmd == Pc::System || cmd == OCHA_ACT_MENU ||
                            (cmd == OCHA_ACT_BACK && !automatic && player.choices.empty()))) {
        if (player.choices.empty()) {
            pc.system = true;
            focus = automatic = 0;
        }
        return true;
    }
    if (cmd == Pc::OpenTitle || cmd == ToTitle) {
        if (!atTitle)
            ask(38);
        return true;
    }
    if (cmd == OCHA_ACT_SAVE || cmd == OCHA_ACT_LOAD || cmd == Pc::QuickList) {
        if (atTitle && cmd == OCHA_ACT_SAVE)
            return true;
        slotPage = 0;
        pc.quick = cmd == Pc::QuickList;
        pc.overwrite = -1;
        saveProgress();
        show(cmd == OCHA_ACT_SAVE ? Panel::Save : Panel::Load);
        return true;
    }
    if (cmd == OCHA_ACT_QSAVE && !atTitle) {
        saveProgress();
        saveQuick(true);
        return true;
    }
    if (cmd == OCHA_ACT_CONFIG)
        pc.config = 0;
    if (cmd == OCHA_ACT_CONFIRM && isTyping() && !automatic) {
        pc.fillTime = pc.edges.empty()?Pc::inkTicks:0;
        pc.revealed = true;
        return true;
    }
    if (cmd==OCHA_ACT_CONFIRM && isReading() && !automatic) {
        if (retryPhoneCall()) return true;
        // The SC3 conditional check follows the text. Keep that line
        // active until advance, then take its unselected path directly.
        if (player.signalRequest() == player.pc) {
            next();
            if (player.menu == Player::Menu::Phone && !player.choices.empty())
                next(int(player.choices.size()) - 1);
            return true;
        }
        auto options=player.offers();
        if (!options.empty() && options.front().request==player.pc) {
            next();
            if (outgoingEvent() && !player.choices.empty()) next(int(player.choices.size())-1);
            return true;
        }
    }
    return false;
}

bool fullExtra() const {
    return (collection.awards >> 48 & 63u) ||
           any_of(begin(RecordsData::endings), end(RecordsData::endings),
                  [&](u32 ending) { return records.got(ending); });
}
bool desktopButtons(vector<Button> &b) const {
    if (showing())
        return false;
    if (pc.intro != Pc::Ready) {
        b = {{Pc::SkipStartup, pc.intro == Pc::Creating ? "确认" : "跳过", 0, 0, 1280, 720}};
        return true;
    }
    if (pc.dialHelp) {
        b={{OCHA_ACT_CONFIRM,"确认",0,0,1280,720}};
        return true;
    }
    if (hasPrompt()) {
        promptButtons(b);
        return true;
    }
    if (tab == Music || tab == Movies) {
        mediaButtons(b);
        return true;
    }
    if (tab == Album) {
        albumButtons(b);
        return true;
    }
    if (tab == Tips) {
        b.clear();
        tipButtons(b);
        return true;
    }
    if (tab == Records && !pc.achievements) {
        b = {{Leave, "返回", 19, 654, 141, 56}, {Pc::Achievements, "本地成就", 19, 12, 272, 68}};
        return true;
    }
    if (forumPanel()) {
        forumButtons(b);
        return true;
    }
    if (mobilePanel()) {
        phoneButtons(b);
        return true;
    }
    if (pc.help >= 0) {
        b = {Pc::region(Pc::HelpPrev, "键盘与鼠标", layout::help[1]),
             Pc::region(Pc::HelpNext, "手柄", layout::help[2]),
             {Pc::PageEarlier, "上一页", 18, 652, 88, 62},
             {Pc::PageLater, "下一页", 106, 652, 69, 62},
             {Pc::HelpBack, "返回", 175, 652, 122, 62}};
        return true;
    }
    if (panel == Panel::Save || panel == Panel::Load) {
        slotButtons(b);
        return true;
    }
    if (panel == Panel::Settings) {
        configButtons(b);
        return true;
    }
    if (hidden && !atTitle && panel==Panel::None && tab==Closed && fileIndex<0) {
        b={{OCHA_ACT_HIDE_UI,"显示文字",0,0,1280,720}};
        return true;
    }
    if (panel != Panel::None || hidden || tab != Closed || fileIndex >= 0)
        return false;
    if (atTitle) {
        b.clear();
        if (pc.splash) {
            b.push_back({Pc::Press, "按回车或点击开始", 0, 0, 1280, 720});
            return true;
        }
        auto add = [&](int id, const char *name) {
            int row = pc.sub == Pc::Extra && !fullExtra() ? 7 + int(b.size()) :
                      Pc::titleRow(pc.sub, int(b.size()));
            b.push_back(Pc::region(id, name, layout::title[row]));
        };
        if (pc.sub == Pc::Main) {
            for (int i = 0; i < 5; ++i)
                add(Pc::mainActions[i], Pc::titleNames[i]);
        } else if (pc.sub == Pc::Load) {
            add(Pc::QuickList, "快速读取");
            add(OCHA_ACT_LOAD, "读取存档");
        } else if (!fullExtra()) {
            add(Tabs + int(Records), names[Records]);
            add(Tabs + int(Tips), names[Tips]);
        } else {
            for (auto t : {Records, Album, Music, Movies, Tips})
                add(Tabs + int(t), names[t]);
        }
        return true;
    }
    if (pc.system) {
        b.clear();
        for (int i = 0; i < int(size(Pc::menuActions)); ++i)
            b.push_back(Pc::region(i == 5 ? Tabs + int(Tips) : Pc::menuActions[i], Pc::menuNames[i],
                                   layout::system[i]));
        return true;
    }
    if (entering()) {
        b.clear();
        readPauseButtons(b);
        return true;
    }
    if (player.choices.empty()) {
        b = {Pc::region(OCHA_ACT_AUTO, "自动", layout::dialogue[1], automatic == 1),
             Pc::region(OCHA_ACT_SKIP, "快进", layout::dialogue[2], automatic == 2),
             Pc::region(Pc::System, "菜单", layout::dialogue[3]),
             Pc::region(Pc::Handset, "手机", {1668, 0, 252, 174})};
        if (!manualPhone()) b.pop_back();
        if (!lastVoice.empty())
            b.push_back(Pc::region(Replay, "重听", {1490, 986, 330, 94}));
        if (pc.settings.tips && pc.tipSeconds > 0 && pc.noticeTip < arc.tips.size())
            b.push_back(Pc::region(LatestTip, "新 TIPS", {571, pc.tipTop(), 747, 100}));
        return true;
    }
    return false;
}

// Methods of Game. The PC presentation and input routes share the same
// player and bookmark format as the touch controls.
static void readerInputs(ocha_session h) {
    auto key = [&](int cmd, const char *code, const char *name) {
        ocha_input(h, cmd, OCHA_DEV_KEY, code, name);
    };
    key(OCHA_ACT_CONFIRM, "Enter", "确认");
    key(OCHA_ACT_CONFIRM, "Space", "确认");
    key(OCHA_ACT_BACK, "Escape", "返回");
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
    key(Pc::System, "Digit1", "系统菜单");
    key(Pc::Handset, "KeyZ", "手机");
    key(Pc::Handset, "KeyC", "手机");
    key(Pc::LockCell, "Insert", "回看 / 存档锁定 / 播放模式");
    key(Pc::PageEarlier, "KeyQ", "上一页");
    key(Pc::PageEarlier, "PageUp", "上一页 / 回看");
    key(Pc::PageLater, "PageDown", "下一页");
    key(OCHA_ACT_AUTO, "Delete", "自动");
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
    if (pc.freshSystem)
        s = {};
    s.fingerprint = arc.fingerprint;
    cinema.volume = s.movie;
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
void recordStamp(int index) {
    auto &stamp = pc.history.cells[index];
    u32 previous = stamp.revision;
    stamp = PcHistory::now(signature(physicalMark(index)), pc.history.seconds);
    stamp.revision = previous == UINT32_MAX ? 1 : previous + 1;
    if (host)
        pc.pendingShot = index;
    storeHistory();
}
void captureSlot() {
    if (!host || !stage.ready || pc.pendingShot < 0)
        return;
    int index = exchange(pc.pendingShot, -1);
    auto &stamp = pc.history.cells[index];
    if (!player.mark.page || stamp.signature != signature(player.mark))
        return;
    stage.scene(arc, player, previous, fade, u64(elapsed), u64(previousTime));
    if (cinema.texture && player.videoLayer != Player::empty && cinema.route == arc.film(player.videoLayer))
        stage.drawQuad(cinema.texture, 0, 0, 1280, 720, white, false);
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
    sound.volume[1] = float(saves.volume[1]) * s.voice[slot] / 25;
    if (s.skipVoice && (pc.force || automatic == 2))
        sound.tracks[1].reset();
}
void storeSettings() {
    cinema.volume = pc.settings.movie;
    volumes();
    applyVoice(player.voice);
    if (!host)
        return;
    if (!runtime::writeSaveFile(ocha_save_dir(host), Pc::prefs, &pc.settings, sizeof pc.settings))
        message("设置保存失败");
    persist();
    saveProgress();
}
int onConfig(ocha_session h, ocha_event e) {
    auto r = Reader::onConfig(h, e);
    if (panel == Panel::Settings)
        applyVoice(player.voice);
    return r;
}
int onInput(ocha_session h, ocha_event e) {
    if (e->action == Pc::HoldSkip) {
        if (e->phase == OCHA_PHASE_UP) {
            if (pc.force)
                automatic = 0;
            pc.force = false;
        } else if (!atTitle && panel == Panel::None && tab == Closed && player.choices.empty() &&
                   !showing() && !pc.system && pc.help < 0) {
            pc.force = true;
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
void saveQuick(bool notify) {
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
    b.quick[b.head] = saves.quick = player.mark;
    b.recent[b.head] = preview();
    recordStamp(ExtraSlots::total + slot);
    if (storeSlots() && (!host || persist()) && notify)
        pc.quickTick = 1.5f;
}
void saveManual(int n) {
    if (n < 0 || n >= ExtraSlots::total || atTitle || locked(n))
        return;
    (n < 12 ? saves.slots[n] : pc.book->spare[n - 12]) = player.mark;
    pc.book->manual[n] = preview();
    recordStamp(n);
    if (storeSlots() && (!host || persist()))
        show(Panel::None);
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
void pageDesktop() {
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
    pc.revealed = false;
    tie(pc.speaker, pc.body) = PcText::split(player.text);
    pc.edges.clear();
    applyVoice(player.voice);
    if (player.ended) {
        pc.splash = true;
        pc.slide = 0;
        pc.lastChapter = 0;
        pc.force = false;
        return;
    }
    if (player.filmActive() || !player.choices.empty())
        pc.force = false;
    if (!player.filmActive() && pc.settings.autoSave && pc.lastChapter != player.script &&
        pc.lastChapter)
        saveQuick(false);
    else if (pc.settings.autoSave == 2 && !player.choices.empty() &&
             player.menu != Player::Menu::Reply)
        saveQuick(false);
    if (!player.filmActive())
        pc.lastChapter = player.script;
}
bool isReading() const {
    return !atTitle && pc.phone == Pc::Off && !hidden && panel == Panel::None && tab == Closed &&
           !pc.system && pc.help < 0 && player.choices.empty() && !showing() &&
           !player.text.empty();
}
bool isTyping() const {
    return isReading() && stage.ready && !pc.revealed && pc.settings.textSpeed < 4 &&
           automatic != 2;
}
void tickDesktop(float dt, bool &playing) {
    if (inBackground || !isfinite(dt))
        return;
    dt = clamp(dt, 0.f, .25f);
    pc.clock += dt;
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
    if (pc.quickTick > 0) {
        pc.quickTick -= dt;
        playing = true;
    }
    if (pc.phone != Pc::Off && pc.opening < 1) {
        pc.opening = min(1.f, pc.opening + dt * 4.4f);
        playing = true;
    }
    if (atTitle && panel == Panel::None && tab == Closed && pc.help < 0) {
        if (!pc.splash)
            pc.slide = min(1.f, pc.slide + dt * 3.5f);
        playing |= pc.splash || pc.slide < 1;
    }
    if (isTyping()) {
        if (pc.edges.empty()) {
            Image dummy;
            if (!arc.bitmapText(pc.body, dummy, &pc.edges, Pc::dialogueWidth, Pc::dialoguePitch)) {
                pc.revealed = true;
                return;
            }
        }
        constexpr float rates[] = {12, 24, 42, 70};
        float rate = rates[pc.settings.textSpeed];
        if (pc.settings.sync && player.voice != Player::empty &&
            player.voice < arc.lip.size() / 4 && 8ull + 4ull * player.voice <= arc.lip.size()) {
            u32 ticks = le16(&arc.lip[6 + 4 * player.voice]);
            if (ticks > 2)
                rate = clamp(float(pc.edges.size()) * 6 / ticks, 10.f, 105.f);
        }
        pc.letterTime += dt * rate;
        if (pc.letterTime >= pc.edges.size())
            pc.revealed = true;
        else
            playing = true;
    }
}
bool configChange(int cmd, int delta = 1) {
    auto &s = pc.settings;
    auto inc = [&](auto &v, int maximum = 5) {
        v = (int(v) + delta + maximum + 1) % (maximum + 1);
    };
    if (cmd >= Pc::VoiceCell && cmd < Pc::VoiceCell + 12)
        inc(s.voice[cmd - Pc::VoiceCell]);
    else if (cmd >= Pc::VoiceToggle && cmd < Pc::VoiceToggle + 12) {
        int i = cmd - Pc::VoiceToggle;
        if (s.voice[i]) {
            pc.unmute[i] = s.voice[i];
            s.voice[i] = 0;
        } else
            s.voice[i] = pc.unmute[i] ? pc.unmute[i] : 5;
    } else if (cmd >= Volume && cmd < Volume + 3)
        inc(saves.volume[cmd - Volume]);
    else if (cmd == Speed)
        inc(saves.speed, 4);
    else if (cmd == Pc::Rate)
        inc(s.textSpeed, 4);
    else if (cmd == Pc::MovieVolume)
        inc(s.movie);
    else if (cmd == Pc::ToggleSync)
        s.sync ^= 1;
    else if (cmd == Pc::ToggleVoice)
        s.skipVoice ^= 1;
    else if (cmd == Pc::TogglePhone)
        s.phoneStop ^= 1;
    else if (cmd == Pc::ToggleTips)
        s.tips ^= 1;
    else if (cmd == Pc::ToggleAutoSave)
        inc(s.autoSave, 2);
    else if (cmd == SkipRead) {
        progress.skipAll = !progress.skipAll;
        ++pendingRead;
    } else if (cmd == Pc::ResetPage) {
        if (!pc.config) {
            s.textSpeed = saves.speed = 2;
            s.autoSave = progress.skipAll = 0;
            s.phoneStop = s.tips = 1;
            ++pendingRead;
        } else if (pc.config == 1) {
            saves.volume[0] = 2;
            saves.volume[1] = 5;
            saves.volume[2] = 3;
            s.movie = 5;
            s.sync = s.skipVoice = 1;
        } else
            s.voice.fill(5);
    } else
        return false;
    storeSettings();
    return true;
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
    if (hasPrompt())
        return questionInput(cmd);
    bool title = atTitle && tab == Closed && panel == Panel::None;
    bool slots = panel == Panel::Load || panel == Panel::Save;
    bool config = panel == Panel::Settings;
    if (pc.phone != Pc::Off) {
        if (cmd == Pc::Handset || cmd == OCHA_ACT_BACK || cmd == Pc::PhoneReturn) {
            pc.phone = pc.phone == Pc::Home || cmd == Pc::Handset ? Pc::Off : Pc::Home;
            focus = 0;
            return true;
        }
        if (cmd >= OCHA_ACT_UP && cmd <= OCHA_ACT_RIGHT) {
            int d = cmd == OCHA_ACT_UP || cmd == OCHA_ACT_LEFT ? -1 : 1;
            if (pc.phone == Pc::Contacts)
                pc.address = clamp(pc.address + d, 0, max(0, int(arc.contacts.size()) - 1));
            else {
                int count = pc.phone == Pc::Home ? 4 : 2;
                focus = (focus + d + count) % count;
            }
            return true;
        }
        if (cmd == OCHA_ACT_CONFIRM) {
            auto v = buttons();
            if (size_t(focus) < v.size())
                action(v[focus].command);
            return true;
        }
        if (cmd == Pc::BookList) {
            pc.phone = Pc::Contacts;
            focus = pc.address = 0;
            return true;
        }
        if (cmd == Pc::PhoneSettings) {
            pc.phone = Pc::SettingsPage;
            focus = 0;
            return true;
        }
        if (cmd == Prev || cmd == More) {
            pc.address =
                clamp(pc.address + (cmd == Prev ? -1 : 1), 0, max(0, int(arc.contacts.size()) - 1));
            return true;
        }
        if (cmd >= Tabs && cmd < Tabs + int(Closed)) {
            pc.phone = Pc::Off;
            list(Tab(cmd - Tabs));
        }
        return true;
    }
    if (cmd == Pc::Handset) {
        if (tab != Closed && fileIndex < 0)
            list(Closed);
        else if (!atTitle && panel == Panel::None && !hidden && fileIndex < 0 && pc.help < 0 &&
                 !pc.system && player.choices.empty()) {
            pc.phone = Pc::Home;
            pc.opening = 0;
            focus = automatic = 0;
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
            list(Closed);
            return true;
        }
    }
    if (cmd == Pc::LockCell && !slots && tab == Closed && !config) {
        if (!atTitle)
            action(OCHA_ACT_LOG);
        return true;
    }
    if (cmd == Pc::ToggleScreen) {
        pc.fullscreen = !pc.fullscreen;
        tell(OCHA_NOTICE_FULLSCREEN, pc.fullscreen ? "1" : "0");
        return true;
    }
    if (slots)
        return slotInput(cmd);
    bool modal = pc.help >= 0 || pc.system || title || config;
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
            focus = 0;
        } else if (cmd == Pc::HelpPrev || cmd == Pc::HelpNext || cmd == OCHA_ACT_LEFT ||
                   cmd == OCHA_ACT_RIGHT)
            pc.help ^= 1;
        return true;
    }
    if (cmd == Pc::Help && tab == Closed && !hidden && panel == Panel::None && fileIndex < 0) {
        pc.help = 0;
        focus = automatic = 0;
        pc.system = false;
        return true;
    }
    if (config) {
        if (cmd == Pc::ResetPage) {
            ask(52);
            return true;
        }
        if (cmd == Close || cmd == OCHA_ACT_BACK) {
            storeSettings();
            show(Panel::None);
            return true;
        }
        if (cmd == Pc::PrevSetting || cmd == Pc::NextSetting) {
            pc.config = (pc.config + (cmd == Pc::PrevSetting ? 2 : 1)) % 3;
            focus = 0;
            return true;
        }
        if (cmd == OCHA_ACT_RIGHT || cmd == OCHA_ACT_LEFT) {
            auto b = buttons();
            if (size_t(focus) < b.size())
                configChange(b[focus].command, cmd == OCHA_ACT_RIGHT ? 1 : -1);
            return true;
        }
        configChange(cmd);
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
        }
        if (cmd == OCHA_ACT_CONFIG || cmd == OCHA_ACT_LOAD || cmd == Pc::QuickList ||
            (cmd >= Tabs && cmd < Tabs + int(Closed))) {
            pc.splash = false;
            pc.sub = Pc::Main;
        }
    }
    if (pc.system) {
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
    if (cmd == Pc::OpenTitle || cmd == ToTitle || cmd == Pc::ExitGame) {
        if (!atTitle)
            ask(cmd == Pc::ExitGame ? 0 : 38);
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
        pc.revealed = true;
        return true;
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
    if (hasPrompt()) {
        promptButtons(b);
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
    if (pc.phone != Pc::Off) {
        b.clear();
        if (pc.phone == Pc::Home) {
            int commands[] = {Tabs, Pc::BookList, Tabs + int(Forum), Pc::PhoneSettings};
            const char *icons[] = {"邮件", "通讯录", "@channel", "设置"};
            for (int i = 0; i < 4; ++i)
                b.push_back({commands[i], icons[i], 770.f + i * 82, 442, 81, 83});
        } else if (pc.phone == Pc::Contacts) {
            b = {{Prev, "上一个", 785, 445, 131, 60}, {More, "下一个", 945, 445, 131, 60}};
        } else {
            b = {{Tabs + int(Wallpaper), "手机壁纸", 783, 301, 294, 65},
                 {Tabs + int(Ringtone), "来电铃声", 783, 377, 294, 65}};
        }
        b.push_back({Pc::PhoneReturn, "返回", 843, 603, 171, 63});
        return true;
    }
    if (pc.help >= 0) {
        b = {{pc.help ? Pc::HelpPrev : Pc::HelpNext, pc.help ? "键盘与鼠标" : "手柄", 908, 666, 170,
              44},
             {Pc::HelpBack, "返回", 1090, 666, 152, 44}};
        return true;
    }
    if (panel == Panel::Save || panel == Panel::Load) {
        slotButtons(b);
        return true;
    }
    if (panel == Panel::Settings) {
        b.clear();
        auto row = [&](int cmd, const string &name, int id) {
            b.push_back(Pc::region(cmd, name, layout::settings[id]));
        };
        if (!pc.config) {
            row(Pc::TogglePhone, "收到邮件停止快进", 5);
            row(Pc::ToggleTips, "新 TIPS 提示", 6);
            row(Pc::ToggleAutoSave, "自动快速保存", 7);
            row(Pc::Rate, "消息速度", 13);
            row(Speed, "自动等待时间", 14);
            row(SkipRead, "快进模式", 15);
        } else if (pc.config == 1) {
            row(Volume + 1, "语音音量", 16);
            row(Volume, "音乐音量", 17);
            row(Volume + 2, "音效音量", 18);
            row(Pc::MovieVolume, "影片音量", 19);
            row(Pc::ToggleSync, "语音同步", 20);
            row(Pc::ToggleVoice, "语音快进", 21);
        } else {
            static const char *cast[] = {"红莉栖",     "真由理",   "铃羽",     "琉华",
                                         "菲莉丝",     "萌郁",     "冈部",     "桥田",
                                         "天王寺裕吾", "天王寺绹", "中钵博士", "其他"};
            for (int i = 0; i < 12; ++i) {
                row(Pc::VoiceCell + i, string(cast[i]) + "音量", 22 + i);
                row(Pc::VoiceToggle + i, string(cast[i]) + "静音", 34 + i);
            }
        }
        b.push_back({Pc::PrevSetting, "上一页", 84, 660, 139, 46});
        b.push_back({Pc::NextSetting, "下一页", 235, 660, 139, 46});
        b.push_back({Pc::ResetPage, "恢复默认", 408, 660, 160, 46});
        b.push_back({Close, "返回", 1060, 660, 152, 46});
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
    if (player.choices.empty()) {
        b = {Pc::region(OCHA_ACT_AUTO, "自动", layout::dialogue[1], automatic == 1),
             Pc::region(OCHA_ACT_SKIP, "快进", layout::dialogue[2], automatic == 2),
             Pc::region(Pc::System, "菜单", layout::dialogue[3]),
             Pc::region(Pc::Handset, "手机", {1668, 0, 252, 174})};
        if (!lastVoice.empty())
            b.push_back(Pc::region(Replay, "重听", {1490, 986, 330, 94}));
        if (pc.settings.tips && player.latestTip < arc.tips.size())
            b.push_back(Pc::region(LatestTip, "新 TIPS", {856, 54, 762, 100}));
        return true;
    }
    return false;
}
float phoneOffset() const {
    return 720 * (1 - pc.opening) * (1 - pc.opening);
}
bool touchSetting(float x, float y) {
    for (auto &b : buttons()) {
        if (!b.hit(x, y))
            continue;
        int id = b.command;
        auto &s = pc.settings;
        auto step = [&](float a, float z, int count = 5) {
            return u32(roundf(clamp((x - a) / (z - a), 0.f, 1.f) * count));
        };
        if (x < 328)
            return false;
        if (id == Speed)
            saves.speed = step(338, 592, 4);
        else if (id == Pc::Rate)
            s.textSpeed = step(338, 592, 4);
        else if (id == Pc::MovieVolume)
            s.movie = step(358, 603);
        else if (id >= Volume && id < Volume + 3)
            saves.volume[id - Volume] = step(358, 603);
        else if (id >= Pc::VoiceCell && id < Pc::VoiceCell + 12)
            s.voice[id - Pc::VoiceCell] = u8(step(367, 608));
        else
            return false;
        pressed = 0;
        storeSettings();
        return true;
    }
    return false;
}

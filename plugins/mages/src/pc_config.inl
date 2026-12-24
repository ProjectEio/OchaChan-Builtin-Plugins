// One dot is drawn per slider. The controls and cursor use design coordinates
// from Game.exe, including the distinct offsets of the three notebook pages.
void applyResolution() {
    if (!host || pc.resolutionApplied == pc.settings.resolution)
        return;
    // Let the owner of the Flutter SurfaceProducer size the buffer. The
    // OCHA_SURFACE event supplies the actual EGL viewport after reattachment.
    constexpr const char *modes[]{"1024x576", "1280x720", "1920x1080"};
    int mode = min(2, int(pc.settings.resolution));
    if (pc.resolutionApplied >= 0 || mode != 1)
        tell(OCHA_NOTICE_SURFACE_SIZE, modes[mode]);
    pc.resolutionApplied = mode;
}
void mixSettings() {
    auto &s = pc.settings;
    for (int i = 0; i < 3; ++i)
        saves.volume[i] = (s.mix[i] + 10) / 20;
    saves.speed = (s.autoRate * 4 + 5) / 10;
    cinema.volume = s.movie;
    {
        lock_guard<mutex> guard(sound.lock);
        for (int i = 0; i < 3; ++i)
            sound.volume[i] = s.mix[i] * .01f;
    }
    applyVoice(player.voice);
}
void toggleScreen(bool on) {
    if (pc.settings.fullscreen == on)
        return;
    pc.settings.fullscreen = on;
    tell(OCHA_NOTICE_FULLSCREEN, on ? "1" : "0");
}
bool configChange(int cmd, int delta = 1) {
    auto &s = pc.settings;
    auto shift = [&](auto &v, int step = 5, int last = 100) {
        v = clamp(int(v) + delta * step, 0, last);
    };
    if (cmd >= Pc::VoiceCell && cmd < Pc::VoiceCell + 12)
        shift(s.voice[cmd - Pc::VoiceCell]);
    else if (cmd >= Pc::VoiceToggle && cmd < Pc::VoiceToggle + 12) {
        int i = cmd - Pc::VoiceToggle;
        if (s.voice[i]) {
            pc.unmute[i] = s.voice[i];
            s.voice[i] = 0;
        } else
            s.voice[i] = pc.unmute[i] ? pc.unmute[i] : 100;
    } else if (cmd >= Volume && cmd < Volume + 3)
        shift(s.mix[cmd - Volume]);
    else if (cmd == Speed)
        shift(s.autoRate, 1, 10);
    else if (cmd == Pc::Rate)
        shift(s.textSpeed, 1, 10);
    else if (cmd == Pc::MovieVolume)
        shift(s.movie);
    else if (cmd == Pc::ToggleSync)
        s.sync ^= 1;
    else if (cmd == Pc::ToggleVoice)
        s.skipVoice ^= 1;
    else if (cmd == Pc::TogglePhone)
        s.phoneStop ^= 1;
    else if (cmd == Pc::ToggleTips)
        s.tips ^= 1;
    else if (cmd == Pc::ToggleAutoSave)
        s.autoSave = (s.autoSave + 3 + delta) % 3;
    else if (cmd == Pc::FullMode || cmd == Pc::WindowMode || cmd == Pc::ToggleScreen)
        toggleScreen(cmd == Pc::ToggleScreen ? !s.fullscreen : cmd == Pc::FullMode);
    else if (cmd == Pc::StepResolution || (cmd >= Pc::Resolution && cmd < Pc::Resolution + 3)) {
        s.resolution = cmd == Pc::StepResolution ? (s.resolution + delta + 3) % 3 : cmd - Pc::Resolution;
        applyResolution();
    } else if (cmd == SkipRead) {
        progress.skipAll = !progress.skipAll;
        ++pendingRead;
    } else if (cmd == Pc::ResetPage) {
        Settings defaults;
        if (!pc.config) {
            s.textSpeed = defaults.textSpeed;
            s.autoRate = defaults.autoRate;
            s.autoSave = defaults.autoSave;
            progress.skipAll = 0;
            s.phoneStop = s.tips = 1;
            toggleScreen(false);
            s.resolution = defaults.resolution;
            applyResolution();
            ++pendingRead;
        } else if (pc.config == 1) {
            s.mix = defaults.mix;
            s.movie = defaults.movie;
            s.sync = defaults.sync;
            s.skipVoice = defaults.skipVoice;
        } else {
            pc.unmute.fill(0);
            s.voice = defaults.voice;
        }
    } else
        return false;
    storeSettings();
    return true;
}
int configCount() const {
    return pc.config == 2 ? 12 : pc.config == 1 ? 6 : 8;
}
void configButtons(vector<Button> &b) const {
    b.clear();
    auto row = [&](int cmd, const string &name, int id) {
        b.push_back(Pc::region(cmd, name, layout::settings[id]));
    };
    if (!pc.config) {
        row(Pc::TogglePhone, "收到邮件停止快进", 5);
        row(Pc::ToggleTips, "新 TIPS 提示", 6);
        row(Pc::ToggleAutoSave, "自动快速保存", 7);
        b.push_back(Pc::region(Pc::ToggleScreen, "全屏", {153, 442, 374, 38}));
        b.push_back(Pc::region(Pc::StepResolution, "分辨率", {153, 504, 374, 41}));
        row(Pc::Rate, "消息速度", 13);
        row(Speed, "自动等待时间", 14);
        row(SkipRead, "快进模式", 15);
        row(Pc::WindowMode, "窗口", 9);
        row(Pc::FullMode, "全屏", 8);
        row(Pc::Resolution, "1024 × 576", 10);
        row(Pc::Resolution + 1, "1280 × 720", 11);
        row(Pc::Resolution + 2, "1920 × 1080", 12);
    } else if (pc.config == 1) {
        row(Volume + 1, "语音音量", 16);
        row(Volume, "音乐音量", 17);
        row(Volume + 2, "音效音量", 18);
        row(Pc::MovieVolume, "影片音量", 19);
        row(Pc::ToggleSync, "语音同步", 20);
        row(Pc::ToggleVoice, "语音快进", 21);
    } else {
        static const char *cast[] = {"红莉栖", "真由理", "铃羽", "琉华", "菲莉丝", "萌郁", "冈部",
                                     "桥田", "天王寺裕吾", "天王寺绹", "中钵博士", "其他"};
        for (int i = 0; i < 12; ++i)
            row(Pc::VoiceCell + i, string(cast[i]) + "音量", 22 + i);
        for (int i = 0; i < 12; ++i)
            row(Pc::VoiceToggle + i, string(cast[i]) + "静音", 34 + i);
    }
    for (int i = 0; i < 3; ++i)
        row(Pc::FlipConfig + i, i == 0 ? "基本设定" : i == 1 ? "声音设定" : "角色语音", i + 2);
    b.push_back({Pc::PrevSetting, "上一页", 224, 656, 52, 51});
    b.push_back({Pc::NextSetting, "下一页", 276, 656, 84, 51});
    b.push_back({Pc::ResetPage, "恢复默认", pc.config == 2 ? 241.f : 368.f, 657, 124, 47});
    b.push_back({Close, "返回", pc.config == 2 ? 715.f : 557.f, 650, 118, 67});
}
bool configInput(int cmd) {
    if (cmd == Close || cmd == OCHA_ACT_BACK || cmd == OCHA_ACT_CONFIG) {
        storeSettings();
        leaveDesktop();
        if (atTitle)
            focus = 3;
        return true;
    }
    if (cmd == Pc::NextSetting || cmd == Pc::PrevSetting ||
        (cmd >= Pc::FlipConfig && cmd < Pc::FlipConfig + 3)) {
        int prior = pc.config;
        pc.config = cmd == Pc::NextSetting ? (pc.config + 1) % 3 :
                    cmd == Pc::PrevSetting ? (pc.config + 2) % 3 : cmd - Pc::FlipConfig;
        if (pc.config != prior)
            pc.pageTurn = 1;
        focus = 0;
        return true;
    }
    if (cmd == Pc::ResetPage || cmd == Pc::NormalMode) {
        ask(52);
        return true;
    }
    int count = configCount();
    focus = clamp(focus, 0, count - 1);
    if (cmd == OCHA_ACT_UP || cmd == OCHA_ACT_DOWN)
        focus = (focus + (cmd == OCHA_ACT_UP ? count - 1 : 1)) % count;
    else if (cmd == Pc::LockCell && pc.config == 2)
        configChange(Pc::VoiceToggle + focus);
    else if (cmd == OCHA_ACT_LEFT || cmd == OCHA_ACT_RIGHT || cmd == OCHA_ACT_CONFIRM) {
        auto b = buttons();
        if (size_t(focus) < b.size())
            configChange(b[focus].command, cmd == OCHA_ACT_LEFT ? -1 : 1);
    } else {
        auto b = buttons();
        for (int i = 0; i < count; ++i)
            if (b[i].command == cmd)
                focus = i;
        if (cmd >= Pc::VoiceToggle && cmd < Pc::VoiceToggle + 12)
            focus = cmd - Pc::VoiceToggle;
        if (cmd == Pc::FullMode || cmd == Pc::WindowMode)
            focus = 3;
        if (cmd >= Pc::Resolution && cmd < Pc::Resolution + 3)
            focus = 4;
        configChange(cmd);
    }
    return true;
}
bool touchSetting(float x, float y) {
    auto choices = buttons();
    for (int i = 0; i < int(choices.size()); ++i) {
        const auto &b = choices[i];
        if (!b.hit(x, y))
            continue;
        int id = b.command;
        auto &s = pc.settings;
        auto step = [&](float from, float to, int levels) {
            return int(roundf(clamp((x * 1.5f - from) / (to - from), 0.f, 1.f) * levels));
        };
        if (id == Speed)
            s.autoRate = step(518, 879, 10);
        else if (id == Pc::Rate)
            s.textSpeed = step(526, 884, 10);
        else if (id == Pc::MovieVolume)
            s.movie = step(539, 903, 100);
        else if (id >= Volume && id < Volume + 3)
            s.mix[id - Volume] = u8(step(539, 903, 100));
        else if (id >= Pc::VoiceCell && id < Pc::VoiceCell + 12)
            s.voice[id - Pc::VoiceCell] = u8(step(545, 909, 100));
        else
            return false;
        focus = i;
        pressed = 0;
        storeSettings();
        return true;
    }
    return false;
}
void configScreen() {
    auto &s = pc.settings;
    backdrop("config");
    float shift = pc.pageTurn * pc.pageTurn * 181.f;
    auto paste = [&](int x, int y, int w, int h, float dx, float dy) {
        pcChip("config", x, y, w, h, dx + shift, dy);
    };
    paste(pc.config * 956, 1128, 948, 904, 82.5f, 94.5f);
    auto dot = [&](float x, float y) {
        paste(2592, 0, 28, 32, x - 14, y - 16);
    };
    int row = clamp(hasPrompt() ? pc.returnFocus : focus, 0, configCount() - 1);
    float mark = 0;
    if (!pc.config) {
        auto word = [&](int line, float y) {
            paste(1920, 155 + 36 * line, 268, 36, 765, y);
        };
        word(s.phoneStop ? 0 : 1, 262.5f);
        word(s.tips ? 0 : 1, 322.5f);
        word(6 + s.autoSave, 384);
        paste(1932, 574, 217, 92, s.fullscreen ? 699 : 501, 415.5f);
        paste(1933, 521, 185, 52, 522, 435);
        paste(2130, 521, 191, 52, 718.5f, 435);
        dot(581 + s.resolution * 130.f, 517.5f);
        dot(526 + s.textSpeed * 35.8f, 687);
        dot(518 + s.autoRate * 36.1f, 742.5f);
        word(progress.skipAll ? 5 : 4, 786);
        constexpr float lines[] = {292.5f, 352.5f, 412.5f, 472.5f, 535.5f, 701.5f, 757.5f, 817.5f};
        mark = lines[row];
    } else if (pc.config == 1) {
        int levels[]{s.mix[1], s.mix[0], s.mix[2], int(s.movie)};
        for (int i = 0; i < 4; ++i)
            dot(539 + 3.64f * levels[i], 277.5f + i * 60);
        paste(1920, s.sync ? 154 : 190, 50, 36, 613.5f, 501);
        paste(1920, s.skipVoice ? 154 : 190, 50, 36, 613.5f, 564);
        mark = 297 + row * 60;
    } else {
        for (int i = 0; i < 12; ++i) {
            if (s.voice[i])
                paste(2340, 46, 59, 56, 162, 249 + i * 46.5f);
            dot(545 + 3.64f * s.voice[i], 279.75f + i * 46.5f);
        }
        mark = 297 + row * 46.5f;
    }
    float length = !pc.config ? 777 : 805;
    chip("config", 1922, 0, 648, 29, layout::px(151 + shift), layout::px(mark - 15), layout::px(length),
         layout::px(29));
    paste(2166, 574, 150, 50, 733.5f, 915);
    paste(2173, 634, 40, 29, 741.f + pc.config * 46, 928.5f);
    if (pc.config != 2)
        pcChip("config", 1372, 1081, 861, 47, 108, 987);
    else
        pcChip("config", 6, 1085, 1142, 42, 102, 991.5f);
}

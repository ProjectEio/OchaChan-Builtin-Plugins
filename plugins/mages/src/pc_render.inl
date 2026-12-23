// Source rectangles are in the PC atlas's 1920x1080 coordinate system.
void chip(const char *sheet, int sx, int sy, int sw, int sh, float x, float y, float w, float h,
          u32 tint = white) {
    if (!stage.ready)
        return;
    auto key = "ui/" + string(sheet) + "/" + to_string(sx) + "/" + to_string(sy) + "/" +
               to_string(sw) + "/" + to_string(sh);
    auto t = stage.texture(arc, key);
    if (t.id)
        stage.drawQuad(t.id, x, y, w, h, tint, false);
}
void pcChip(const char *sheet, int sx, int sy, int w, int h, float x, float y, u32 tint = white) {
    chip(sheet, sx, sy, w, h, layout::px(x), layout::px(y), layout::px(w), layout::px(h), tint);
}
void highlight(float x, float y, float width, int color = 0) {
    chip("data01", 65, color * 32, 94, 32, layout::px(x), layout::px(y), layout::px(width), layout::px(32));
}
enum class Prompt { Select, Back, CG, Settings, History, Help, Save, Library, Tracks, Glossary, Choose };
void prompt(Prompt p) {
    // The original has keyboard legends for each screen in data01.
    static constexpr layout::Box hints[] = {
        {29,1536,473,41}, {29,1579,172,41}, {29,1621,918,40}, {29,1663,476,41},
        {29,1705,550,40}, {29,1747,329,41}, {1565,1536,698,41}, {1565,1579,650,41},
        {1565,1621,874,40}, {1565,1663,739,41}, {1565,1705,355,40}};
    auto r = hints[int(p)];
    pcChip("data01", r.x, r.y, r.w, r.h, 29, p == Prompt::Glossary ? 995.5f : 994.f);
}
void titleMenu() {
    // Annotation leaders are independent sprites over the moving satellite.
    // Its Bink frame has transparency, so all of these must be painted last.
    int tick = int(fmod(pc.clock, 4.f) * 60);
    pcChip("title_chip", 277, 1135, 229, 103, 150, 602);
    for (int i = 0; i <= (tick / 20) % 3; ++i)
        pcChip("title_chip", 353 + (i == 2 ? 93 : i * 47), 1361, 44, 6, 157 + i * 46.5f, 743);
    auto leader = [&](int start, int length, int u, int v, int w, int h, float x, float y) {
        int age = (tick + 240 - start) % 240;
        if (age >= length)
            return;
        auto light = u32(min(255, min(age, length - age) * 32));
        pcChip("title_chip", u, v, w, h, x, y, (light << 24) | 0xffffff);
    };
    leader(0, 165, 0, 1130, 265, 108, 132, -1);
    leader(57, 154, 0, 1243, 395, 108, 96, 287);
    leader(92, 171, 0, 1355, 340, 116, 96, 453);
    pcChip("title_chip", 0, 1497, 576, 15, 648, 148);
    if (pc.splash) {
        auto glow = u32(146 + 109 * sin(pc.clock * 3.14159265f));
        pcChip("title_chip", 124, 1080, 378, 47, 790.5f, 621, (glow << 24) | 0xffffff);
        return;
    }
    for (int i = 0; i < 5; ++i) {
        auto r = layout::title[i];
        bool selected = pc.sub == Pc::Main ? (pressed ? pressed == Pc::mainActions[i] : focus == i)
                                          : (pc.sub == Pc::Load ? i == 1 : i == 2);
        int u = (i == 4 ? 2324 : 1922) + (selected ? 0 : 201);
        int v = i == 4 ? 0 : i * 50;
        pcChip("title_chip", u, v, 198, 48, r.x + 2.5f, 114.75f + i * 118.5f);
    }
    if (pc.sub != Pc::Main) {
        int start = pc.sub == Pc::Load ? 5 : fullExtra() ? 9 : 7;
        int end = start == 9 ? 13 : start + 1;
        float first = layout::px(layout::title[start].y + 18);
        float last = layout::px(layout::title[end].y + 18);
        stage.drawColorRect(1031, first, 1, last - first + 1, 0xdde1e5ed);
        for (int i = start; i <= end; ++i)
            stage.drawColorRect(1021, layout::px(layout::title[i].y + 18), 11, 1, 0xdde1e5ed);
        int link = pc.sub == Pc::Load ? 1 : 2;
        stage.drawColorRect(1031, layout::px(layout::title[link].y + 23), 8, 1, 0xdde1e5ed);
    }
    prompt(Prompt::Select);
}
void backdrop(const char *sheet) {
    chip(sheet, 0, 0, 1920, 1080, 0, 0, 1280, 720, 0xffffffff);
}
void ink(const string &text, float x, float y, float size, float width, u32 color = white,
         bool center = false) {
    label(text, x + 1, y + 1, size, width, 0xdc000000, center);
    label(text, x, y, size, width, color, center);
}
// Draw script-native text at a fixed design size. Do not send these glyph
// indices through a UTF-8 label or the host's platform text layout.
void glyphQuad(const auto &t, float x, float y, float w, float h, u32 color, bool outline) {
    if (outline) {
        u32 shade = (color & 0xff000000u);
        for (int dx : {-1, 1})
            for (int dy : {-1, 1})
                stage.drawQuad(t.id, x + dx, y + dy, w, h, shade, false);
    }
    stage.drawQuad(t.id, x, y, w, h, color, false);
}
float pcText(const string &run, float x, float y, float size, float w, u32 color = white,
             bool center = false, bool outline = true, float h = 1080) {
    if (!stage.ready || run.empty() || w <= 0 || h <= 0)
        return 0;
    auto t = stage.texture(arc, "text/" + run);
    if (!t.id || !t.w || !t.h)
        return 0;
    float scale = min({size / 48, w / t.w, h / t.h});
    if (center)
        x += (w - t.w * scale) * .5f;
    glyphQuad(t, layout::px(x), layout::px(y), layout::px(t.w * scale),
              layout::px(t.h * scale), color, outline);
    return t.w * scale;
}
void messageWindow(initializer_list<int> texts, u32 color = white) {
    float w = 549;
    vector<string> lines;
    for (int id : texts) {
        const auto &line = arc.words.get(id, true);
        lines.push_back(line);
        if (stage.ready) {
            auto t = stage.texture(arc, "text/" + line);
            w = max(w, min(1494.f, float(t.w) + 93));
        }
    }
    float left = 957 - w / 2;
    chip("data01", 0, 1270, 795, 259, layout::px(left), 228, layout::px(w), 174, color);
    float y = 354;
    for (const auto &line : lines) {
        pcText(line, left + 56, y, 48, w - 93, color);
        y += 51;
    }
}
void startupScreen() {
    stage.drawColorRect(0, 0, 1280, 720, 0xff000000);
    if (!stage.ready)
        return;
    if (pc.intro == Pc::Creating)
        messageWindow({90, 91});
    else if (pc.intro == Pc::Writing)
        messageWindow({92, 93});
    else if (pc.intro == Pc::Reading)
        messageWindow({88});
    else if (pc.intro >= Pc::Mages && pc.intro <= Pc::Bink) {
        auto tex = stage.texture(arc, "bg/" + to_string(Pc::logos[pc.intro - Pc::Mages]));
        float opacity = clamp(min(pc.introTick, 152 - pc.introTick) / 16.f, 0.f, 1.f);
        if (tex.id)
            stage.drawQuad(tex.id, 0, 0, 1280, 720, (u32(255 * opacity) << 24) | 0xffffff, false);
    }
}
void drawDialogue() {
    if (!stage.ready || hidden || player.text.empty())
        return;
    stage.picture(arc, "dialogue", 0, 500, 1280, 220);
    if (!pc.speaker.empty()) {
        float width = pcText(pc.speaker, 480, 983, 42, 960, white, true);
        float margin = (1920 - width) / 2 - 23;
        for (float left : {margin - 139, 1920 - margin})
            stage.drawColorRect(layout::px(left), layout::px(1006), layout::px(139), 1, 0xffc4b185);
    }
    if (pc.body.empty())
        return;
    auto tex = stage.texture(arc, "line/" + pc.body);
    if (!tex.id)
        return;
    constexpr float x = layout::px(192), y = layout::px(765);
    float scale = min({layout::px(1), layout::px(1536) / tex.w, layout::px(209) / tex.h});
    auto paint = [&] {
        glyphQuad(tex, x, y, tex.w * scale, tex.h * scale, white, true);
    };
    if (!isTyping() || pc.edges.empty()) {
        paint();
        return;
    }
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
    // Clip the laid-out glyphs. The speaker, wrapping and ruby positions
    // are stable throughout the reveal.
    auto edge = pc.edges[min(size_t(pc.letterTime), pc.edges.size() - 1)];
    auto part = [&](float top, float bottom, float right) {
        if (bottom <= top)
            return;
        float sx = stage.surfaceW / 1280.f, sy = stage.surfaceH / 720.f;
        int low = int(roundf((720 - y - bottom * scale) * sy)),
            high = int(roundf((720 - y - top * scale) * sy));
        glScissor(int(x * sx) - 2, low, int(ceilf(right * scale * sx)) + 4, high - low);
        paint();
    };
    glEnable(GL_SCISSOR_TEST);
    part(0, edge.top, float(tex.w));
    part(edge.top, edge.bottom, edge.x);
    glDisable(GL_SCISSOR_TEST);
#else
    paint();
#endif
}
bool desktopScreen() {
    captureSlot();
    if (tab == Tips) {
        tipsScreen();
        return true;
    }
    if (tab == Records && !pc.achievements) {
        clearList();
        return true;
    }
    if (pc.intro != Pc::Ready) {
        startupScreen();
        return true;
    }
    if (pc.phone != Pc::Off) {
        tell(OCHA_NOTICE_MODAL, "1");
        if (stage.ready)
            stage.scene(arc, player, previous, fade, u64(elapsed), u64(previousTime));
        stage.drawColorRect(0, 0, 1280, 720, 0x66000000);
        float y = phoneOffset();
        chip("phone", 0, 0, 555, 960, 706, y, 436, 754);
        if (stage.ready && pc.phone == Pc::Home)
            stage.picture(arc, "wall/" + to_string(collection.wallpaper), 766, 165 + y, 325, 378);
        else
            chip("phone", 2656, 288, 410, 464, 766, 165 + y, 325, 378);
        chip("phone", 2656, 0, 414, 48, 766, 131 + y, 325, 37);
        ink(Pc::calendar(player.date), 800, 134 + y, 22, 248, white, true);
        if (pc.phone == Pc::Home) {
            stage.drawColorRect(766, 409 + y, 325, 134, 0xaa000000);
            const char *options[] = {"邮件", "通讯录", "@channel", "手机设置"};
            label(options[clamp(focus, 0, 3)], 766, 413 + y, 22, 325, white, true);
        } else if (pc.phone == Pc::Contacts) {
            ink("通讯录", 785, 188 + y, 29, 290, white, true);
            if (size_t(pc.address) < arc.contacts.size()) {
                auto &[name, number] = arc.contacts[pc.address];
                run(name, 794, 267 + y, 275, 45, 30);
                run(number, 794, 327 + y, 275, 34, 24);
                label(to_string(pc.address + 1) + " / " + to_string(arc.contacts.size()), 789,
                      387 + y, 20, 277, cyan, true);
            }
        } else
            ink("手机设置", 780, 207 + y, 29, 294, white, true);
        return true;
    }
    if (pc.help >= 0) {
        tell(OCHA_NOTICE_MODAL, "1");
        stage.drawColorRect(0, 0, 1280, 720, 0xff081322);
        string name = "manual/" + to_string(pc.help);
        if (arc.find(name)) {
            if (stage.ready)
                stage.picture(arc, name);
        } else {
            label(pc.help ? "手柄操作" : "键盘与鼠标", 144, 80, 38, 932, cyan);
            const char *keyboard[] = {
                "回车 / 空格    确认          退格 / Esc    返回          1    系统菜单",
                "F1    帮助          F2    回看          F3    自动          F4    TIPS",
                "F5    读取          F6    保存          F7    快速读取          F8    快速保存",
                "F9    设置          F10    返回标题          Shift    隐藏文字",
                "Z / C    手机          E    快进          按住 Ctrl    强制快进"};
            const char *pad[] = {"方向键    选择          A    确认          B    返回",
                                 "X    自动          右肩键    快进",
                                 "Start    系统菜单          Select    TIPS",
                                 "左扳机 / 右扳机    手机", "右摇杆按下    快速保存"};
            for (int i = 0; i < 5; ++i)
                label(pc.help ? pad[i] : keyboard[i], 146, 185 + 74.f * i, 26, 1030);
        }
        return true;
    }
    if (panel == Panel::Load || panel == Panel::Save) {
        slotScreen();
        return true;
    }
    if (panel == Panel::Settings) {
        backdrop("config");
        chip("config", pc.config * 956, 1136, 940, 892, 54, 60, 627, 595, 0xffffffff);
        if (!pc.config) {
            label("由宿主管理", 414, 281, 22, 193, 0xff4f4a44, true);
            stage.drawColorRect(349, 321, 277, 38, 0xffd8d6cb);
            label("跟随设备", 403, 321, 22, 200, 0xff4f4a44, true);
        }
        ink(to_string(pc.config + 1) + " / 3", 702, 664, 24, 150);
        return true;
    }
    if (pc.system) {
        tell(OCHA_NOTICE_MODAL, "1");
        if (stage.ready) {
            stage.scene(arc, player, previous, fade, u64(elapsed), u64(previousTime));
            drawDialogue();
        }
        prompt(Prompt::Select);
        return true;
    }
    return false;
}
void drawSetting(const Button &b, bool selected) {
    const auto &s = pc.settings;
    int id = b.command;
    if (selected)
        stage.drawColorRect(b.x, b.y, b.w, b.h, 0x50e78a28);
    float y = b.y + b.h * .5f;
    if (id >= Pc::VoiceToggle && id < Pc::VoiceToggle + 12) {
        if (!s.voice[id - Pc::VoiceToggle])
            stage.drawColorRect(b.x, b.y, b.w, b.h, 0xb7333333);
        return;
    }
    int value = -1, maxValue = 5;
    float left = 358, right = 603;
    if (id >= Volume && id < Volume + 3)
        value = saves.volume[id - Volume];
    if (id == Pc::MovieVolume)
        value = s.movie;
    if (id == Pc::Rate || id == Speed) {
        left = 338;
        right = 592;
        maxValue = 4;
        value = id == Speed ? saves.speed : s.textSpeed;
    }
    if (id >= Pc::VoiceCell && id < Pc::VoiceCell + 12) {
        value = s.voice[id - Pc::VoiceCell];
        left = 367;
        right = 608;
    }
    if (value >= 0) {
        float x = left + (right - left) * value / maxValue;
        stage.drawColorRect(left, y - 2, right - left, 4, 0xff847f77);
        stage.drawColorRect(left, y - 2, x - left, 4, 0xff8a3817);
        stage.drawColorRect(x - 6, y - 11, 12, 22, 0xff54291b);
        stage.drawColorRect(x - 4, y - 9, 8, 18, 0xffc36b3d);
        return;
    }
    string status;
    if (id == SkipRead)
        status = progress.skipAll ? "全部" : "仅已读";
    else if (id == Pc::ToggleAutoSave)
        status = s.autoSave == 0 ? "OFF" : s.autoSave == 1 ? "剧本切换" : "切换及选择";
    else {
        bool on = id == Pc::ToggleSync    ? s.sync
                  : id == Pc::ToggleVoice ? s.skipVoice
                  : id == Pc::TogglePhone ? s.phoneStop
                                          : s.tips;
        status = on ? "ON" : "OFF";
    }
    label(status, 430, y - 14, 23, 192, 0xff6a3220, true);
}
bool desktopButton(const Button &b, bool selected) {
    if (pc.intro != Pc::Ready || hasPrompt() || tab == Tips || (tab == Records && !pc.achievements))
        return true;
    if (pc.help >= 0)
        return false;
    int id = b.command;
    if (pc.phone != Pc::Off) {
        if (id == Pc::PhoneReturn) {
            ink("返回", b.x, b.y + 16 + phoneOffset(), 22, b.w, white, true);
            return true;
        }
        if (pc.phone == Pc::Home) {
            int index = clamp(int((b.x - 770) / 82), 0, 3);
            chip("phone", 2675 + index * 102, index == focus ? 1428 : 1320, 88, 92, b.x + 7,
                 b.y + 9 + phoneOffset(), 66, 67);
            return true;
        }
        selected |= (focus == 0 && id == Tabs + int(Wallpaper)) ||
                    (focus == 1 && id == Tabs + int(Ringtone));
        stage.drawColorRect(b.x, b.y + phoneOffset(), b.w, b.h, selected ? 0xe5497ca1 : 0xb0101d3a);
        ink(b.label, b.x, b.y + 17 + phoneOffset(), 23, b.w, white, true);
        return true;
    }
    if (panel == Panel::Settings && id != Pc::PrevSetting && id != Pc::NextSetting &&
        id != Pc::ResetPage && id != Close) {
        drawSetting(b, selected);
        return true;
    }
    if (panel == Panel::Load || panel == Panel::Save)
        return true;
    if (tab != Closed || panel != Panel::None || hidden || fileIndex >= 0)
        return false;
    if (atTitle) {
        if (pc.splash || pc.sub == Pc::Main)
            return true;
        int row = id == Pc::QuickList         ? 0
                  : id == OCHA_ACT_LOAD       ? 1
                  : id == Tabs + int(Records) ? 2
                  : id == Tabs + int(Album)   ? 3
                  : id == Tabs + int(Music)   ? 4
                  : id == Tabs + int(Movies)  ? 5
                  : id == Tabs + int(Tips)    ? 6
                                              : -1;
        if (row < 0)
            return true;
        int target = row < 2 ? 5 + row : fullExtra() ? 7 + row : row == 2 ? 7 : 8;
        auto r = layout::title[target];
        int v = 200 + row * 39;
        if (selected)
            pcChip("title_chip", 1922, v, 33, 37, r.x + 2, r.y);
        pcChip("title_chip", selected ? 1958 : 2246, v, 247, 37, r.x + 36, r.y);
        return true;
    }
    if (pc.system) {
        int i = clamp(int(roundf((b.y * 1.5f - 177) / 57)), 0, 11);
        auto r = layout::system[i];
        selected = pressed ? pressed == b.command : focus == i;
        // These three strips contain the icon silhouette, normal and lit states.
        int v = i * 65;
        pcChip("data01", 759, v, 63, 65, r.x - 1, r.y - 2);
        pcChip("data01", selected ? 918 : 839, v, 63, 65, r.x, r.y - 4);
        if (selected)
            pcChip("data01", 995, v, 243, 65, r.x + 64, r.y - 4);
        return true;
    }
    if (!player.choices.empty())
        return false;
    if (id == OCHA_ACT_AUTO || id == OCHA_ACT_SKIP) {
        auto r = layout::dialogue[id == OCHA_ACT_AUTO ? 1 : 2];
        pcChip("data01", id == OCHA_ACT_AUTO ? 0 : 110, selected ? 764 : 720, 110, 44, r.x, r.y);
        return true;
    }
    if (id == Pc::System || id == Replay || id == Pc::Handset)
        return true;
    if (id == LatestTip) {
        chip("data01", 1443, 0, 762, 100, b.x, b.y, b.w, b.h);
        if (player.latestTip < arc.tips.size())
            run(arc.tips[player.latestTip].title, b.x + 251, b.y + 12, 219, 28);
        return true;
    }
    return false;
}

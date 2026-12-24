// The quick-load list is newest first. A lock belongs to the physical slot,
// never the current row (the order changes after every quick save).
int slotIndex(int n) const {
    return pc.quick ? ExtraSlots::total + quickIndex(n) : n;
}
void ask(int kind) {
    pc.question = kind;
    pc.returnFocus = focus;
    focus = 0;
    automatic = 0;
}
void requestLoad(int n) {
    if (n < 0 || n >= ExtraSlots::total || !markAt(n).page)
        return;
    pc.pendingLoad = slotIndex(n);
    ask(atTitle ? 56 : 63);
}
void lockSlot(int n) {
    if (n < 0 || n >= ExtraSlots::total)
        return;
    int index = slotIndex(n);
    auto &mark = physicalMark(index);
    if (!mark.page)
        return;
    auto &stamp = pc.history.cells[index];
    if (stamp.signature != signature(mark)) {
        stamp = {};
        stamp.signature = signature(mark);
    }
    stamp.locked = !locked(index);
    storeHistory();
}
void returnTitle() {
    saveProgress();
    storeHistory();
    if (host)
        persist();
    stopRingtone();
    list(Closed);
    pc.reset();
    pc.splash = true;
    pc.slide = 0;
    running = {};
    titleScreen();
}
bool hasPrompt() const { return pc.question >= 0; }
bool information() const { return pc.question == 78 || pc.question == 67 || pc.question == 55; }
int positive() const {
    switch (pc.question) {
    case 52: return 53;
    case 56: return 57;
    case 63: return 65;
    case 73: return 76;
    default: return pc.question + 2;
    }
}
int questionLines() const {
    int first = pc.question;
    return first == 73 ? 3 : first == 52 || first == 55 || first == 56 ? 1 : 2;
}
int questionWidth() const {
    int w = 546;
    for (int i = 0; i < questionLines(); ++i)
        w = max(w, min(1620, 72 + int(arc.words.get(pc.question + i, true).size()) * 24));
    return w;
}
int answerRight() const {
    return 957 + questionWidth() / 2 - 42;
}
int answerWidth(int choice) const {
    return max(96, int(arc.words.get(positive() + 1 - choice, true).size()) * 24);
}
int answerX(int choice) const {
    return answerRight() - answerWidth(0) - (choice ? 60 + answerWidth(1) : 0);
}
void promptButtons(vector<Button> &b) const {
    b.clear();
    if (information()) {
        b.push_back({Pc::ConfirmNo, "确认", 0, 0, 1280, 720});
        return;
    }
    for (int choice = 0; choice < 2; ++choice)
        b.push_back(Pc::region(choice ? Pc::ConfirmYes : Pc::ConfirmNo, choice ? "确认" : "取消",
                               {answerX(choice) - 24, 518, answerWidth(choice) + 48, 90}));
}
bool questionInput(int cmd) {
    if (cmd >= OCHA_ACT_UP && cmd <= OCHA_ACT_RIGHT && !information()) {
        focus ^= 1;
        return true;
    }
    if (cmd == OCHA_ACT_CONFIRM)
        cmd = focus ? Pc::ConfirmYes : Pc::ConfirmNo;
    bool yes = cmd == Pc::ConfirmYes || cmd == Pc::SaveConfirm;
    if (!yes && cmd != Pc::ConfirmNo && cmd != Pc::SaveCancel && cmd != OCHA_ACT_BACK &&
        cmd != Close)
        return true;
    int kind = exchange(pc.question, -1);
    int loading = exchange(pc.pendingLoad, -1);
    int saving = exchange(pc.overwrite, -1);
    focus = pc.returnFocus;
    if (!yes)
        return true;
    switch (kind) {
    case 0:
        // Older ABI 8 hosts ignore the optional request and stay at title.
        returnTitle();
        tell(OCHA_NOTICE_CLOSE_GAME, "1");
        break;
    case 38:
        returnTitle();
        break;
    case 52:
        configChange(Pc::ResetPage);
        ask(55);
        break;
    case 56:
    case 63:
        if (loading >= 0 && loading < ExtraSlots::total * 2)
            open(physicalMark(loading));
        else if (loading == -2)
            open(saves.latest);
        break;
    case 73:
        saveManual(saving);
        break;
    }
    return true;
}
void drawQuestion() {
    tell(OCHA_NOTICE_MODAL, "1");
    int count = questionLines();
    float w = float(questionWidth());
    float left = 957 - w / 2;
    // The pane has transparent borders outside the logical text area.
    chip("data01", 0, 1270, 795, 259, layout::px(left - 8), 228, layout::px(w + 16), 174);
    for (int i = 0; i < count; ++i)
        pcText(arc.words.get(pc.question + i, true), left + 48, 354 + 51 * i, 48, w - 64);
    if (information())
        return;
    for (int choice = 0; choice < 2; ++choice) {
        int x = answerX(choice);
        bool active = pressed ? pressed == (choice ? Pc::ConfirmYes : Pc::ConfirmNo) : focus == choice;
        if (active)
            highlight(float(x), 561, float(answerWidth(choice)));
        pcText(arc.words.get(positive() + 1 - choice, true), float(x), 547.5f, 48, float(answerWidth(choice)));
    }
}
bool slotInput(int cmd) {
    int totalPages = pc.pages(pc.quick);
    if (cmd == Pc::LockCell) {
        if (focus >= 0 && focus < ExtraSlots::perPage)
            lockSlot(slotPage * ExtraSlots::perPage + focus);
        return true;
    }
    if (cmd >= Pc::SaveLock && cmd < Pc::SaveLock + ExtraSlots::perPage) {
        focus = cmd - Pc::SaveLock;
        lockSlot(slotPage * ExtraSlots::perPage + focus);
        return true;
    }
    if (cmd >= Pc::SavePage && cmd < Pc::SavePage + totalPages) {
        slotPage = cmd - Pc::SavePage;
        focus = 0;
        return true;
    }
    if (cmd == PrevSlots || cmd == NextSlots || cmd == Pc::PageEarlier || cmd == Pc::PageLater) {
        int delta = cmd == PrevSlots || cmd == Pc::PageEarlier ? -1 : 1;
        slotPage = clamp(slotPage + delta, 0, totalPages - 1);
        focus = 0;
        return true;
    }
    if (cmd >= OCHA_ACT_UP && cmd <= OCHA_ACT_RIGHT) {
        if (cmd == OCHA_ACT_LEFT || cmd == OCHA_ACT_RIGHT) {
            int pos = slotPage * 2 + (focus / 4) + (cmd == OCHA_ACT_LEFT ? -1 : 1);
            pos = (pos + totalPages * 2) % (totalPages * 2);
            slotPage = pos / 2;
            focus = (pos % 2) * 4 + focus % 4;
        } else
            focus = focus / 4 * 4 + (focus + (cmd == OCHA_ACT_UP ? 3 : 1)) % 4;
        return true;
    }
    if (cmd == OCHA_ACT_CONFIRM)
        cmd = Pc::SaveCell + focus;
    if (cmd >= Pc::SaveCell && cmd < Pc::SaveCell + ExtraSlots::perPage) {
        focus = cmd - Pc::SaveCell;
        int n = slotPage * ExtraSlots::perPage + focus;
        if (panel == Panel::Save && !atTitle) {
            if (locked(n))
                ask(78);
            else if (markAt(n).page) {
                pc.overwrite = n;
                ask(73);
            } else
                saveManual(n);
        } else
            requestLoad(n);
        return true;
    }
    if (cmd == Close || cmd == OCHA_ACT_BACK) {
        bool quick = pc.quick;
        pc.quick = false;
        pc.sub = atTitle ? Pc::Load : Pc::Main;
        leaveDesktop();
        if (atTitle)
            focus = quick ? 0 : 1;
        return true;
    }
    if (cmd == Pc::QuickResume && saves.latest.page) {
        pc.pendingLoad = -2;
        ask(atTitle ? 56 : 63);
    } else if (cmd == Pc::QuickList || cmd == OCHA_ACT_LOAD) {
        pc.quick = cmd == Pc::QuickList;
        slotPage = 0;
        show(Panel::Load);
    }
    return true;
}
void slotButtons(vector<Button> &b) const {
    b.clear();
    for (int i = 0; i < ExtraSlots::perPage; ++i) {
        int n = slotPage * ExtraSlots::perPage + i;
        const auto &m = markAt(n);
        string name = string(pc.quick ? "快速存档 " : "存档 ") + to_string(n + 1) +
                      (m.page ? "    第 " + to_string(m.page) + " 页" : "    空");
        b.push_back(Pc::region(Pc::SaveCell + i, name, layout::save[i]));
    }
    for (int i = 0; i < ExtraSlots::perPage; ++i) {
        int n = slotPage * ExtraSlots::perPage + i;
        if (markAt(n).page)
            b.push_back(Pc::region(Pc::SaveLock + i, locked(slotIndex(n)) ? "解锁" : "锁定",
                                   layout::save[8 + i]));
    }
    for (int i = 0; i < pc.pages(pc.quick); ++i) {
        auto area = layout::save[16 + i % 6];
        area.y -= 19 + i / 6 * 51;
        area.h += 38;
        b.push_back(Pc::region(Pc::SavePage + i, to_string(i + 1), area));
    }
    b.push_back({PrevSlots, "上一页", 21, 657, 123, 52});
    b.push_back({NextSlots, "下一页", 157, 657, 112, 52});
    b.push_back({Close, "返回", 369, 657, 122, 52});
}
static string two(unsigned n) {
    return to_string(100 + n % 100).substr(1);
}
int chapterCaption(const StoryMark &m) const {
    auto it = arc.scripts.find(m.chapterId);
    unsigned chapter = 0;
    if (it==arc.scripts.end() || sscanf(it->second.c_str(),"sg%2u",&chapter)!=1 || chapter>11)
        return -1;
    if (!chapter) return 108;
    if (chapter==11 || (chapter==10 && (m.chapterId>176 || (m.line&StoryMark::alternateTitle))))
        ++chapter;
    return 108+2*int(chapter);
}
string chapterName(const StoryMark &m) const {
    int index=chapterCaption(m);
    if (index<0) return {};
    if (index==108) return arc.words.get(index);
    return arc.words.get(index-1) + PcText::latin(" ") + arc.words.get(index);
}
void slotPreview(int n, float x, float y) {
    int index = slotIndex(n);
    auto &m = physicalMark(index);
    auto &stamp = pc.history.cells[index];
    const auto &info = pc.quick ? pc.book->recent[quickIndex(n)] : pc.book->manual[n];
    bool actual = m.page && stamp.signature == signature(m);
    if (stage.ready && m.page) {
        string key;
        if (actual && stamp.revision)
            key = "snap/" + to_string(index) + "/" + to_string(stamp.signature) + "/" + to_string(stamp.revision);
        auto tex = stage.texture(arc, key);
        if (!tex.id && info.bg < 512)
            tex = stage.texture(arc, "bg/" + to_string(info.bg));
        if (tex.id) {
            stage.drawQuad(tex.id, layout::px(x) + 1, layout::px(y) + 1, 160, 90, white, false);
            return;
        }
        stage.drawColorRect(layout::px(x), layout::px(y), 160, 90, 0xff000000);
        return;
    }
    pcChip("savemenu", 2713, 0, 241, 137, x, y);
}
void slotScreen() {
    const char *atlas = panel == Panel::Save ? "savemenu" : pc.quick ? "qloadmenu" : "loadmenu";
    backdrop(atlas);
    for (int i = 0; i < 8; ++i) {
        int n = slotPage * ExtraSlots::perPage + i;
        int logical = slotIndex(n);
        auto &mark = physicalMark(logical);
        auto &stamp = pc.history.cells[logical];
        auto r = layout::save[i];
        bool active = pressed ? pressed == Pc::SaveCell + i || pressed == Pc::SaveLock + i :
                                (hasPrompt() ? pc.returnFocus : focus) == i;
        if (active)
            pcChip(atlas, 1920, 0, 791, 168, r.x, r.y);
        // A new thumbnail is published after the save message disappears.
        bool writingNew = panel == Panel::Save && pc.saveTick > 0 && pc.writingSlot == n &&
                          pc.wasEmpty;
        if (writingNew)
            pcChip("savemenu", 2713, 0, 241, 137, r.x + 15.5f, r.y + 15);
        else
            slotPreview(n, r.x + 15.5f, r.y + 15);
        auto lock = layout::save[8 + i];
        pcChip("savemenu", locked(logical) ? 1926 : 1976, 277, 42, 42, lock.x - 2.5f, lock.y + 6.5f);
        auto field = [&](const string &s, float x, float y, float size, float w, u32 color = white) {
            pcText(s, r.x + x, r.y + y, size, w, color);
        };
        field(arc.words.get(11), 270.5f, 22.5f, 27, 72);
        field(PcText::latin(two(n + 1),true), 330.5f, 22.5f, 27, 72);
        if (!mark.page || writingNew) {
            field(arc.words.get(6), 270.5f, 63, 36, 320);
            continue;
        }
        int caption=chapterCaption(mark);
        if (caption>108) field(arc.words.get(caption-1),625.5f,22.5f,27,157);
        if (caption>=0) field(arc.words.get(caption),270.5f,63,36,496);
        if (stamp.signature == signature(mark) && stamp.date) {
            auto clock = [](unsigned seconds) {
                return to_string(seconds/3600) + ":" + two(seconds/60%60) + ":" + two(seconds%60);
            };
            string date = two(stamp.date/100) + "/" + two(stamp.date) + "/" +
                          to_string(stamp.date/10000) + " " + two(stamp.minutes()/60) + ":" +
                          two(stamp.minutes()%60) + ":" + two(stamp.seconds());
            constexpr u32 cyanText = 0xff64f4ff;
            field(arc.words.get(7), 387, 111, 24, 148, cyanText);
            field(arc.words.get(8), 387, 138, 24, 148, cyanText);
            auto number = [&](const string &label, int y) {
                float x = 766.f - label.size()*12.f;
                for (char c : label) {
                    field(PcText::latin(string(1,c)), x, float(y), 23, 12, cyanText);
                    x += 12;
                }
            };
            number(clock(stamp.elapsed),111);
            number(date,138);
        } else {
            auto &info = pc.quick ? pc.book->recent[quickIndex(n)] : pc.book->manual[n];
            field(PcText::latin(Pc::calendar(info.date)), 357, 103, 24, 422);
            auto line = arc.story.find(mark.chapterId);
            u32 row = (mark.line & StoryMark::lineMask) - 1;
            if (line != arc.story.end() && row < line->second.lines.size())
                field(PcText::split(line->second.lines[row]).second, 357, 134, 24, 423);
        }
    }
    int count = pc.pages(pc.quick);
    for (int i = 0; i < count; ++i) {
        auto area = layout::save[16 + i % 6];
        int id = pressed == Pc::SavePage + i ? 2 : slotPage == i ? 0 : 1;
        pcChip(atlas, 1920 + 87 * id, 228, 84, 40, area.x - 16.5f, area.y - 10.5f - i / 6 * 51);
    }
    if (count == 6) {
        pcChip(atlas, 1920 + 48 * (slotPage + 1), 171, 48, 60, 1689, 868.5f);
        pcChip(atlas, 2403, 171, 56, 60, 1734, 868.5f);
    } else
        pcText(PcText::latin(to_string(slotPage + 1) + "/10"), 1293, 909, 48, 141);
    prompt(Prompt::Save);
    if (pc.saveTick > 0 && panel == Panel::Save && !hasPrompt())
        messageWindow({85});
}
// F12 reads this EGL target during presentation, before the buffer swap.
// It never reads the Android display or other applications.
bool writeScreenshot(const string &directory, string &name) {
#if defined(__ANDROID__) || defined(OCHA_TEST_PBUFFER)
    u32 w = stage.surfaceW, h = stage.surfaceH;
    if (!stage.ready || !w || !h || directory.empty() || u64(w) * h > (9u << 20))
        return false;
    vector<u32> pixels(size_t(w) * h);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    if (glGetError() != GL_NO_ERROR)
        return false;
    // Both GL readbacks and positive-height BMPs are bottom up.
    for (auto &v : pixels)
        v = 0xff000000u | (v & 0x0000ff00) | ((v & 255) << 16) | ((v >> 16) & 255);
    u32 bytes = w * h * 4;
    u32 header[]{54 + bytes, 0, 54, 40, w, h, 0x00200001, 0, bytes, 0, 0, 0, 0};
    auto now = PcHistory::now(0, 0);
    string prefix = "STEINS-GATE-" + to_string(now.date) + "-" + two(now.minutes() / 60) +
                    two(now.minutes() % 60) + two(now.seconds());
    for (int i = 0; i < 100; ++i) {
        name = prefix + (i ? "-" + two(i) : "") + ".bmp";
        string path = directory + "/" + name;
        auto out = runtime::openBinary(path.c_str(), "wbx");
        if (!out)
            continue;
        bool ok = fwrite("BM", 1, 2, out) == 2 &&
                  fwrite(header, 1, sizeof header, out) == sizeof header &&
                  fwrite(pixels.data(), 1, bytes, out) == bytes;
        return fclose(out) == 0 && ok;
    }
#else
    (void)directory;
    (void)name;
#endif
    return false;
}
void beforeSwap() {
    if (!exchange(pc.screenshot, false))
        return;
    string name;
    if (writeScreenshot(arc.previewDir, name))
        message(("已保存到存档目录 " + name).c_str());
    else
        message("截图保存失败");
}

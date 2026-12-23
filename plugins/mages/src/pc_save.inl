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
void promptButtons(vector<Button> &b) const {
    b.clear();
    if (information()) {
        b.push_back({Pc::ConfirmNo, "确认", 0, 0, 1280, 720});
        return;
    }
    b.push_back(Pc::region(Pc::ConfirmNo, "取消", {971, 546, 341, 62}));
    b.push_back(Pc::region(Pc::ConfirmYes, "确认", {609, 546, 341, 62}));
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
    stage.drawColorRect(0, 0, 1280, 720, 0x74000000);
    int first = pc.question;
    int count = first == 73 ? 3 : first == 52 || first == 55 || first == 56 ? 1 : 2;
    float w = 818;
    for (int i = 0; i < count && stage.ready; ++i) {
        auto text = stage.texture(arc, "text/" + arc.words.get(first + i, true));
        w = max(w, min(1620.f, text.w + 105.f));
    }
    float left = 957 - w / 2;
    float y = 342 - (count - 2) * 53.f;
    chip("data01", 0, 1270, 795, 259, layout::px(left), layout::px(y), layout::px(w),
         layout::px(300 + (count - 2) * 53.f));
    for (int i = 0; i < count; ++i)
        pcText(arc.words.get(first + i, true), left + 56, y + 12 + 53 * i, 48, w - 93);
    if (information())
        return;
    for (int choice = 0; choice < 2; ++choice) {
        float x = choice ? 609 : 971;
        bool active = pressed ? pressed == (choice ? Pc::ConfirmYes : Pc::ConfirmNo) : focus == choice;
        if (active)
            stage.drawColorRect(layout::px(x), 365, layout::px(341), 39, 0x8da6bce0);
        pcText(arc.words.get(positive() + 1 - choice, true), x, 548, 45, 341,
               active ? white : 0xffaaaaaa, true);
    }
    prompt(Prompt::Choose);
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
        show(Panel::None);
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
string chapterName(const StoryMark &m) const {
    auto it = arc.scripts.find(m.chapterId);
    if (it == arc.scripts.end())
        return {};
    unsigned chapter = 0;
    if (sscanf(it->second.c_str(), "sg%2u", &chapter) != 1 || chapter > 11)
        return {};
    if (!chapter)
        return arc.words.get(108);
    int index = 107 + 2 * chapter;
    if (chapter == 11 || (chapter == 10 && m.chapterId > 176))
        index += 2;
    return arc.words.get(index) + PcText::latin(" ") + arc.words.get(index + 1);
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
            stage.drawQuad(tex.id, layout::px(x), layout::px(y), 160, 90, white, false);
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
        slotPreview(n, r.x + 15.5f, r.y + 15);
        auto lock = layout::save[8 + i];
        pcChip("savemenu", locked(logical) ? 1926 : 1976, 277, 42, 42, lock.x - 2.5f, lock.y + 6.5f);
        auto field = [&](const string &s, float x, float y, float size, float w, u32 color = white) {
            pcText(s, r.x + x, r.y + y, size, w, color);
        };
        field(arc.words.get(11) + PcText::latin(two(n + 1)), 268.5f, 20.5f, 30, 174);
        if (!mark.page) {
            field(arc.words.get(6), 268.5f, 62, 37, 320);
            continue;
        }
        field(chapterName(mark), 449, 17, 28, 322);
        if (stamp.signature == signature(mark) && stamp.date) {
            string date = to_string(stamp.date / 10000) + "/" + two(stamp.date / 100) + "/" +
                          two(stamp.date) + " " + two(stamp.minute / 60) + ":" + two(stamp.minute % 60);
            field(arc.words.get(7) + PcText::latin("  ") + timeLabel(stamp.elapsed), 279, 63, 30, 487);
            field(arc.words.get(8) + PcText::latin("  " + date), 357, 114, 28, 421);
        } else {
            auto &info = pc.quick ? pc.book->recent[quickIndex(n)] : pc.book->manual[n];
            field(PcText::latin(Pc::calendar(info.date)), 279, 62, 30, 489);
            auto line = arc.story.find(mark.chapterId);
            u32 row = (mark.line & ~StoryMark::currentMail) - 1;
            if (line != arc.story.end() && row < line->second.lines.size())
                field(PcText::split(line->second.lines[row]).second, 357, 114, 26, 423);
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
    if (!hasPrompt())
        prompt(Prompt::Save);
}

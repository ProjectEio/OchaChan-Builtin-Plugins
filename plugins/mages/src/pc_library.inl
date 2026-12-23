// PC first-level lists. Scene and phone data remain owned by the player.
string timeLabel(u32 seconds) const {
    string out;
    auto unit = [&](unsigned n, int suffix) {
        out += PcText::latin(to_string(n)) + arc.words.get(suffix);
    };
    if (seconds >= 3600)
        unit(seconds / 3600, 15);
    if (seconds >= 60)
        unit(seconds / 60 % 60, 13);
    unit(seconds % 60, 14);
    return out;
}
void clearList() {
    backdrop("clearlist");
    int count = 0;
    // Order in the PC atlas: true, Kurisu, Mayuri, Luka, Faris, Suzuha.
    constexpr int endIds[]{5, 4, 3, 2, 1, 0};
    constexpr int sourceY[]{1, 170, 340, 509, 679, 848};
    for (int i = 0; i < 6; ++i) {
        int e = endIds[i];
        bool complete = (collection.awards >> (48 + e) & 1) || records.got(RecordsData::endings[e]);
        count += complete;
        pcChip("clearlist", 1920, complete ? sourceY[i] : 1017, 791, 168, 153 + (i % 2) * 826.5f,
               318 + (i / 2) * 202.5f);
    }
    auto text = [&](int key, float x, float y) {
        pcText(arc.words.get(key), x, y + 1.5f, 36, 430, white, false, false);
    };
    text(12, 157.5f, 171);
    text(21, 157.5f, 219);
    text(22, 1036.5f, 171);
    text(23, 1036.5f, 219);
    auto right = [&](const string &s, float x, float y) {
        if (!stage.ready || s.empty())
            return;
        auto tex = stage.texture(arc, "text/" + s);
        pcText(s, x - min(440.f, tex.w * .75f), y + 1.5f, 36, 440, white, false, false);
    };
    auto num = [](auto n) { return PcText::latin(to_string(n), true); };
    u32 tips = u32(std::count(collection.tips.begin(), collection.tips.end(), u8(1)));
    right(timeLabel(pc.history.seconds), 891, 171);
    right(num(count) + arc.words.get(18) + PcText::glyph(0x3f) + num(6), 891, 219);
    right(num(tips) + arc.words.get(18) + num(arc.tips.size()), 1764, 171);
    u32 percent = min(10000u, 10000u * records.countCG() / 109);
    auto fraction = to_string(100 + percent % 100).substr(1);
    right(num(percent / 100) + arc.words.get(16) + PcText::latin(fraction, true) +
          arc.words.get(17), 1764, 219);
    prompt(Prompt::Back);
}
static constexpr int tipRows = 28;
vector<int> tipEntries() const {
    vector<int> list;
    for (int i = 0; i < 12; ++i) {
        list.push_back(-1 - i);
        if (pc.tipGroup != i)
            continue;
        for (auto id : rows) {
            if (id >= arc.tips.size() || id >= pc.history.readTips.size())
                continue;
            bool match = i == 11 ? !pc.history.readTips[id] || detail == int(id)
                       : i == 10 ? find(pc.recentTips.begin(), pc.recentTips.end(), id) != pc.recentTips.end()
                                 : arc.tips[id].group == i;
            if (match)
                list.push_back(int(id));
        }
        if (i < 10)
            stable_sort(list.begin() + i + 1, list.end(), [&](int a, int b) {
                return arc.tips[a].sortKey < arc.tips[b].sortKey;
            });
    }
    return list;
}
void focusTip(int which, const vector<int> &entries) {
    which = clamp(which, 0, int(entries.size()) - 1);
    pc.firstTip = clamp(pc.firstTip, max(0, which - tipRows + 1), min(which, max(0, int(entries.size()) - tipRows)));
    focus = which - pc.firstTip;
}
void openTip(u32 id) {
    if (id >= arc.tips.size())
        return;
    select(id);
    if (id < pc.history.readTips.size() && !pc.history.readTips[id]) {
        pc.history.readTips[id] = 1;
        storeHistory();
    }
    auto entries = tipEntries();
    auto at = find(entries.begin(), entries.end(), int(id));
    if (at != entries.end())
        focusTip(int(at - entries.begin()), entries);
}
void tipButtons(vector<Button> &b) const {
    auto entries = tipEntries();
    for (int i = 0; i < tipRows && pc.firstTip + i < int(entries.size()); ++i) {
        auto area = layout::tips[7];
        area.y += 30 * i;
        area.h = 30;
        int entry = entries[pc.firstTip + i];
        b.push_back(Pc::region(Pc::TipRow + i, entry < 0 ? "分类 " + to_string(-entry)
                                                      : "TIPS " + to_string(entry + 1), area));
    }
    b.push_back(Pc::region(Pc::TipScroll, "滚动条", layout::tips[2]));
    if (detail >= 0) {
        if (sheet > 0)
            b.push_back(Pc::region(PrevText, "上一页", {582, 279, 1207, 340}));
        if (sheet + 1 < int(pages.size()))
            b.push_back(Pc::region(MoreText, "下一页", {582, 619, 1207, 340}));
        b.push_back(Pc::region(Pc::TipTextScroll, "滚动正文", layout::tips[5]));
    }
    b.push_back({Leave, "返回", 400, 659, 122, 47});
}
bool tipAction(int cmd) {
    if (cmd == OCHA_ACT_BACK && pc.tipGroup >= 0) {
        focus = pc.tipGroup;
        pc.firstTip = 0;
        pc.tipGroup = detail = -1;
        pages.clear();
        return true;
    }
    auto entries = tipEntries();
    if (cmd == OCHA_ACT_CONFIRM)
        cmd = Pc::TipRow + focus;
    if (cmd == OCHA_ACT_UP || cmd == OCHA_ACT_DOWN || cmd == Pc::PageEarlier ||
        cmd == Pc::PageLater) {
        int delta = cmd == OCHA_ACT_UP ? -1 : cmd == OCHA_ACT_DOWN ? 1 :
                     cmd == Pc::PageEarlier ? -tipRows : tipRows;
        int n = int(entries.size());
        int index = (pc.firstTip + focus + delta + n * 3) % n;
        focusTip(index, entries);
        if (entries[index] >= 0)
            openTip(entries[index]);
        return true;
    }
    if (cmd >= Pc::TipRow && cmd < Pc::TipRow + tipRows) {
        int i = pc.firstTip + cmd - Pc::TipRow;
        if (i >= int(entries.size()))
            return true;
        int id = entries[i];
        if (id < 0) {
            int group = -1 - id;
            pc.tipGroup = pc.tipGroup == group ? -1 : group;
            detail = -1;
            pages.clear();
            auto list = tipEntries();
            bool any = size_t(group + 1) < list.size() && list[group + 1] >= 0;
            focusTip(group + int(any), list);
            if (any)
                openTip(list[group + 1]);
        } else
            openTip(u32(id));
        return true;
    }
    if (cmd == Pc::TipScroll || cmd == Pc::TipTextScroll)
        return true;
    return false;
}
void tipsScreen() {
    backdrop("tipschips");
    auto entries = tipEntries();
    if (entries.empty())
        return;
    auto bar = [&](int id, int count, int at) {
        auto area = layout::tips[id];
        int y = area.y + (area.h - 100) * at / max(1, count - 1);
        stage.drawColorRect(layout::px(area.x + 16), layout::px(area.y), 1, layout::px(area.h),
                            0x99897557);
        pcChip("tipschips", 1923, 30, 20, 106, area.x + 7, float(y));
    };
    bar(2, int(entries.size()), pc.firstTip + focus);
    for (int i = 0; i < tipRows && pc.firstTip + i < int(entries.size()); ++i) {
        int item = entries[pc.firstTip + i];
        float y = 130 + i * 30.f;
        if (i == focus)
            highlight(112, y - 1, 405);
        if (item < 0) {
            int index = -1 - item;
            pcText(arc.tipHeaders[index], 174.75f, y - .3f, 30, 340, index < 10 ? white : 0xff0000ff, false,
                   index < 10);
        } else {
            if (!pc.history.readTips[item])
                pcChip("tipschips", 1942, 63, 83, 29, 95, y + 1);
            pcText(arc.tips[item].title, 185, y, 30, 329, item == detail ? Pc::gold : white);
        }
    }
    if (detail >= 0 && size_t(detail) < arc.tips.size()) {
        auto &tip = arc.tips[detail];
        pcText(arc.words.get(11) + PcText::latin(to_string(detail + 1)), 590, 135, 35, 181);
        pcText(tip.category, 838, 141, 36, 906);
        pcText(tip.title, 612, 200, 54, 1110);
        pcText(tip.reading, 615, 285, 27, 1134);
        if (size_t(sheet) < pages.size())
            pcText(pages[sheet], 614, 347, 35, 1146, white, false, true, 596);
        if (pages.size() > 1)
            bar(5, int(pages.size()), sheet);
    }
    prompt(Prompt::Glossary);
}

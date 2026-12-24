// The live line stays below the history sheet. Only completed spoken
// and narrative entries belong to the list, including entries from before
// a save was loaded.
int logCount() const {
    auto &log = player.backlog;
    return int(log.size()) - int(!log.empty() && !player.text.empty() &&
                                 log.back().page == player.mark.page);
}
struct LogRow {
    int index, top, height;
    bool heading;
    string name, text;
};
vector<LogRow> logRows() const {
    int count = logCount(), cursor = count - historyOffset - 1;
    vector<LogRow> rows;
    if (cursor < 0 || cursor >= count)
        return rows;
    auto &log = player.backlog;
    auto row = [&](int i) {
        auto &entry = log[i];
        auto &text = arc.story.at(entry.script).lines[entry.line];
        auto [name, body] = PcText::split(text);
        bool heading = !i && entry.line == 0;
        if (i && log[i - 1].script != entry.script) {
            StoryMark a = {}, b = {};
            a.chapterId = log[i - 1].script;
            b.chapterId = entry.script;
            heading = chapterName(a) != chapterName(b);
        }
        Image dummy;
        vector<Book::Edge> edges;
        int h = 48;
        if (arc.bitmapText(body, dummy, &edges, 1440, 51) && !edges.empty())
            h = edges.back().bottom;
        return LogRow{i, 0, h + (name.empty() ? 0 : 54) + (heading ? 209 : 0) + 30,
                      heading, std::move(name), std::move(body)};
    };
    // Fit the selected row and as much of its context as possible.
    constexpr int top = 148, bottom = 982;
    int space = bottom - top;
    for (int i = cursor; i >= 0; --i) {
        auto r = row(i);
        if (!rows.empty() && r.height > space)
            break;
        space -= r.height;
        rows.push_back(std::move(r));
    }
    reverse(rows.begin(), rows.end());
    int y = top;
    for (auto &r : rows) {
        r.top = y;
        y += r.height;
    }
    for (int i = cursor + 1; i < count && y < bottom; ++i) {
        auto r = row(i);
        if (y + r.height > bottom)
            break;
        r.top = y;
        y += r.height;
        rows.push_back(std::move(r));
    }
    return rows;
}
bool logAction(int cmd) {
    int count = logCount();
    if (cmd == OCHA_ACT_LOG || cmd == Close || cmd == OCHA_ACT_BACK || cmd == OCHA_ACT_MENU) {
        leaveDesktop();
        applyVoice(player.voice);
        return true;
    }
    if (cmd == OCHA_ACT_UP || cmd == OCHA_ACT_LEFT || cmd == Pc::PageEarlier ||
        cmd == OCHA_ACT_DOWN || cmd == OCHA_ACT_RIGHT || cmd == Pc::PageLater) {
        int step = cmd == OCHA_ACT_UP || cmd == OCHA_ACT_DOWN ? 1 :
                   max(1, int(logRows().size()) - 1);
        bool earlier = cmd == OCHA_ACT_UP || cmd == OCHA_ACT_LEFT || cmd == Pc::PageEarlier;
        historyOffset = clamp(historyOffset + (earlier ? step : -step), 0, max(0, count - 1));
        return true;
    }
    int index = count - historyOffset - 1;
    if (cmd >= Pc::LogRow && cmd < Pc::LogRow + count) {
        index = cmd - Pc::LogRow;
        historyOffset = count - index - 1;
    } else if (cmd != OCHA_ACT_CONFIRM)
        return false;
    if (index >= 0 && index < count) {
        auto voice = player.backlog[index].voice;
        if (voice != Player::empty) {
            applyVoice(voice);
            sound.play(arc, 1, "voice/" + to_string(voice));
        }
    }
    return true;
}
void logButtons(vector<Button> &b) const {
    b.clear();
    for (auto &r : logRows())
        b.push_back(Pc::region(Pc::LogRow + r.index, "重听", {174, r.top, 1524, r.height}));
    b.push_back(Pc::region(Close, "返回", {0, 982, 1920, 98}));
}
void logScreen() {
    if (!stage.ready)
        return;
    sceneWithMovie(false);
    drawDialogue();
    for (int i = 0; i < 2; ++i)
        pcChip("data01", 110 * i, 720, 110, 44, 110 * i, 1036);
    stage.drawColorRect(0, 0, 1280, 720, 0x80000000);
    backdrop("backlog");
    int count = logCount(), position = count - 1 - historyOffset;
    auto shown = logRows();
    float t = !shown.empty() && int(shown.size()) < count ?
                  float(shown.front().index) / (count - shown.size()) : 0;
    pcChip("backlog", 1938, 56, 15, 108, 1798.5f, 61.5f + 837 * t);
    for (auto &row : shown) {
        float y = float(row.top);
        auto &entry = player.backlog[row.index];
        if (row.heading) {
            StoryMark mark = {};
            mark.chapterId = entry.script;
            for (int offset : {0,156})
                stage.drawColorRect(162, layout::px(y + offset + .5f), 928, 2, white);
            auto heading = chapterName(mark);
            if (heading == arc.words.get(108))
                heading = PcText::latin("Prologue");
            pcText(heading, 241.5f, y + 51.5f, 48, 1392);
            y += 209;
        }
        if (entry.voice != Player::empty)
            pcChip("backlog", 1977, 7, 53, 51, 186, y - 3);
        if (!row.name.empty()) {
            pcText(row.name, 241.5f, y, 48, 1392, 0xffa3bfcb);
            y += 54;
        }
        if (row.index == position)
            highlight(155, row.top + row.height - 53, 1534);
        int surface = clamp(int(stage.surfaceW), 640, 1920);
        auto t = stage.texture(arc, "log/" + to_string(surface) + "/" + row.text);
        if (t.id) {
            float scale = 1280.f / surface;
            glyphQuad(t, 161, layout::px(y - 1.5f), scale*t.w, scale*t.h, white, true);
        }
    }
    prompt(Prompt::History);
}

// Library rows have stable identity even before their tracks are unlocked.
// Match the in-story loop to the non-looping OGG used for audition.
bool musicKnown(u32 id) const {
    if (id >= collection.music.size() || !arc.music.contains(id))
        return false;
    if (id == 0 || collection.music[id] || records.got(12))
        return true;
    auto name = arc.music.at(id);
    if (name.ends_with("nl"))
        name.resize(name.size() - 2);
    else if (name.ends_with("st"))
        name.resize(name.size() - 2);
    for (auto &[k, file] : arc.music)
        if (k < collection.music.size() && collection.music[k] &&
            (file == name || file == name + "nl" || file == name + "st"))
            return true;
    if (id == 68)
        return collection.films[32];
    if (id == 70)
        return fullExtra();
    if (id == 72 || id == 74)
        return records.got(14) || records.got(15);
    if (id == 81 || id == 82)
        return collection.films[33] || collection.films[0] || records.got(19);
    return false;
}
bool reelKnown(u32 id) const {
    if (id >= collection.films.size() || arc.film(id).empty())
        return false;
    bool complete = records.got(12) || (collection.awards >> 53 & 1);
    return collection.films[id] || id == 33 || complete;
}
int mediaRows() const { return tab == Music ? 16 : 8; }
void mediaFirst() {
    pc.nowPlaying = -1;
    pc.mediaStart = 0;
    pc.trackTime = 0;
    if (tab == Music) {
        sound.play(arc, 0, {});
        for (u32 id : layout::tracks)
            rows.push_back(musicKnown(id) ? id : Player::empty);
    } else {
        for (u32 id : layout::reels)
            rows.push_back(reelKnown(id) ? id : Player::empty);
    }
}
void mediaFocus(int index) {
    if (rows.empty())
        return;
    index = clamp(index, 0, int(rows.size()) - 1);
    pc.mediaStart = clamp(pc.mediaStart, max(0, index - mediaRows() + 1),
                          min(index, max(0, int(rows.size()) - mediaRows())));
    focus = index - pc.mediaStart;
}
void stopMusic() {
    sound.play(arc, 0, {});
    pc.nowPlaying = -1;
    pc.trackTime = 0;
}
void playTrack(int index) {
    if (size_t(index) >= rows.size() || rows[index] == Player::empty)
        return;
    stopMusic();
    sound.play(arc, 0, "bgm/" + to_string(rows[index]));
    pc.nowPlaying = index;
    pc.trackTime = 0;
    lock_guard<mutex> guard(sound.lock);
    if (sound.tracks[0])
        sound.tracks[0]->loop = false;
}
void advanceTrack() {
    int count = int(rows.size());
    if (size_t(pc.nowPlaying) >= rows.size() || !count)
        return;
    int index = pc.nowPlaying;
    if (pc.playMode == 3) {
        vector<int> options;
        for (int i = 0; i < count; ++i)
            if (rows[i] != Player::empty && i != index)
                options.push_back(i);
        if (!options.empty()) {
            pc.shuffle = pc.shuffle * 1664525u + 1013904223u;
            index = options[pc.shuffle % options.size()];
        }
    } else if (pc.playMode != 0) {
        do {
            ++index;
            if (index == count && pc.playMode == 1) {
                stopMusic();
                return;
            }
            index %= count;
        } while (rows[index] == Player::empty && index != pc.nowPlaying);
    }
    playTrack(index);
}
void tickMusic(float dt, bool &playing) {
    if (tab != Music || pc.nowPlaying < 0 || hasPrompt() || inBackground)
        return;
    pc.trackTime += clamp(dt, 0.f, .25f);
    bool finished = false;
    {
        lock_guard<mutex> guard(sound.lock);
        finished = sound.playing && sound.lib.open && !sound.tracks[0];
    }
    if (finished && pc.trackTime >= .25f)
        advanceTrack();
    playing |= pc.nowPlaying >= 0;
}
bool mediaInput(int cmd) {
    if (cmd == OCHA_ACT_BACK || cmd == Leave) {
        closeExtra();
        return true;
    }
    if (cmd == Pc::LockCell && tab == Music) {
        pc.playMode = (pc.playMode + 1) % 4;
        return true;
    }
    if (cmd == Pc::NormalMode && tab == Music) {
        stopMusic();
        return true;
    }
    if (cmd == Pc::MediaScroll)
        return true;
    if (rows.empty())
        return false;
    if (cmd == OCHA_ACT_CONFIRM)
        cmd = Item + focus;
    if (cmd >= Item && cmd < Item + mediaRows()) {
        int index = pc.mediaStart + cmd - Item;
        if (size_t(index) >= rows.size())
            return true;
        mediaFocus(index);
        if (rows[index] != Player::empty) {
            if (tab == Music)
                playTrack(index);
            else
                watching = rows[index];
        }
        return true;
    }
    bool earlier = cmd == Pc::PageEarlier || cmd == Prev || cmd == OCHA_ACT_LEFT;
    bool later = cmd == Pc::PageLater || cmd == More || cmd == OCHA_ACT_RIGHT || cmd == OCHA_ACT_SKIP;
    if (earlier || later || cmd == OCHA_ACT_UP || cmd == OCHA_ACT_DOWN) {
        int n = int(rows.size());
        int delta = earlier ? -mediaRows() : later ? mediaRows() : cmd == OCHA_ACT_UP ? -1 : 1;
        int at = pc.mediaStart + focus + delta;
        mediaFocus(earlier || later ? clamp(at, 0, n - 1) : (at + n) % n);
        return true;
    }
    return false;
}
void mediaButtons(vector<Button> &b) const {
    b.clear();
    auto boxes = tab == Music ? layout::music : layout::movies;
    for (int i = 0; i < mediaRows() && pc.mediaStart + i < int(rows.size()); ++i) {
        auto id = rows[pc.mediaStart + i];
        string label = id == Player::empty ? "未解锁" :
                      tab == Music ? arc.music.at(id) : Book::films[id];
        b.push_back(Pc::region(Item + i, label, boxes[i + 1]));
    }
    b.push_back(Pc::region(Pc::MediaScroll, "滚动条", boxes[mediaRows() + 1]));
    if (tab == Music) {
        b.push_back(Pc::region(Pc::LockCell, "播放模式", layout::music[19]));
        b.push_back(Pc::region(Pc::NormalMode, "停止", layout::music[20]));
        b.push_back({Pc::NormalMode, "", 230, 652, 106, 58});
        b.push_back({Pc::LockCell, "", 337, 652, 159, 58});
        b.push_back({Leave, "返回", 497, 652, 121, 58});
    } else
        b.push_back({Leave, "返回", 212, 652, 144, 58});
}
bool mediaScroll(float x, float y) {
    auto area = tab == Music ? layout::music[17] : layout::movies[9];
    if (!Pc::region(0, {}, area).hit(x, y) || rows.empty())
        return false;
    float ratio = clamp((1.5f * y - area.y - 50) / (area.h - 100), 0.f, 1.f);
    int n = int(rows.size());
    pc.mediaStart = int(roundf(ratio * max(0, n - mediaRows())));
    mediaFocus(int(roundf(ratio * (n - 1))));
    return true;
}
void closeExtra() {
    Tab leaving = tab;
    list(Closed);
    if (atTitle) {
        pc.splash = false;
        pc.sub = Pc::Extra;
        focus = leaving == Tips ? (fullExtra() ? 4 : 1) :
                leaving == Album ? 1 : leaving == Music ? 2 : leaving == Movies ? 3 : 0;
    } else if (pc.resumeMenu >= 0)
        leaveDesktop();
}
void mediaScreen() {
    tell(OCHA_NOTICE_MODAL, "1");
    bool songs = tab == Music;
    const char *atlas = songs ? "music" : "movmenu";
    backdrop(atlas);
    auto boxes = songs ? layout::music : layout::movies;
    int selected = pc.mediaStart + focus;
    if (pressed >= Item && pressed < Item + mediaRows())
        selected = pc.mediaStart + pressed - Item;
    auto shortText = [&](int id, float x, float y, float w) {
        pcText(arc.words.get(id), x, y, 31, w, white, false, false);
    };
    if (songs) {
        pcChip("music", 1993, 292 + pc.playMode * 24, 150, 23, 1643, 155);
        for (auto [id, x] : {pair{145, 362}, {146, 509}, {147, 680}, {149, 1264}})
            shortText(id, float(x), 217, 160);
        if (pc.nowPlaying >= 0) {
            int at = pc.nowPlaying;
            pcChip("music", 1933, 10, 43, 53, 236, 142);
            shortText(152 + 3 * at, 293, 153, 732);
            int pos = min(35999, int(pc.trackTime));
            pcText(PcText::latin(to_string(pos / 60) + ":" + two(pos % 60)) +
                   arc.words.get(18) + arc.words.get(151 + 3 * at), 1094, 150, 33, 323);
        }
    } else if (size_t(selected) < rows.size() && rows[selected] != Player::empty) {
        int x = selected >= 10 ? (selected - 10) * 533 : 2008 + selected % 2 * 532;
        int y = selected >= 10 ? 1237 : 37 + selected / 2 * 300;
        pcChip(atlas, x, y, 531, 298, 825, 255);
        pcText(arc.words.get(133 + selected), 392, 150, 36, 1132, white, true);
    }
    for (int i = 0; i < mediaRows(); ++i) {
        int row = pc.mediaStart + i;
        if (size_t(row) >= rows.size())
            break;
        auto r = boxes[1 + i];
        float y = r.y + 3;
        bool current = row == selected;
        if (current)
            highlight(r.x + 4, y + 6, r.w - 4);
        auto color = current ? white : 0xffc3d4de;
        if (songs && row == pc.nowPlaying)
            pcChip("music", 1933, 10, 43, 53, r.x - 40, r.y - 5);
        pcText(PcText::latin(two(row + 1)), 383, y, 33, 91, color);
        if (rows[row] == Player::empty)
            pcText(arc.words.get(148), songs ? 685 : 535, y, 33, 405, 0xffa3a8b0);
        else if (songs) {
            pcText(arc.words.get(151 + 3 * row), 507, y, 33, 138, color);
            pcText(arc.words.get(152 + 3 * row), 679, y, 33, 562, color);
            pcText(arc.words.get(153 + 3 * row), 1265, y, 33, 492, color);
        } else
            pcText(arc.words.get(133 + row), 534, y, 33, 1086, color);
    }
    auto bar = boxes[mediaRows() + 1];
    float y = bar.y + (bar.h - 100) * clamp(float(selected) / max(1, int(rows.size()) - 1), 0.f, 1.f);
    pcChip(atlas, 1927, 273, 18, 110, bar.x + 10, y - 4);
    prompt(songs ? Prompt::Tracks : Prompt::Select);
}

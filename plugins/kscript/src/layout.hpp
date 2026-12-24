#pragma once
#include "expression.hpp"
namespace kscript {
struct Tween {
    int from = 0, to = 0;
    unsigned ms = 0;
    float value(double elapsed) const {
        if (!ms || elapsed >= ms)
            return float(to);
        return float(from) + (float(to) - from) * float(elapsed / ms);
    }
    void finish() { ms = 0; }
};
struct Picture {
    string file;
    Tween x{400, 400}, y{300, 300}, alpha{255, 255}, w, h;
    int dx = 0, dy = 0;
    bool visible = false;
    u32 color = 0xffffffffu;
    u32 fill = 0;
    array<bool, 4> enabled{};
    string clip;
    unsigned time = 0, maskMs = 0;
    string transition;
    bool flip = false;
    unsigned snapshot = 0;
    unsigned duration() const { return max({x.ms, y.ms, w.ms, h.ms, alpha.ms}); }
    void settle() {
        x.finish();
        y.finish();
        w.finish();
        h.finish();
        maskMs = 0;
        alpha.finish();
    }
};
struct Audio {
    string file;
    unsigned event = 0;
    bool loop = false;
    int fade = 0;
};
enum class Page { Entry, Dialogue, Timer, Choice, Click };
struct Layout : Registers {
    Archive *game = nullptr;
    Scene scene;
    float width = 800, height = 600;
    map<pair<int, int>, Picture> layers;
    map<int, int> depth;
    array<Audio, 6> tracks;
    string text, voice, mask;
    int speaker = 0;
    unsigned clock = 0, serial = 0, delay = 0;
    set<int> viewed;
    bool window = true;
    Page page = Page::Entry;
    vector<Choice> choices;
    vector<u8> areas;
    string error;
    u32 offset = 0;
    bool fail(const string &reason) {
        if (error.empty())
            error = "KScript 偏移 " + to_string(offset) + "，" + reason;
        return false;
    }
    static bool range(int n, int top = 65535) { return n >= 0 && n <= top; }
    static bool channel(int a, int b) { return range(a, 255) && range(b, 255); }
    bool sound(int bus, const string &key, bool loop, bool silentId = false) {
        if (bus < 0 || size_t(bus) >= tracks.size() || !identifier(key))
            return false;
        if (silentId && key.size() == 8 && key.ends_with("00000")) {
            tracks[bus] = {{}, ++serial};
            return true;
        }
        auto source = lower(key) + ".ogg";
        if (!game->sound(source))
            return false;
        tracks[bus] = {source, ++serial, loop};
        return true;
    }
    bool image(int a, int b, const string &key) {
        if (!channel(a, b) || !identifier(key))
            return false;
        auto source = lower(key) + ".kgp";
        if (!game->image(source))
            return false;
        auto &l = layers[{a, b}];
        l = {};
        l.file = source;
        l.time = clock;
        return true;
    }
    unsigned animation() const {
        unsigned longest = 0;
        for (auto &[id, l] : layers) {
            longest = max(longest, l.duration());
            if (!l.clip.empty()) {
                auto &a = game->animations.at(l.clip);
                if (!a.cycle && l.time == clock && l.visible)
                    longest = max(longest, unsigned((a.until.back().first * 1000 + 59) / 60));
            }
        }
        return longest;
    }
    void settle() {
        if (page == Page::Timer || page == Page::Click || page == Page::Dialogue) {
            unsigned time = max(delay, animation());
            clock += time;
            for (auto &[id, l] : layers)
                l.settle();
            for (auto &song : tracks)
                if (song.fade && unsigned(song.fade) <= time)
                    song = {{}, ++serial};
        }
        text.clear();
        voice.clear();
        tracks[1] = {{}, ++serial};
        delay = 0;
        page = Page::Entry;
    }
    bool options() {
        if (mask.empty() || !game->mask(mask))
            return false;
        auto &m = game->masks.at(mask);
        struct Rect {
            unsigned x1 = UINT32_MAX, y1 = UINT32_MAX, x2 = 0, y2 = 0;
        };
        map<int, Rect> rect;
        for (unsigned y = 0; y < m.height; ++y)
            for (unsigned x = 0; x < m.width; ++x) {
                unsigned id = m.hit(x, y);
                if (!id)
                    continue;
                auto &r = rect[id];
                r.x1 = min(r.x1, x);
                r.y1 = min(r.y1, y);
                r.x2 = max(r.x2, x + 1);
                r.y2 = max(r.y2, y + 1);
            }
        if (rect.empty() || rect.size() > 32)
            return false;
        float sx = 960.f / m.width, sy = 720.f / m.height;
        for (auto &[id, r] : rect) {
            choices.push_back({{},
                               int(areas.size()),
                               160 + r.x1 * sx,
                               r.y1 * sy,
                               (r.x2 - r.x1) * sx,
                               (r.y2 - r.y1) * sy});
            areas.push_back(u8(id));
        }
        page = Page::Choice;
        return true;
    }
    int hit(float x, float y) const {
        if (page != Page::Choice || x < 160 || y < 0 || x >= 1120 || y >= 720 || !isfinite(x) ||
            !isfinite(y))
            return -1;
        auto &m = game->masks.at(mask);
        int id = m.hit(int((x - 160) * m.width / 960), int(y * m.height / 720));
        auto pos = find(areas.begin(), areas.end(), id);
        return pos == areas.end() ? -1 : int(pos - areas.begin());
    }
};
} // namespace kscript

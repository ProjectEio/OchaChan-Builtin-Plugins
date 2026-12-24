#pragma once
#include "archive.hpp"

namespace e3 {
inline string_view trim(string_view s) {
    while (!s.empty() && isspace(u8(s.front())))
        s.remove_prefix(1);
    while (!s.empty() && isspace(u8(s.back())))
        s.remove_suffix(1);
    return s;
}
inline bool whole(string_view s, int &value, int limit = 1000000) {
    if (s.empty())
        return false;
    auto last = s.data() + s.size();
    auto r = from_chars(s.data(), last, value);
    return r.ec == errc() && r.ptr == last && value >= 0 && value <= limit;
}
inline bool real(string_view s, float &value) {
    if (s.empty() || s.size() > 20 || s.find_first_not_of("-.0123456789") != s.npos)
        return false;
    char buf[21] = {};
    memcpy(buf, s.data(), s.size());
    char *end = nullptr;
    value = strtof(buf, &end);
    return end == buf + s.size() && isfinite(value) && abs(value) <= 65536;
}
// Values are expressed in the authored coordinate system and script ticks.
// Velocity and bounds stay attached to each channel until an action changes them.
struct Axis {
    auto operator<=>(const Axis &) const = default;
    float value = 0, velocity = 0, low = -65536, high = 65536;
    bool advance(float ticks) {
        if (low > high)
            return false;
        value = clamp(value + ticks * velocity, low, high);
        return true;
    }
};
struct Pose {
    auto operator<=>(const Pose &) const = default;
    Axis x, y, w{1}, h{1}, a{0, 0, 0, 1}, volume{1, 0, 0, 1};
    float r = 1, g = 1, b = 1;
    int alignX = 0, alignY = 0;
    bool advance(float ticks) {
        return x.advance(ticks) && y.advance(ticks) && w.advance(ticks) && h.advance(ticks) &&
               a.advance(ticks) && volume.advance(ticks);
    }
    u32 tint() const {
        auto channel = [](float v) { return u32(clamp(v, 0.f, 1.f) * 255 + .5f); };
        return channel(r) | (channel(g) << 8) | (channel(b) << 16) | (channel(a.value) << 24);
    }
};
enum class Key {
    X,
    Y,
    W,
    H,
    A,
    Volume,
    VX,
    VY,
    VW,
    VH,
    VA,
    VVolume,
    XMin,
    YMin,
    WMin,
    HMin,
    AMin,
    VolMin,
    XMax,
    YMax,
    WMax,
    HMax,
    AMax,
    VolMax,
    Red,
    Green,
    Blue,
    AlignX,
    AlignY,
    Play,
    Stop,
    StepTime,
    RealTime,
    End
};
struct Change {
    int tick;
    Key key;
    float value;
    void apply(Pose &p) const {
        Axis *axes[] = {&p.x, &p.y, &p.w, &p.h, &p.a, &p.volume};
        auto index = int(key);
        if (index < 24) {
            auto &axis = *axes[index % 6];
            switch (index / 6) {
            case 0:
                axis.value = value;
                break;
            case 1:
                axis.velocity = value;
                break;
            case 2:
                axis.low = value;
                break;
            case 3:
                axis.high = value;
                break;
            }
            return;
        }
        switch (key) {
        case Key::Red:
            p.r = value;
            break;
        case Key::Green:
            p.g = value;
            break;
        case Key::Blue:
            p.b = value;
            break;
        case Key::AlignX:
            p.alignX = int(value);
            break;
        case Key::AlignY:
            p.alignY = int(value);
            break;
        default:
            break;
        }
    }
};
struct Action {
    vector<Change> changes;
    int length = -1;
    int interval = 0, size = 0;
    int play = 0;
    bool stop = false;
    bool add(const string &time, const string &tag, const string &parameter) {
        static constexpr string_view names[] = {
            "X",      "Y",      "W",     "H",    "A",        "VOL",      "VX",   "VY",   "VW",
            "VH",     "VA",     "VVOL",  "XMIN", "YMIN",     "WMIN",     "HMIN", "AMIN", "VOLMIN",
            "XMAX",   "YMAX",   "WMAX",  "HMAX", "AMAX",     "VOLMAX",   "R",    "G",    "B",
            "ALIGNX", "ALIGNY", "PLAY2", "STOP", "STEPTIME", "REALTIME", "END"};
        auto it = find(begin(names), end(names), tag);
        if (it == end(names) || changes.size() >= 2048)
            return false;
        auto key = Key(it - begin(names));
        int tick = 0;
        float value = 0;
        if (!whole(time, tick, 36000) || !real(parameter, value))
            return false;
        switch (key) {
        case Key::End:
            if (length >= 0)
                return false;
            length = tick;
            break;
        case Key::AlignX:
        case Key::AlignY:
            if (value != 0 && value != 1 && value != 2)
                return false;
            break;
        case Key::Play:
            if (tick || play || stop || (value != -1 && value != 1))
                return false;
            play = int(value);
            break;
        case Key::Stop:
            if (tick || play || stop || value != 1)
                return false;
            stop = true;
            break;
        case Key::StepTime:
        case Key::RealTime:
            if (tick || value != 1)
                return false;
            break;
        default:
            break;
        }
        changes.push_back({tick, key, value});
        return true;
    }
    bool finalize() {
        if (length < 0 || changes.empty() || changes.back().key != Key::End)
            return false;
        stable_sort(changes.begin(), changes.end(),
                    [](auto &a, auto &b) { return a.tick < b.tick; });
        Pose test;
        return sample({}, float(length), test);
    }
    bool sample(const Pose &start, float ticks, Pose &result) const {
        result = start;
        float last = 0;
        ticks = clamp(ticks, 0.f, float(length));
        for (auto &c : changes) {
            if (float(c.tick) > ticks)
                break;
            if (c.tick != last && !result.advance(c.tick - last))
                return false;
            last = float(c.tick);
            c.apply(result);
        }
        return result.advance(ticks - last);
    }
};
} // namespace e3

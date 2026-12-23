#pragma once
#include "runtime/resources.hpp"
#include <bit>
#include <cmath>
#include <charconv>
#include <span>
#include <sstream>

namespace source_engine {
using namespace ocha::playback;
using Buffer = span<const u8>;
inline float scalar(const u8 *p) { return bit_cast<float>(le(p)); }
struct Point {
    float x = 0, y = 0, z = 0;
    Point operator+(Point other) const { return {x + other.x, y + other.y, z + other.z}; }
    Point operator*(float scale) const { return {x * scale, y * scale, z * scale}; }
    float dot(Point other) const { return x * other.x + y * other.y + z * other.z; }
    bool valid() const { return abs(x) <= 65536 && abs(y) <= 65536 && abs(z) <= 65536; }
    static Point read(const u8 *p) { return {scalar(p), scalar(p + 4), scalar(p + 8)}; }
    bool parse(const string &s) {
        istringstream in(s);
        in.imbue(locale::classic());
        if (!(in >> x >> y >> z) || !valid())
            return false;
        in >> ws;
        return in.eof();
    }
};
struct Plane {
    Point normal;
    float dist, expand;
    u32 color;
};
struct Solid {
    vector<Plane> sides;
    bool clipOnly;
    bool blocks(Point feet) const {
        for (auto &p : sides)
            if (p.normal.dot(feet) >= p.dist + p.expand - .001f)
                return false;
        return true;
    }
    // Intersect a view ray with the half-spaces of a convex Source brush.
    // Texture reflectivity comes from dtexdata_t, in linear RGB.
    void cast(Point origin, Point ray, float &nearest, u32 &color) const {
        if (clipOnly)
            return;
        float first = 0, last = nearest;
        u32 hit = 0;
        for (auto &s : sides) {
            float d = s.dist - s.normal.dot(origin);
            float slope = s.normal.dot(ray);
            if (abs(slope) < .000001f) {
                if (d < 0)
                    return;
                continue;
            }
            auto t = d / slope;
            if (slope < 0) {
                if (t > first) {
                    first = t;
                    hit = s.color;
                }
            } else
                last = min(last, t);
            if (first >= last)
                return;
        }
        if (first > 0 && hit) {
            nearest = first;
            color = hit;
        }
    }
};
struct Trigger {
    Point low, high;
    string message;
    bool inside(Point p) const {
        return p.x + 16 >= low.x && p.x - 16 <= high.x && p.y + 16 >= low.y && p.y - 16 <= high.y &&
               p.z + 72 >= low.z && p.z <= high.z;
    }
};
struct Snapshot {
    u32 id = 0;
    Point feet;
    float yaw = 0, fall = 0;
    u64 fired = 0;
};
struct Map {
    vector<Solid> solids;
    vector<Trigger> events;
    Snapshot initial;
    bool free(Point p) const {
        if (!p.valid())
            return false;
        for (auto &s : solids)
            if (s.blocks(p))
                return false;
        return true;
    }
    static bool field(string_view &src, string &value) {
        if (!src.starts_with('"'))
            return false;
        src.remove_prefix(1);
        auto end = src.find('"');
        if (end > 1024)
            return false;
        value = src.substr(0, end);
        src.remove_prefix(end + 1);
        return true;
    }
    bool entities(Buffer data, Buffer models) {
        if (data.empty() || data.size() > 2u << 20 || models.empty() || models.size() % 48)
            return false;
        string_view src(reinterpret_cast<const char *>(data.data()), data.size());
        auto whitespace = [&]() {
            while (!src.empty() && u8(src.front()) <= 32)
                src.remove_prefix(1);
        };
        bool world = false, spawn = false;
        map<string, string> messages;
        vector<string> names;
        whitespace();
        while (!src.empty()) {
            if (!src.starts_with('{'))
                return false;
            src.remove_prefix(1);
            whitespace();
            map<string, string> kv;
            while (!src.starts_with('}')) {
                string k, v;
                if (!field(src, k))
                    return false;
                whitespace();
                if (!field(src, v) || kv.size() >= 128 || !kv.emplace(lower(k), v).second)
                    return false;
                whitespace();
            }
            src.remove_prefix(1);
            whitespace();
            auto kind = kv["classname"];
            if (kind == "worldspawn") {
                if (world)
                    return false;
                world = true;
            } else if (kind == "info_player_start") {
                Point angles;
                if (spawn || !initial.feet.parse(kv["origin"]) ||
                    (kv.contains("angles") && !angles.parse(kv["angles"])) || angles.x || angles.z)
                    return false;
                initial.yaw = angles.y;
                spawn = true;
            } else if (kind == "game_text") {
                if (kv["targetname"].empty() || kv["message"].empty() ||
                    !messages.emplace(kv["targetname"], kv["message"]).second)
                    return false;
            } else if (kind == "trigger_once") {
                auto &model = kv["model"];
                if (!model.starts_with('*') || events.size() >= 64 || kv["spawnflags"] != "1" ||
                    (kv.contains("startdisabled") && kv["startdisabled"] != "0") ||
                    kv.contains("filtername"))
                    return false;
                u32 id = 0;
                auto r = from_chars(model.data() + 1, model.data() + model.size(), id);
                if (r.ec != errc{} || r.ptr != model.data() + model.size() || !id ||
                    id >= models.size() / 48)
                    return false;
                auto p = models.data() + 48 * id;
                Point a = Point::read(p), b = Point::read(p + 12);
                if (!a.valid() || !b.valid() || a.x >= b.x || a.y >= b.y || a.z >= b.z)
                    return false;
                if (kv.contains("origin")) {
                    Point o;
                    if (!o.parse(kv["origin"]))
                        return false;
                    a = a + o;
                    b = b + o;
                }
                auto io = kv["onstarttouch"];
                replace(io.begin(), io.end(), char(27), ',');
                auto cut = io.find(',');
                if (cut == string::npos ||
                    (!io.ends_with(",Display,,0,-1") && !io.ends_with(",Display,,0,1")) ||
                    count(io.begin(), io.end(), ',') != 4)
                    return false;
                names.push_back(io.substr(0, cut));
                events.push_back({a, b, {}});
            } else if (kind != "light" && kind != "light_environment" && kind != "light_spot")
                return false;
        }
        for (size_t i = 0; i < names.size(); ++i) {
            auto m = messages.find(names[i]);
            if (m == messages.end())
                return false;
            events[i].message = m->second;
        }
        return world && spawn;
    }
    // Source SDK 2013 public/bspfile.h. Reject compressed lumps and
    // displacements; brushes alone cannot represent displacement collision.
    bool parse(const Bytes &bytes) {
        if (bytes.size() < 1036 || memcmp(bytes.data(), "VBSP", 4) || le(&bytes[4]) != 20)
            return false;
        array<Buffer, 64> parts;
        for (int i = 0; i < 64; ++i) {
            auto h = &bytes[8 + i * 16];
            auto p = le(h), n = le(h + 4);
            if (!n)
                continue;
            if (p < 1036 || p > bytes.size() || n > bytes.size() - p || le(h + 12))
                return false;
            parts[i] = Buffer(bytes).subspan(p, n);
            for (int j = 0; j < i; ++j)
                if (!parts[j].empty() && parts[j].data() < parts[i].data() + n &&
                    parts[i].data() < parts[j].data() + parts[j].size())
                    return false;
        }
        auto planes = parts[1], materials = parts[2], tex = parts[6], brushes = parts[18],
             sides = parts[19];
        if (!parts[26].empty() || planes.size() % 20 || materials.size() % 32 || tex.size() % 72 ||
            brushes.size() % 12 || sides.size() % 8 || brushes.size() > 4096 * 12 ||
            !entities(parts[0], parts[14]))
            return false;
        unsigned budget = 0, visible = 0;
        for (size_t at = 0; at < brushes.size(); at += 12) {
            u32 start = le(&brushes[at]), count = le(&brushes[at + 4]),
                contents = le(&brushes[at + 8]);
            if (count < 4 || count > 128 || u64(start) + count > sides.size() / 8)
                return false;
            if (!contents || contents == 0x40000000u)
                continue;
            if ((contents & ~0x08010001u) || !(contents & 0x10001) || (budget += count) > 768)
                return false;
            Solid solid{{}, !(contents & 1)};
            for (u32 i = 0; i < count; ++i) {
                auto s = sides.data() + (start + i) * 8;
                u32 plane = le16(s), info = le16(s + 2);
                if (plane >= planes.size() / 20 || le16(s + 4) != 0xffff)
                    return false;
                auto p = planes.data() + plane * 20;
                auto n = Point::read(p);
                float d = scalar(p + 12);
                if (!n.valid() || abs(n.dot(n) - 1) > .01f || !(abs(d) <= 65536))
                    return false;
                u32 color = 0;
                if (!solid.clipOnly && !le16(s + 6)) {
                    if (info >= tex.size() / 72)
                        return false;
                    auto ti = tex.data() + info * 72;
                    auto index = le(ti + 68);
                    if (index >= materials.size() / 32)
                        return false;
                    auto rgb = Point::read(materials.data() + 32 * index);
                    if (!rgb.valid() || min({rgb.x, rgb.y, rgb.z}) < 0 ||
                        max({rgb.x, rgb.y, rgb.z}) > 1)
                        return false;
                    auto channel = [](float v) { return u32(lroundf(255 * sqrtf(v))); };
                    color = 0xff000000 | channel(rgb.x) | (channel(rgb.y) << 8) |
                            (channel(rgb.z) << 16);
                    ++visible;
                }
                float expand = 16 * (abs(n.x) + abs(n.y)) + 72 * max(0.f, -n.z);
                solid.sides.push_back({n, d, expand, color});
            }
            solids.push_back(std::move(solid));
        }
        initial.id = ocha::runtime::fnv1a(bytes.data(), u32(bytes.size()));
        return visible && free(initial.feet);
    }
};
} // namespace source_engine

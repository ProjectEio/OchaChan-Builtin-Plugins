#pragma once
#include "runtime/resources.hpp"
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <span>

namespace goldsrc {
using namespace ocha::playback;
using View = span<const u8>;
struct Vec {
    float x = 0, y = 0, z = 0;
    Vec operator+(Vec b) const { return {x + b.x, y + b.y, z + b.z}; }
    Vec operator-(Vec b) const { return {x - b.x, y - b.y, z - b.z}; }
    Vec operator*(float s) const { return {x * s, y * s, z * s}; }
    float dot(Vec b) const { return x * b.x + y * b.y + z * b.z; }
    bool valid() const { return abs(x) <= 65536 && abs(y) <= 65536 && abs(z) <= 65536; }
};
inline float real(const u8 *p) { return bit_cast<float>(le(p)); }
inline Vec vec(const u8 *p) { return {real(p), real(p + 4), real(p + 8)}; }
struct Texture {
    u32 w = 0, h = 0;
    vector<u32> pixels;
    bool load(View src) {
        if (src.size() < 40)
            return false;
        w = le(&src[16]);
        h = le(&src[20]);
        if (!w || !h || w > 2048 || h > 2048 || w % 16 || h % 16)
            return false;
        size_t p = 40;
        for (unsigned i = 0; i < 4; ++i) {
            if (le(&src[24 + 4 * i]) != p)
                return false;
            p += (w * h) >> (2 * i);
        }
        if (p + 770 > src.size() || le16(&src[p]) != 256)
            return false;
        pixels.resize(w * h);
        for (u32 i = 0; i < w * h; ++i) {
            auto c = &src[p + 2 + 3 * src[40 + i]];
            pixels[i] = 0xff000000 | c[0] | (u32(c[1]) << 8) | (u32(c[2]) << 16);
        }
        return true;
    }
    u32 sample(float u, float v) const {
        auto tile = [](float value, int size) { return (int(floorf(value)) % size + size) % size; };
        return pixels[tile(v, h) * w + tile(u, w)];
    }
};
struct Face {
    vector<Vec> points;
    Vec s, t;
    float su, tv;
    u32 tex;
};
struct Plane {
    Vec normal;
    float dist;
};
struct Clip {
    u32 plane;
    int child[2];
};
struct End {
    Vec low, high;
    string section;
};
struct State {
    u32 signature = 0;
    Vec pos;
    float yaw = 0, vz = 0;
};
struct Entities {
    string_view text;
    void skip() {
        while (!text.empty() && u8(text.front()) <= 32)
            text.remove_prefix(1);
    }
    bool quoted(string &s) {
        skip();
        if (!text.starts_with('"'))
            return false;
        text.remove_prefix(1);
        auto end = text.find('"');
        if (end > 512)
            return false;
        s = text.substr(0, end);
        text.remove_prefix(end + 1);
        return true;
    }
    static bool number(string_view &s, float &v) {
        while (s.starts_with(' '))
            s.remove_prefix(1);
        if (s.empty())
            return false;
        string token(s.substr(0, s.find(' ')));
        char *end = nullptr;
        v = strtof(token.c_str(), &end);
        if (end != token.data() + token.size() || abs(v) > 65536 || !isfinite(v))
            return false;
        s.remove_prefix(token.size());
        return true;
    }
    static bool position(string_view s, Vec &v) {
        return number(s, v.x) && number(s, v.y) && number(s, v.z) && s.empty();
    }
};
// BSP30 lump ids, widths and signed clip children follow Valve's
// halflife/utils/common/bspfile.h. The standing player uses hull 1.
struct Level {
    vector<Texture> textures;
    vector<Face> faces;
    vector<Plane> planes;
    vector<Clip> clips;
    vector<End> exits;
    State spawn;
    string title;
    int root = -1;
    bool open(Vec pos) const {
        if (!pos.valid())
            return false;
        int i = root;
        while (i >= 0) {
            auto &node = clips[i];
            auto &p = planes[node.plane];
            i = node.child[pos.dot(p.normal) < p.dist];
        }
        return i == -1;
    }
    bool hull(View p, View c) {
        if (p.empty() || p.size() % 20 || p.size() > 65536 * 20 || c.empty() || c.size() % 8 ||
            c.size() > 32767 * 8)
            return false;
        for (size_t i = 0; i < p.size(); i += 20) {
            auto n = vec(&p[i]);
            float d = real(&p[i + 12]);
            if (!n.valid() || abs(n.dot(n) - 1) > .01f || !isfinite(d) || abs(d) > 65536)
                return false;
            planes.push_back({n, d});
        }
        for (size_t i = 0; i < c.size(); i += 8) {
            Clip node{le(&c[i]), {int16_t(le16(&c[i + 4])), int16_t(le16(&c[i + 6]))}};
            if (node.plane >= planes.size())
                return false;
            for (int child : node.child)
                if (child >= int(c.size() / 8) || child < -2)
                    return false;
            clips.push_back(node);
        }
        if (root < 0 || root >= int(clips.size()))
            return false;
        vector<int> depth(clips.size());
        auto trace = [&](auto &&self, int i, int remaining) -> int {
            if (i < 0)
                return 0;
            if (remaining <= 0 || depth[i] < 0)
                return -1;
            if (depth[i])
                return depth[i];
            depth[i] = -1;
            auto &node = clips[i];
            auto a = self(self, node.child[0], remaining - 1),
                 b = self(self, node.child[1], remaining - 1);
            if (a < 0 || b < 0 || max(a, b) >= remaining)
                return -1;
            return depth[i] = max(a, b) + 1;
        };
        return trace(trace, root, 256) > 0;
    }
    bool entities(View data, View models) {
        if (data.empty() || data.size() > 1048576)
            return false;
        Entities ent{{reinterpret_cast<const char *>(data.data()), data.size()}};
        bool world = false, start = false;
        for (;;) {
            ent.skip();
            if (ent.text.empty())
                break;
            if (!ent.text.starts_with('{'))
                return false;
            ent.text.remove_prefix(1);
            map<string, string> fields;
            for (;;) {
                ent.skip();
                if (ent.text.starts_with('}')) {
                    ent.text.remove_prefix(1);
                    break;
                }
                string k, v;
                if (!ent.quoted(k) || !ent.quoted(v) || fields.size() >= 128 ||
                    !fields.emplace(k, v).second)
                    return false;
            }
            auto kind = fields["classname"];
            if (kind == "worldspawn") {
                if (world)
                    return false;
                world = true;
                title = utf8(fields["message"]);
            } else if (kind == "info_player_start") {
                if (start || !ent.position(fields["origin"], spawn.pos))
                    return false;
                start = true;
                if (fields.contains("angles")) {
                    Vec angle;
                    if (!ent.position(fields["angles"], angle) || angle.x || angle.z)
                        return false;
                    spawn.yaw = angle.y;
                } else if (fields.contains("angle")) {
                    string_view s = fields["angle"];
                    if (!ent.number(s, spawn.yaw) || !s.empty())
                        return false;
                }
            } else if (kind == "trigger_endsection") {
                auto &s = fields["model"];
                if (!s.starts_with('*') || s.size() < 2 || fields["section"].empty() ||
                    (fields.contains("spawnflags") && fields["spawnflags"] != "0"))
                    return false;
                u32 id = 0;
                auto r = from_chars(s.data() + 1, s.data() + s.size(), id);
                if (r.ec != errc{} || r.ptr != s.data() + s.size() || !id ||
                    id >= models.size() / 64)
                    return false;
                auto m = &models[64 * id];
                Vec low = vec(m), high = vec(m + 12);
                if (!low.valid() || !high.valid() || low.x >= high.x || low.y >= high.y ||
                    low.z >= high.z)
                    return false;
                exits.push_back({low, high, utf8(fields["section"])});
            } else if (kind != "light" && kind != "light_environment" &&
                       kind != "info_player_deathmatch")
                return false;
        }
        return world && start && open(spawn.pos);
    }
    bool load(const Bytes &b) {
        if (b.size() < 124 || le(b.data()) != 30)
            return false;
        array<View, 15> lump;
        for (unsigned i = 0; i < 15; ++i) {
            auto start = le(&b[4 + i * 8]), size = le(&b[8 + i * 8]);
            if (start > b.size() || size > b.size() - start || (size && start < 124))
                return false;
            lump[i] = View(b).subspan(start, size);
            for (unsigned j = 0; j < i; ++j)
                if (size && !lump[j].empty() && lump[i].data() < lump[j].data() + lump[j].size() &&
                    lump[j].data() < lump[i].data() + size)
                    return false;
        }
        auto models = lump[14], tex = lump[2], points = lump[3], info = lump[6], edges = lump[12],
             indices = lump[13], surface = lump[7];
        if (models.empty() || models.size() % 64 || tex.size() < 4 || points.size() % 12 ||
            info.size() % 40 || edges.size() % 4 || indices.size() % 4 || surface.size() % 20)
            return false;
        root = int(le(&models[40]));
        if (!hull(lump[1], lump[9]) || !entities(lump[0], models))
            return false;
        auto count = le(tex.data());
        if (!count || count > 4096 || 4 + count * 4 > tex.size())
            return false;
        textures.resize(count);
        auto first = le(&models[56]), num = le(&models[60]);
        if (!num || num > 16384 || u64(first) + num > surface.size() / 20)
            return false;
        u32 total = 0;
        u64 memory = 0;
        for (u32 i = first; i < first + num; ++i) {
            auto f = &surface[i * 20];
            auto begin = le(f + 4);
            u32 n = le16(f + 8), material = le16(f + 10);
            if (n < 3 || n > 128 || (total += n) > 65536 || u64(begin) + n > indices.size() / 4 ||
                material >= info.size() / 40)
                return false;
            auto t = &info[material * 40];
            Face face{{}, vec(t), vec(t + 16), real(t + 12), real(t + 28), le(t + 32)};
            if (!face.s.valid() || !face.t.valid() || !isfinite(face.su) || !isfinite(face.tv) ||
                face.tex >= count)
                return false;
            auto &image = textures[face.tex];
            if (image.pixels.empty()) {
                u32 off = le(&tex[4 + 4 * face.tex]);
                if (off < 4 + count * 4 || off >= tex.size() || !image.load(tex.subspan(off)))
                    return false;
                memory += image.pixels.size() * 4;
                if (memory > 128u << 20)
                    return false;
            }
            for (u32 j = 0; j < n; ++j) {
                auto edge = int32_t(le(&indices[4 * (begin + j)]));
                auto k = edge < 0 ? 0u - u32(edge) : u32(edge);
                if (k >= edges.size() / 4)
                    return false;
                auto v = le16(&edges[k * 4 + (edge < 0 ? 2 : 0)]);
                if (size_t(v) >= points.size() / 12)
                    return false;
                auto a = vec(&points[12 * v]);
                if (!a.valid() || !(abs(a.dot(face.s) + face.su) < 1e7f) ||
                    !(abs(a.dot(face.t) + face.tv) < 1e7f))
                    return false;
                face.points.push_back(a);
            }
            faces.push_back(std::move(face));
        }
        spawn.signature = ocha::runtime::fnv1a(b.data(), u32(b.size()));
        return true;
    }
};
} // namespace goldsrc

#pragma once
#include "archive.hpp"
#include "inflate_zlib.hpp"

namespace caramel {
struct Glyph {
    int width = 0, height = 0;
    Bytes alpha;
};
struct Font {
    u32 size = 0, channels = 0, half = 0, slots = 0;
    bool compressed = false, custom = false;
    Bytes data;
    map<u32, Glyph> cache;
    bool load(Bytes bytes) {
        if (bytes.size() < 20 || memcmp(bytes.data(), "FNT2", 4))
            return false;
        data = std::move(bytes);
        auto mode = le(data.data() + 4), flags = le(data.data() + 12);
        size = le(data.data() + 8);
        if ((mode != 0 && mode != 3) || size < 4 || size > 128 || size % 2 || (flags & 0x7ffffffe))
            return false;
        channels = mode + 1;
        compressed = flags & 1;
        custom = flags >> 31;
        slots = custom ? 256 : 65536;
        if (compressed) {
            u32 table = 16 + slots * 6;
            if (data.size() < table)
                return false;
            for (u32 i = 0; i < slots; ++i) {
                u32 start = le(data.data() + 16 + i * 4),
                    n = le16(data.data() + 16 + slots * 4 + i * 2);
                if (!start && !n)
                    continue;
                if (start < table || !n || u64(start) + n > data.size())
                    return false;
            }
        } else {
            if (data.size() < 20 + 2 * slots)
                return false;
            half = le(data.data() + 16);
            u32 last = 0;
            for (u32 i = 0; i < slots; i++)
                last = max(last, u32(le16(data.data() + 20 + i * 2)));
            if (!last || half > last ||
                20 + slots * 2 + u64(size) * size * channels * (2 * last - half) / 2 != data.size())
                return false;
        }
        return true;
    }
    const Glyph *get(u32 code) {
        if (auto it = cache.find(code); it != cache.end())
            return &it->second;
        if (code >= slots || !size || cache.size() > 16384)
            return nullptr;
        u32 width = !custom && code <= 255 ? size / 2 : size;
        Glyph g;
        g.width = int(width);
        g.height = int(size);
        auto n = width * size;
        const u8 *ptr = nullptr;
        Bytes expanded;
        if (!custom && code == 32) {
            g.alpha.resize(n);
            return &cache.emplace(code, std::move(g)).first->second;
        }
        if (compressed) {
            auto start = le(data.data() + 16 + code * 4);
            u32 len = le16(data.data() + 16 + slots * 4 + code * 2);
            if (!start || !len ||
                !ocha::codec::inflateZlib(data.data() + start, len, expanded, n * channels,
                                          128 * 128 * 4, true))
                return nullptr;
            ptr = expanded.data();
        } else {
            auto id = le16(data.data() + 20 + code * 2);
            if (!id || ((u32(id) <= half) != (width == size / 2)))
                return nullptr;
            auto prev = u32(id - 1);
            auto offset =
                20 + slots * 2 + u64(size) * size * channels * (2 * prev - min(half, prev)) / 2;
            if (offset + n * channels > data.size())
                return nullptr;
            ptr = data.data() + offset;
        }
        g.alpha.resize(n);
        for (size_t i = 0; i < n; ++i)
            g.alpha[i] = ptr[i * channels + channels - 1];
        return &cache.emplace(code, std::move(g)).first->second;
    }
};
struct Line {
    using Glyphs = vector<const Glyph *>;
    struct Run {
        Glyphs base, ruby;
        int width = 0;
        bool newline = false;
    };
    vector<Run> body;
    Glyphs name;
    string plain, speaker;
};
struct Typography {
    Font main, small, name, extra;
    size_t glyphs = 0, annotations = 0, custom = 0;
    map<pair<string, u32>, Line> prepared;
    bool load(const Archive &g) {
        for (auto [key, f] : {pair{"normal.fnt", &main},
                              {"normal_ruby.fnt", &small},
                              {"name.fnt", &name},
                              {"gaiji_normal.fnt", &extra}}) {
            if (!g.files.contains(key))
                continue;
            if (!f->load(g.read(key, 32u << 20)) || f->custom != (f == &extra))
                return false;
        }
        return main.size || (!small.size && !name.size && !extra.size);
    }
    static bool next(string_view &str, u32 &code) {
        if (str.empty())
            return false;
        code = u8(str.front());
        str.remove_prefix(1);
        if ((code >= 0x81 && code <= 0x9f) || (code >= 0xe0 && code <= 0xfc)) {
            if (str.empty())
                return false;
            auto trail = u8(str.front());
            if (trail < 0x40 || trail > 0xfc || trail == 0x7f)
                return false;
            code = (code << 8) | trail;
            str.remove_prefix(1);
        }
        return true;
    }
    bool append(Line::Glyphs &out, u32 code, Font &font) {
        if (!main.size)
            return true;
        const Glyph *glyph;
        if (code >= 0xf040 && code <= 0xf9fc) {
            u32 index = ((code >> 8) - 0xf0) * 188 + (code & 255) - 0x40 - ((code & 255) >= 0x80);
            glyph = extra.get(index);
            ++custom;
        } else
            glyph = font.get(code);
        if (!glyph || ++glyphs > 2000000)
            return false;
        out.push_back(glyph);
        return true;
    }
    bool phrase(string_view s, Font &font, Line::Glyphs &out) {
        while (!s.empty()) {
            u32 c;
            if (!next(s, c) || !append(out, c, font))
                return false;
        }
        return true;
    }
    bool parse(string_view s, Line &line) {
        if (s.size() > 8192)
            return false;
        if (s.starts_with("\x81\x79")) {
            s.remove_prefix(2);
            auto e = s.find("\x81\x7a");
            if (e == s.npos || !e || !phrase(s.substr(0, e), name, line.name))
                return false;
            line.speaker = utf8(s.substr(0, e));
            s.remove_prefix(e + 2);
        }
        while (!s.empty()) {
            Line::Run run;
            if (s.front() == '(' && s.find(',') < s.find(')')) {
                auto comma = s.find(','), end = s.find(')');
                if (end == s.npos || comma <= 1 || end <= comma + 1)
                    return false;
                auto base = s.substr(1, comma - 1);
                auto ruby = s.substr(comma + 1, end - comma - 1);
                if (!phrase(base, main, run.base) || !phrase(ruby, small, run.ruby))
                    return false;
                line.plain += utf8(base);
                ++annotations;
                s.remove_prefix(end + 1);
            } else {
                auto before = s;
                u32 code;
                if (!next(s, code))
                    return false;
                if (code == 13)
                    continue;
                if (code == 10)
                    run.newline = true;
                else if (!append(run.base, code, main))
                    return false;
                line.plain += utf8(before.substr(0, before.size() - s.size()));
            }
            for (auto glyph : run.base)
                run.width += glyph->width;
            if (main.size)
                line.body.push_back(std::move(run));
        }
        return !line.plain.empty();
    }
    const Line *prepare(const string &file, u32 pc, string_view encoded) {
        auto key = make_pair(file, pc);
        if (auto found = prepared.find(key); found != prepared.end())
            return &found->second;
        Line line;
        if (!parse(encoded, line))
            return nullptr;
        return &prepared.emplace(std::move(key), std::move(line)).first->second;
    }
};
} // namespace caramel

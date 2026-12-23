#pragma once
#include "story.hpp"
#include "archive_index.hpp"
extern "C" {
#include "puff/puff.h"
}
#include <span>

// Unprotected archives only. Layout: krkrz/krkrz base/XP3Archive.cpp.
namespace ocha::playback::xp3 {
using pack::le64;
using View = span<const u8>;
struct Segment {
    u64 offset;
    u32 size, stored;
    bool compressed;
};

inline u32 adler(View bytes) {
    u32 a = 1, b = 0;
    for (auto byte : bytes) {
        a = (a + byte) % 65521;
        b = (b + a) % 65521;
    }
    return (b << 16) | a;
}
inline bool segment(const string &path, Segment s, u8 *dest) {
    if (!s.compressed)
        return s.stored == s.size &&
               (!s.size || runtime::readFileAt(path.c_str(), s.offset, dest, s.size) == int(s.size));
    if (s.stored < 6 || !s.size) return false;
    Bytes bytes(s.stored);
    if (runtime::readFileAt(path.c_str(), s.offset, bytes.data(), s.stored) != int(s.stored))
        return false;
    if ((bytes[0] & 15) != 8 || (bytes[0] >> 4) > 7 || (bytes[1] & 32) ||
        ((bytes[0] << 8) + bytes[1]) % 31) return false;
    unsigned long out = s.size, in = s.stored - 6;
    return puff(dest, &out, bytes.data() + 2, &in) == 0 && out == s.size && in == s.stored - 6 &&
           adler({dest, s.size}) == runtime::be(bytes.data() + s.stored - 4);
}

inline bool chunk(View &rest, string_view &tag, View &payload) {
    if (rest.size() < 12) return false;
    auto size = le64(rest.data() + 4);
    if (size > rest.size() - 12) return false;
    tag = string_view(reinterpret_cast<const char *>(rest.data()), 4);
    payload = rest.subspan(12, size);
    rest = rest.subspan(12 + size);
    return true;
}

inline bool member(Resources &arc, const string &path, u64 length, View block) {
    View info, parts, check;
    while (!block.empty()) {
        string_view type;
        View data;
        if (!chunk(block, type, data)) return false;
        if (type == "info") info = data;
        if (type == "segm") parts = data;
        if (type == "adlr") check = data;
    }
    if (info.size() < 22 || parts.size() % 28 || parts.size() / 28 > 4096) return false;
    const auto *h = info.data();
    if (le(h)) return true; // Skip protected and unknown file flags.
    u64 size = le64(h + 4), stored = le64(h + 12);
    if (!size || size > (128u << 20) || stored > (160u << 20)) return true;
    size_t chars = le16(h + 20);
    if (!chars || chars > 1024 || 2 * chars > info.size() - 22) return false;
    auto name = resourceName(fromUtf16(h + 22, 2 * chars));
    if (!safeRel(name)) return false;
    vector<Segment> pieces;
    u64 total = 0, packed = 0;
    for (; !parts.empty(); parts = parts.subspan(28)) {
        const auto *p = parts.data();
        u32 flags = le(p);
        u64 offset = le64(p + 4), raw = le64(p + 12), len = le64(p + 20);
        if (flags > 1 || offset > length || len > length - offset || raw > size - total ||
            len > stored - packed || (flags == 0 && raw != len)) return false;
        total += raw;
        packed += len;
        pieces.push_back({offset, u32(raw), u32(len), flags == 1});
    }
    if (total != size || packed != stored || (!check.empty() && check.size() != 4)) return false;
    const bool verify = !check.empty();
    const u32 expected = verify ? le(check.data()) : 0;
    Entry file{path, 0, u32(size)};
    file.unpack = [path, pieces = std::move(pieces), size, verify, expected] {
        Bytes out(size);
        size_t at = 0;
        for (auto piece : pieces) {
            if (!segment(path, piece, out.data() + at)) return Bytes{};
            at += piece.size;
        }
        if (verify && adler(out) != expected) return Bytes{};
        return out;
    };
    arc.put(std::move(name), std::move(file));
    return true;
}

inline bool mount(Resources &arc, const string &path) {
    const auto length = fileSize(path);
    auto read = [&](u64 offset, u8 *buf, u32 n) {
        return offset <= length && n <= length - offset &&
               runtime::readFileAt(path.c_str(), offset, buf, n) == int(n);
    };
    u8 head[19];
    if (!read(0, head, 19) || memcmp(head, "XP3\015\012 \012\032\213g\001", 11)) return false;
    u64 index = le64(head + 11);
    set<u64> seen;
    u64 budget = 32u << 20;
    for (;;) {
        if (seen.size() >= 32 || !seen.insert(index).second || !read(index, head, 9)) return false;
        u8 flags = head[0];
        if (flags & 0x7e) return false;
        u64 stored = le64(head + 1), size = stored;
        index += 9;
        if (flags & 1) {
            if (!read(index, head, 8)) return false;
            size = le64(head);
            index += 8;
        }
        if (size > budget || stored > (40u << 20) || stored > length - index) return false;
        budget -= size;
        Bytes data(size);
        if (!segment(path, {index, u32(size), u32(stored), bool(flags & 1)}, data.data())) return false;
        arc.fingerprint ^= runtime::fnv1a(data.data(), data.size());
        View rest(data);
        while (!rest.empty()) {
            if (arc.files.size() >= 100000) return false;
            string_view tag;
            View payload;
            if (!chunk(rest, tag, payload)) return false;
            if (tag == "File" && !member(arc, path, length, payload)) return false;
        }
        if (!(flags & 128)) return true;
        if (!read(index + stored, head, 8)) return false;
        index = le64(head);
    }
}
} // namespace ocha::playback::xp3

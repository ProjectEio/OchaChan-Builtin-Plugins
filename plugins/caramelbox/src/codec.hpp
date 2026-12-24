#pragma once
#include "package.hpp"
#include "runtime/bitmap.hpp"
#include "runtime/image.hpp"
#include <span>
#include <memory>
#include <charconv>

namespace caramel {
using namespace std;
using namespace ocha::playback;
using ocha::pack::be32;
using ocha::runtime::Bitmap;
using Span = span<const u8>;
inline u32 big24(const u8 *p) { return u32(p[0]) << 16 | u32(p[1]) << 8 | p[2]; }

struct Cursor {
    Span bytes;
    size_t at = 0;
    size_t left() const { return bytes.size() - at; }
    const u8 *take(size_t n) {
        if (n > left())
            return nullptr;
        auto p = bytes.data() + at;
        at += n;
        return p;
    }
    bool word(u32 &v) {
        auto q = take(4);
        if (!q)
            return false;
        v = le(q);
        return true;
    }
    bool stringZ(string &s, size_t cap = 256) {
        auto p = bytes.data() + at;
        auto end = static_cast<const u8 *>(memchr(p, 0, min(left(), cap + 1)));
        if (!end)
            return false;
        s = utf8(string_view((const char *)p, size_t(end - p)));
        at += size_t(end - p) + 1;
        return s.find("\xef\xbf\xbd") == string::npos;
    }
};
// tZ and LZE record layout per the CaramelBox format descriptions in GARbro.
// Overlap is intentional for both codecs. Copying one byte at a time also
// permits the reference to end in the portion currently being expanded.
inline bool repeat(Bytes &out, size_t end, size_t back, size_t length) {
    if (!back || back > out.size() || !length || length > end - out.size())
        return false;
    while (length--) {
        u8 next = out[out.size() - back];
        out.push_back(next);
    }
    return true;
}
inline bool tzBlock(Span in, Bytes &out, size_t end) {
    Cursor c{in};
    while (c.left()) {
        unsigned token = *c.take(1);
        if (!token)
            return out.size() == end;
        if (token < 128) {
            if (token > end - out.size() || token > c.left())
                return false;
            auto p = c.take(token);
            out.insert(out.end(), p, p + token);
            continue;
        }
        unsigned more = token >= 224 ? 2u : token >= 192 ? 1u : 0u;
        if (more > c.left())
            return false;
        unsigned code = token & (more ? 31u : 63u);
        for (unsigned i = 0; i < more; ++i)
            code = (code << 8) | *c.take(1);
        unsigned bits = more == 2 ? 6u : 2u + more;
        if (!repeat(out, end, 1 + (code >> bits), 2 + more + (code & ((1u << bits) - 1))))
            return false;
    }
    return out.size() == end;
}
// Each block stores the initial state for the format's 16-bit word filter.
// It applies equally to stored (St) and compressed (Zt) blocks.
inline bool unpackTZ(Span in, Bytes &out, u32 limit, size_t directoryPrefix = 0) {
    if (in.size() < 14 || memcmp(in.data(), "tZ", 2))
        return false;
    u32 total = le(in.data() + 2);
    if (!total || total > limit)
        return false;
    out.clear();
    out.reserve(total);
    Cursor reader{in, 6};
    Bytes block;
    while (out.size() < total) {
        auto h = reader.take(8);
        if (!h)
            return false;
        unsigned n = le16(h + 2), length = le16(h + 4), state = le16(h + 6);
        if (!n || !length || length > total - out.size() || n > reader.left())
            return false;
        auto start = reader.take(n);
        block.assign(start, start + n);
        for (size_t i = 0; i + 1 < n; i += 2) {
            state = state * 0x1465d9u + 0xfb5u;
            auto value = le16(&block[i]) - (state >> 16);
            block[i] = u8(value);
            block[i + 1] = u8(value >> 8);
        }
        if (h[0] == 'S' && h[1] == 't') {
            if (n != length)
                return false;
            out.insert(out.end(), block.begin(), block.end());
        } else if (h[0] == 'Z' && h[1] == 't') {
            if (!tzBlock(block, out, out.size() + length))
                return false;
        } else
            return false;
    }
    // Some writers count the archive header in the directory length.
    return reader.left() == 0 || reader.left() == directoryPrefix;
}

struct BitReader {
    Cursor &stream;
    u32 data = 0;
    int count = 0;
    bool bits(int n, u32 &value) {
        while (count < n) {
            auto p = stream.take(2);
            if (!p)
                return false;
            data = (data << 16) | (u32(p[0]) << 8) | p[1];
            count += 16;
        }
        count -= n;
        value = (data >> count) & ((1u << n) - 1);
        return true;
    }
    bool natural(u32 &value) {
        int zeroes = 0;
        while (zeroes < 16) {
            u32 bit;
            if (!bits(1, bit))
                return false;
            if (bit)
                break;
            ++zeroes;
        }
        if (!bits(zeroes, value))
            return false;
        value |= 1u << zeroes;
        return true;
    }
};
inline bool unpackLZ(Span in, Bytes &out, u32 limit) {
    if (in.size() < 10 || memcmp(in.data(), "lz", 2))
        return false;
    auto total = be32(in.data() + 2);
    if (!total || total > limit)
        return false;
    out.clear();
    out.reserve(total);
    Cursor c{in, 6};
    while (out.size() < total) {
        auto h = c.take(4);
        if (!h || memcmp(h, "ze", 2))
            return false;
        size_t n = u32(h[2]) * 256 + h[3];
        if (!n || n > total - out.size())
            return false;
        auto end = out.size() + n;
        BitReader reader{c};
        while (out.size() < end) {
            u32 len;
            if (!reader.natural(len) || len - 1 > end - out.size())
                return false;
            for (u32 i = 1; i < len; i++) {
                u32 byte;
                if (!reader.bits(8, byte))
                    return false;
                out.push_back(u8(byte));
            }
            if (out.size() == end)
                break;
            u32 distance;
            if (!reader.natural(distance) || !reader.natural(len) ||
                !repeat(out, end, distance, len))
                return false;
        }
    }
    return c.left() == 0;
}
} // namespace caramel

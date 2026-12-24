#pragma once
#include "package.hpp"
#include "runtime/resources.hpp"

namespace supernekox {
using namespace ocha::playback;

// Two independent encodings are used. A Gpc7 slot uses byte tokens with a
// 13-bit history distance. SNX units may additionally carry the 16-bit length
// pair and MSB-first LZ stream used by standalone START_UP.SNX.
inline bool unpackSlot(const Bytes &bytes, size_t expected, Bytes &result) {
    if (!expected || expected > (32u << 20) || bytes.empty())
        return false;
    Bytes out;
    out.reserve(expected);
    size_t cursor = 0;
    auto get = [&](unsigned n, size_t &value) {
        if (n > bytes.size() - cursor)
            return false;
        value = 0;
        while (n--)
            value = (value << 8) | bytes[cursor++];
        return true;
    };
    while (cursor < bytes.size() && out.size() < expected) {
        unsigned t = bytes[cursor++];
        size_t n = 0;
        if (t < 32) {
            if (t < 29)
                n = t + 1;
            else {
                if (!get(t == 29 ? 1 : t == 30 ? 2 : 4, n))
                    return false;
                if (t != 31)
                    n += t == 29 ? 30 : 286;
            }
            if (!n || n > bytes.size() - cursor || n > expected - out.size())
                return false;
            out.insert(out.end(), bytes.begin() + cursor, bytes.begin() + cursor + n);
            cursor += n;
            continue;
        }
        size_t distance = 0;
        if (t < 64) {
            distance = 1 + ((t >> 2) & 7);
            n = t & 3;
        } else {
            if (cursor == bytes.size())
                return false;
            distance = 1 + ((t & 31) << 8) + bytes[cursor++];
            if (t >= 128)
                n = (t >> 5) & 3;
            else {
                if (!get(t < 96 ? 1 : 4, n))
                    return false;
                if (t < 96)
                    n += 4;
            }
        }
        if (distance > out.size() || n + 3 > expected - out.size())
            return false;
        for (size_t j = 0; j < n + 3; ++j)
            out.push_back(out[out.size() - distance]);
    }
    if (cursor != bytes.size() || out.size() != expected)
        return false;
    result = std::move(out);
    return true;
}
inline bool unpackSnx(const Bytes &input, Bytes &result) {
    if (input.size() < 5 || input.size() - 4 > UINT16_MAX ||
        le16(input.data() + 2) != input.size() - 4)
        return false;
    size_t length = le16(input.data()), cursor = 4;
    if (!length)
        return false;
    Bytes data;
    data.reserve(length);
    while (data.size() < length) {
        if (cursor >= input.size())
            return false;
        unsigned flags = input[cursor++];
        for (unsigned bit = 128; bit && data.size() < length; bit >>= 1) {
            if (cursor >= input.size())
                return false;
            unsigned first = input[cursor++];
            if (!(flags & bit)) {
                data.push_back(u8(first));
                continue;
            }
            if (cursor >= input.size())
                return false;
            size_t distance = 1 + (first >> 4) + (size_t(input[cursor++]) << 4);
            size_t count = 3 + (first & 15);
            // The encoder rounds a final one/two-byte match to its minimum run.
            if (distance > data.size() || count > length - data.size() + 2)
                return false;
            while (count-- && data.size() < length)
                data.push_back(data[data.size() - distance]);
        }
    }
    if (cursor != input.size() && (cursor + 1 != input.size() || input[cursor] != 0))
        return false;
    result = std::move(data);
    return true;
}
inline bool readUnit(Bytes data, Bytes &result) {
    if (data.size() >= 4 && data.size() < 65536 && le16(data.data() + 2) == data.size() - 4)
        return unpackSnx(data, result);
    if (data.empty())
        return false;
    result = std::move(data);
    return true;
}
inline bool readMember(const ocha::pack::MountedPack &pack, size_t index, Bytes &result,
                     size_t limit = 32u << 20) {
    if (index >= pack.entries.size())
        return false;
    const auto &e = pack.entries[index];
    u8 h[8];
    if (e.offset < 8 || e.offset > UINT32_MAX || e.size > 32u << 20 ||
        ocha::runtime::readFileAt(pack.path.c_str(), e.offset - 8, h, sizeof h) != sizeof h)
        return false;
    size_t compressed = le(h), expanded = le(h + 4);
    if (!expanded || expanded > limit || (compressed ? compressed : expanded) != e.size)
        return false;
    Bytes raw = Entry{pack.path, u32(e.offset), u32(e.size)}.read();
    if (raw.size() != e.size)
        return false;
    if (compressed && !unpackSlot(raw, expanded, raw))
        return false;
    result=std::move(raw);
    return true;
}
inline bool readSlot(const ocha::pack::MountedPack &pack, size_t index, Bytes &result,
                     size_t limit = 32u << 20) {
    Bytes raw,decoded;
    if (!readMember(pack,index,raw,limit) || !readUnit(std::move(raw), decoded) || decoded.size() > limit)
        return false;
    result = std::move(decoded);
    return true;
}
} // namespace supernekox

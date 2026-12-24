#pragma once
#include "script.hpp"

namespace lambda_cls {
// A CLS_FILENAME member contains an offset table, not audio. Only resolve
// the saved relative path against the imported directory's own file list.
inline bool fileReference(Slice b, string &relative, string *symbol = nullptr) {
    if (b.size() < 96 || b.size() > 65536 || memcmp(b.data(), "CLS_FILENAME\0\0\0", 16) ||
        le(b.data() + 16) != 3 || le(b.data() + 20) != 32 || le(b.data() + 24) != 80 ||
        le(b.data() + 28) != b.size())
        return false;
    array<string, 3> fields;
    size_t next = 80;
    for (size_t i = 0; i < fields.size(); ++i) {
        auto p = b.data() + 32 + i * 16;
        auto offset = le(p), n = le(p + 4);
        if (offset != next || !n || n > 1024 || le(p + 8) || le(p + 12) || offset >= b.size() ||
            n >= b.size() - offset)
            return false;
        next = (offset + size_t(n) + 16) & ~size_t(15);
        if (next > b.size() || b[offset + n] || memchr(b.data() + offset, 0, n))
            return false;
        fields[i] = field(b.subspan(offset, next - offset), true);
        if (fields[i].empty())
            return false;
    }
    if (next != b.size() || !keyName(fields[1]) || fields[2] != "%F")
        return false;
    auto path = lower(fields[0]);
    replace(path.begin(), path.end(), '\\', '/');
    if (!ocha_valid_path(path.c_str()) || (!path.ends_with(".ogg") && !path.ends_with(".wav")))
        return false;
    if (symbol)
        *symbol = lower(fields[1]);
    relative = std::move(path);
    return true;
}

inline bool wave16(Slice b) {
    if (b.size() < 44 || memcmp(b.data(), "RIFF", 4) || le(b.data() + 4) != b.size() - 8 ||
        memcmp(b.data() + 8, "WAVE", 4))
        return false;
    unsigned stride = 0;
    bool payload = false;
    for (size_t at = 12; at < b.size();) {
        if (b.size() - at < 8)
            return false;
        auto tag = b.data() + at;
        auto n = le(tag + 4);
        at += 8;
        if (n > b.size() - at || (n & 1) > b.size() - at - n)
            return false;
        auto p = b.data() + at;
        if (!memcmp(tag, "fmt ", 4)) {
            if (stride || n < 16 || le16(p) != 1 || le16(p + 14) != 16)
                return false;
            auto rate = le(p + 4);
            stride = le16(p + 2) * 2;
            if ((stride != 2 && stride != 4) || rate < 8000 || rate > 192000 ||
                le16(p + 12) != stride || le(p + 8) != rate * stride)
                return false;
        } else if (!memcmp(tag, "data", 4)) {
            if (!stride || !n || n % stride || payload)
                return false;
            payload = true;
        }
        at += n + (n & 1);
    }
    return payload;
}

// A packed RIFF may occupy a fixed 64 KiB sound slot. The unused tail
// is outside the RIFF object, and may contain nonzero bytes. Pass only
// the declared object to the mixer after checking its complete chunk list.
inline u32 waveExtent(Slice bytes, bool packed) {
    if (bytes.size() < 44 || memcmp(bytes.data(), "RIFF", 4))
        return 0;
    u64 end = u64(le(bytes.data() + 4)) + 8;
    if (end > bytes.size() || (end != bytes.size() && (!packed || bytes.size() != 65536)))
        return 0;
    return wave16(bytes.first(size_t(end))) ? u32(end) : 0;
}

inline bool vorbisStream(Slice b) {
    if (b.size() < 58)
        return false;
    u32 serial = 0, seq = 0;
    bool end = false, partial = false;
    for (size_t at = 0; at < b.size();) {
        auto p = b.data() + at;
        auto left = b.size() - at;
        if (end || left < 27 || memcmp(p, "OggS", 4) || p[4] || (p[5] & ~7u) ||
            bool(p[5] & 1) != partial || bool(p[5] & 2) != (at == 0))
            return false;
        if (!at)
            serial = le(p + 14);
        if (serial != le(p + 14) || seq++ != le(p + 18))
            return false;
        unsigned count = p[26];
        if (left < 27 + count)
            return false;
        unsigned length = 0;
        for (unsigned i = 0; i < count; i++)
            length += p[27 + i];
        if (left - 27 - count < length)
            return false;
        if (!at) {
            auto id = p + 27 + count;
            if (length < 30 || p[27] != 30 || memcmp(id, "\x01vorbis", 7) || le(id + 7) ||
                !id[11] || id[11] > 2 || le(id + 12) < 8000 || le(id + 12) > 192000)
                return false;
        }
        if (count)
            partial = p[26 + count] == 255;
        end = p[5] & 4;
        at += 27 + count + length;
    }
    return end && !partial;
}
} // namespace lambda_cls

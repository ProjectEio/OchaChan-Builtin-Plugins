#pragma once
#include "runtime/ms_adpcm.hpp"

namespace activesoft {
using namespace ocha::playback;

inline Bytes expandWave(const Bytes &in) {
    if (in.size() < 44 || memcmp(in.data(), "RIFF", 4) || memcmp(in.data() + 8, "WAVE", 4) ||
        le(in.data() + 4) != in.size() - 8)
        return {};
    const u8 *format = nullptr, *data = nullptr;
    u32 frames = 0, bytes = 0, size = 0;
    for (size_t i = 12; i + 8 <= in.size();) {
        auto p = in.data() + i;
        auto n = le(p + 4);
        if (n > in.size() - i - 8)
            return {};
        if (!memcmp(p, "fmt ", 4)) {
            if (format || n < 16)
                return {};
            format = p + 8;
            size = n;
        } else if (!memcmp(p, "data", 4)) {
            if (data || !n)
                return {};
            data = p + 8;
            bytes = n;
        } else if (!memcmp(p, "fact", 4) && n >= 4)
            frames = le(p + 8);
        i += 8 + n + (n & 1);
    }
    if (data && format && le16(format) == 1 && le16(format + 14) == 16)
        return in;
    if (!data || !format || size < 26 || le16(format) != 2 || le16(format + 14) != 4)
        return {};
    const unsigned channels = le16(format + 2), rate = le(format + 4), block = le16(format + 12);
    const unsigned count = le16(format + 20);
    if (!channels || channels > 2 || rate < 8000 || rate > 192000 || !count || count > 256 ||
        size < 22 + 4 * count || le16(format + 16) < 4 + 4 * count ||
        le16(format + 16) > size - 18 || block < 7 * channels ||
        le16(format + 18) != 2 * block / channels - 12)
        return {};
    return decodeMsAdpcm(data, bytes, channels, rate, block, frames, count, [&](unsigned i) {
        auto p = format + 22 + 4 * i;
        return pair{int16_t(le16(p)), int16_t(le16(p + 2))};
    });
}

inline void bindWave(Entry &entry) {
    if (entry.unpack)
        return;
    array<u8, 22> header{};
    if (entry.size < header.size() ||
        ocha::runtime::readFileAt(entry.path.c_str(), entry.offset, header.data(), header.size()) !=
            int(header.size()))
        return;
    if (!memcmp(header.data(), "RIFF", 4) && !memcmp(header.data() + 8, "WAVE", 4) &&
        (memcmp(header.data() + 12, "fmt ", 4) || le16(header.data() + 20) == 2)) {
        entry.unpack = [source = entry]() { return expandWave(source.read()); };
    }
}
} // namespace activesoft

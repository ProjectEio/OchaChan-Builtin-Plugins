#pragma once
#include "runtime/io.hpp"
#include <algorithm>
#include <string>
#include <vector>

extern "C" {
#include "puff/puff.h"
}

namespace system4 {
using namespace ocha::runtime;
using std::string;
using Bytes = std::vector<u8>;

inline Bytes read(const string &file, unsigned limit) {
    FILE *f = openBinary(file.c_str(), "rb");
    if (!f)
        return {};
    const u64 size = seekOffset(f, 0, SEEK_END) ? tellOffset(f) : 0;
    Bytes data;
    if (size && size <= limit && seekOffset(f, 0, SEEK_SET)) {
        data.resize(size);
        if (fread(data.data(), 1, size, f) != size)
            data.clear();
    }
    fclose(f);
    return data;
}

inline u32 adler(const Bytes &bytes) {
    u32 a = 1, b = 0;
    for (size_t i = 0; i < bytes.size();) {
        const size_t end = std::min(i + 5552, bytes.size());
        while (i < end) {
            a += bytes[i++];
            b += a;
        }
        a %= 65521;
        b %= 65521;
    }
    return b << 16 | a;
}

// Verify the AI2 envelope before handing the original path to xsystem4. The
// engine reads the remaining sections, links HLLs and runs MAIN itself.
inline u32 version(const string &file) {
    constexpr unsigned limit = 128u << 20;
    Bytes data = read(file, limit);
    if (data.size() < 24)
        return 0;
    if (!memcmp(data.data(), "AI2\0", 4)) {
        auto *z = data.data() + 16;
        unsigned long packed = le(data.data() + 12);
        unsigned long raw = le(data.data() + 8);
        if (packed != data.size() - 16 || packed < 8 || raw > limit || raw < 24 ||
            (z[0] & 15) != 8 || (z[0] >> 4) > 7 || (z[1] & 32) ||
            (256u * z[0] + z[1]) % 31)
            return 0;
        Bytes out(raw);
        unsigned long in = packed - 6;
        if (puff(out.data(), &raw, z + 2, &in) || raw != out.size() || in != packed - 6 ||
            adler(out) != be(z + packed - 4))
            return 0;
        data.swap(out);
    }
    if (memcmp(data.data(), "VERS", 4))
        return 0;
    const u32 v = le(data.data() + 4);
    size_t offset = !memcmp(data.data() + 8, "KEYC", 4) ? 16 : 8;
    if (v < 1 || v > 14 || memcmp(data.data() + offset, "CODE", 4))
        return 0;
    const u32 count = le(data.data() + offset + 4);
    if (!count || count > data.size() - offset - 8 || data.size() - offset - 8 - count < 8 ||
        memcmp(data.data() + offset + 8 + count, "FUNC", 4))
        return 0;
    return v;
}
} // namespace system4

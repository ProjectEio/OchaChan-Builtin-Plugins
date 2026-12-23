#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
extern "C" {
#include "puff/puff.h"
}

// Single shared RFC 1950 zlib stream decoder backed by unmodified Mark Adler puff.
namespace ocha::codec {

inline bool inflateZlib(const uint8_t *src, size_t srcLen, std::vector<uint8_t> &out,
                        size_t expectedSize = 0, size_t maxBytes = (32u << 20),
                        bool verifyStream = false) {
    out.clear();
    if (!src || srcLen < 6)
        return false;
    // RFC 1950 header check: deflate method (8), window <= 32K, no preset dict, FCHECK % 31 == 0.
    if ((src[0] & 15u) != 8u || (src[0] >> 4) > 7u || (src[1] & 32u) ||
        ((unsigned(src[0]) << 8) + src[1]) % 31u)
        return false;
    unsigned long rawLen = static_cast<unsigned long>(expectedSize);
    unsigned long inLen = static_cast<unsigned long>(srcLen - 6);
    if (!expectedSize) {
        if (puff(nullptr, &rawLen, src + 2, &inLen) != 0 || !rawLen || rawLen > maxBytes)
            return false;
        inLen = static_cast<unsigned long>(srcLen - 6);
    } else if (expectedSize > maxBytes) {
        return false;
    }
    out.resize(rawLen);
    if (puff(out.data(), &rawLen, src + 2, &inLen) != 0) {
        out.clear();
        return false;
    }
    if (expectedSize && rawLen != expectedSize) {
        out.clear();
        return false;
    }
    out.resize(rawLen);
    if (verifyStream) {
        // A container with a counted RFC 1950 member must consume exactly its
        // declared extent and carry the Adler-32 of the uncompressed bytes.
        uint32_t a = 1, b = 0;
        for (auto byte : out) {
            a = (a + byte) % 65521;
            b = (b + a) % 65521;
        }
        const auto *tail = src + srcLen - 4;
        if (inLen != srcLen - 6 || tail[0] != b >> 8 || tail[1] != (b & 255) ||
            tail[2] != a >> 8 || tail[3] != (a & 255)) {
            out.clear();
            return false;
        }
    }
    return true;
}

inline bool inflateZlib(const std::vector<uint8_t> &comp, std::vector<uint8_t> &out,
                        size_t expectedSize = 0, size_t maxBytes = (32u << 20)) {
    return inflateZlib(comp.data(), comp.size(), out, expectedSize, maxBytes);
}

} // namespace ocha::codec

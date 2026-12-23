#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

// Compact FIPS 180-4 SHA-1 used by Artemis Engine PFS (pf4/pf5/pf8/pf9)
// to derive the 20-byte XOR stream key from the archive index bytes
// (verified against morkt/GARbro ArcFormats/Artemis/ArcPFS.cs).
namespace ocha::playback::artemis {

inline std::array<uint8_t, 20> sha1(const uint8_t *data, size_t len) {
    auto rotl = [](uint32_t v, unsigned n) -> uint32_t { return (v << n) | (v >> (32 - n)); };
    uint32_t h0 = 0x67452301u, h1 = 0xEFCDAB89u, h2 = 0x98BADCFEu, h3 = 0x10325476u,
             h4 = 0xC3D2E1F0u;
    size_t padded = ((len + 9 + 63) / 64) * 64;
    auto processBlock = [&](const uint8_t *b) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = (uint32_t(b[i * 4]) << 24) | (uint32_t(b[i * 4 + 1]) << 16) |
                   (uint32_t(b[i * 4 + 2]) << 8) | uint32_t(b[i * 4 + 3]);
        for (int i = 16; i < 80; ++i)
            w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h0, b_ = h1, c = h2, d = h3, e = h4;
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) {
                f = (b_ & c) | ((~b_) & d);
                k = 0x5A827999u;
            } else if (i < 40) {
                f = b_ ^ c ^ d;
                k = 0x6ED9EBA1u;
            } else if (i < 60) {
                f = (b_ & c) | (b_ & d) | (c & d);
                k = 0x8F1BBCDCu;
            } else {
                f = b_ ^ c ^ d;
                k = 0xCA62C1D6u;
            }
            uint32_t tmp = rotl(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = rotl(b_, 30);
            b_ = a;
            a = tmp;
        }
        h0 += a;
        h1 += b_;
        h2 += c;
        h3 += d;
        h4 += e;
    };
    size_t off = 0;
    while (off + 64 <= len) {
        processBlock(data + off);
        off += 64;
    }
    uint8_t tail[128]{};
    size_t rem = len - off;
    if (rem)
        memcpy(tail, data + off, rem);
    tail[rem] = 0x80;
    size_t totalTail = (rem + 9 <= 64) ? 64 : 128;
    uint64_t bits = uint64_t(len) * 8ull;
    for (int i = 0; i < 8; ++i)
        tail[totalTail - 1 - i] = uint8_t(bits >> (8 * i));
    processBlock(tail);
    if (totalTail == 128)
        processBlock(tail + 64);
    (void)padded;
    std::array<uint8_t, 20> out{};
    uint32_t hs[5] = {h0, h1, h2, h3, h4};
    for (int i = 0; i < 5; ++i) {
        out[i * 4] = uint8_t(hs[i] >> 24);
        out[i * 4 + 1] = uint8_t(hs[i] >> 16);
        out[i * 4 + 2] = uint8_t(hs[i] >> 8);
        out[i * 4 + 3] = uint8_t(hs[i]);
    }
    return out;
}

} // namespace ocha::playback::artemis

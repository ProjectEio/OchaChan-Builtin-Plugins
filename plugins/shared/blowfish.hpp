#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

// Standard Schneier Blowfish ECB block cipher (zero external dependencies).
// Initial P-array and S-boxes generated from exact fractional digits of pi.
namespace ocha::crypto {

#include "blowfish_pi.inc"

class Blowfish {
    uint32_t P_[18];
    uint32_t S_[4][256];

    static uint32_t rdBE(const uint8_t *p) {
        return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
    }
    static void wrBE(uint8_t *p, uint32_t v) {
        p[0] = uint8_t(v >> 24);
        p[1] = uint8_t(v >> 16);
        p[2] = uint8_t(v >> 8);
        p[3] = uint8_t(v);
    }
    static uint32_t rdLE(const uint8_t *p) {
        return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
               (uint32_t(p[3]) << 24);
    }
    static void wrLE(uint8_t *p, uint32_t v) {
        p[0] = uint8_t(v);
        p[1] = uint8_t(v >> 8);
        p[2] = uint8_t(v >> 16);
        p[3] = uint8_t(v >> 24);
    }

    uint32_t F(uint32_t x) const {
        return ((S_[0][x >> 24] + S_[1][(x >> 16) & 0xFFu]) ^ S_[2][(x >> 8) & 0xFFu]) +
               S_[3][x & 0xFFu];
    }

  public:
    explicit Blowfish(const uint8_t *key, size_t keyLen) {
        memcpy(P_, kBlowfishInitP, sizeof(P_));
        memcpy(S_, kBlowfishInitS, sizeof(S_));
        if (!key || !keyLen)
            return;
        size_t j = 0;
        for (int i = 0; i < 18; ++i) {
            uint32_t data = 0;
            for (int k = 0; k < 4; ++k) {
                data = (data << 8) | key[j];
                if (++j >= keyLen)
                    j = 0;
            }
            P_[i] ^= data;
        }
        uint32_t l = 0, r = 0;
        for (int i = 0; i < 18; i += 2) {
            encryptBlock(l, r);
            P_[i] = l;
            P_[i + 1] = r;
        }
        for (int s = 0; s < 4; ++s) {
            for (int i = 0; i < 256; i += 2) {
                encryptBlock(l, r);
                S_[s][i] = l;
                S_[s][i + 1] = r;
            }
        }
    }

    void encryptBlock(uint32_t &xl, uint32_t &xr) const {
        uint32_t l = xl, r = xr;
        for (int i = 0; i < 16; ++i) {
            l ^= P_[i];
            r ^= F(l);
            uint32_t t = l;
            l = r;
            r = t;
        }
        uint32_t t = l;
        l = r;
        r = t;
        r ^= P_[16];
        l ^= P_[17];
        xl = l;
        xr = r;
    }

    void decryptBlock(uint32_t &xl, uint32_t &xr) const {
        uint32_t l = xl, r = xr;
        for (int i = 17; i > 1; --i) {
            l ^= P_[i];
            r ^= F(l);
            uint32_t t = l;
            l = r;
            r = t;
        }
        uint32_t t = l;
        l = r;
        r = t;
        r ^= P_[1];
        l ^= P_[0];
        xl = l;
        xr = r;
    }

    void decryptBE(uint8_t *buf, size_t len) const {
        for (size_t i = 0; i + 8 <= len; i += 8) {
            uint32_t l = rdBE(buf + i), r = rdBE(buf + i + 4);
            decryptBlock(l, r);
            wrBE(buf + i, l);
            wrBE(buf + i + 4, r);
        }
    }

    void decryptLE(uint8_t *buf, size_t len) const {
        for (size_t i = 0; i + 8 <= len; i += 8) {
            uint32_t l = rdLE(buf + i), r = rdLE(buf + i + 4);
            decryptBlock(l, r);
            wrLE(buf + i, l);
            wrLE(buf + i + 4, r);
        }
    }

    void encryptLE(uint8_t *buf, size_t len) const {
        for (size_t i = 0; i + 8 <= len; i += 8) {
            uint32_t l = rdLE(buf + i), r = rdLE(buf + i + 4);
            encryptBlock(l, r);
            wrLE(buf + i, l);
            wrLE(buf + i + 4, r);
        }
    }
};

} // namespace ocha::crypto

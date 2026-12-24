#pragma once
#include <algorithm>
#include <string>
namespace pixel_fixture {
inline std::string solid(unsigned w, unsigned h, unsigned r, unsigned g, unsigned b) {
    using namespace std;
    auto le32 = [](unsigned n) {
        return string{char(n), char(n >> 8), char(n >> 16), char(n >> 24)};
    };
    auto be = [&](unsigned x) {
        auto s = le32(x);
        reverse(s.begin(), s.end());
        return s;
    };
    auto chunk = [&](const string &type, const string &data) {
        auto payload = type + data;
        unsigned crc = ~0u;
        for (unsigned char v : payload) {
            crc ^= v;
            for (int k = 0; k < 8; k++)
                crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320 : 0);
        }
        return be(unsigned(data.size())) + payload + be(~crc);
    };
    string bytes;
    for (unsigned y = 0; y < h; y++) {
        bytes += char(0);
        for (unsigned x = 0; x < w; x++)
            bytes += string{char(r), char(g), char(b)};
    }
    unsigned a = 1, c = 0, n = unsigned(bytes.size());
    for (unsigned char v : bytes) {
        a = (a + v) % 65521;
        c = (c + a) % 65521;
    }
    auto z = "\x78\x01\x01"s + le32(n | (~n << 16)) + bytes + be(c << 16 | a);
    return "\x89PNG\r\n\x1a\n"s + chunk("IHDR", be(w) + be(h) + "\x08\x02\0\0\0"s) +
           chunk("IDAT", z) + chunk("IEND", {});
}
} // namespace pixel_fixture

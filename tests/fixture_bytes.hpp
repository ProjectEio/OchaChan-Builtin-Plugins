#pragma once
inline string little(unsigned n) {
    return string{char(n), char(n >> 8), char(n >> 16), char(n >> 24)};
}
inline string storedZlib(const string &bytes) {
    unsigned a = 1, b = 0, n = unsigned(bytes.size());
    for (unsigned char c : bytes) {
        a = (a + c) % 65521;
        b = (b + a) % 65521;
    }
    auto sum = little(b << 16 | a);
    reverse(sum.begin(), sum.end());
    return "\x78\x01\x01"s + little(n | ((~n) << 16)) + bytes + sum;
}
inline string wave() {
    return "RIFF"s + little(100) + "WAVEfmt " + little(16) + little(0x10001) + little(8000) +
           little(16000) + little(0x100002) + "data" + little(64) + string(64, 0);
}

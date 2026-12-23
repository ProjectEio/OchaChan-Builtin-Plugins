#pragma once
#include <ocha_util.h>

namespace ocha::runtime {

using u8 = unsigned char;
using u32 = unsigned int;
using u64 = unsigned long long;
using i32 = int;

constexpr u32 le(const u8 *b) noexcept {
    return u32(b[0]) | (u32(b[1]) << 8) | (u32(b[2]) << 16) | (u32(b[3]) << 24);
}
constexpr u32 be(const u8 *b) noexcept {
    return u32(b[3]) | (u32(b[2]) << 8) | (u32(b[1]) << 16) | (u32(b[0]) << 24);
}
constexpr u32 le16(const u8 *b) noexcept {
    return u32(b[0]) | (u32(b[1]) << 8);
}
constexpr u32 aligned4(u32 n) noexcept {
    return (n + 3u) & ~3u;
}
inline float real(const u8 *bytes) noexcept {
    union {
        u32 u;
        float f;
    } v{};
    v.u = le(bytes);
    return v.f;
}
constexpr char lowerChar(char ch) noexcept {
    return (ch >= 'A' && ch <= 'Z') ? char(ch + 32) : ch;
}
constexpr u32 fnv1a(const u8 *p, u32 size) noexcept {
    u32 n = 2166136261u;
    while (size--)
        n = (n ^ *p++) * 16777619u;
    return n;
}
inline u32 keyHash(const char *s) noexcept {
    return (s && *s) ? fnv1a(reinterpret_cast<const u8 *>(s), ocha_len(s)) : 0u;
}
inline bool equalBytes(const u8 *p, const char *s, u32 n) noexcept {
    if (ocha_len(s) != n)
        return false;
    for (u32 i = 0; i < n; ++i)
        if (p[i] != static_cast<u8>(s[i]))
            return false;
    return true;
}
inline int parseInt(const char *s) noexcept {
    if (!s)
        return 0;
    const bool neg = *s == '-';
    if (neg)
        ++s;
    int n = 0;
    while (*s >= '0' && *s <= '9' && n < 100000)
        n = n * 10 + (*s++ - '0');
    return neg ? -n : n;
}
inline char *formatUint(u32 value, char *bufEnd) noexcept {
    *--bufEnd = 0;
    do {
        *--bufEnd = static_cast<char>('0' + (value % 10u));
        value /= 10u;
    } while (value);
    return bufEnd;
}

} // namespace ocha::runtime

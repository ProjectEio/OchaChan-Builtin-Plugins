#ifndef OCHA_UTIL_H
#define OCHA_UTIL_H
#include <ocha.h>

static inline unsigned ocha_len(const char *s) {
    unsigned n = 0;
    if (s)
        while (s[n])
            ++n;
    return n;
}
static inline int ocha_equal(const char *a, const char *b) {
    if (!a || !b)
        return 0;
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}
static inline int ocha_suffix(const char *path, const char *end) {
    if (!path || !end) return 0;
    unsigned a = ocha_len(path), b = ocha_len(end);
    if (a < b)
        return 0;
    path += a - b;
    while (*end) {
        char ch = *path++;
        if (ch >= 'A' && ch <= 'Z')
            ch += 32;
        if (ch != *end++)
            return 0;
    }
    return 1;
}
#endif

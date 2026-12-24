#ifndef OCHA_DETECTOR_H
#define OCHA_DETECTOR_H

#include "abi.h"
#include <string.h>

#ifdef __cplusplus
#define OCHA_INLINE static constexpr
#else
#define OCHA_INLINE static inline
#endif

typedef enum OchaCondition {
    OCHA_SIGNATURE, OCHA_CONTAINS, OCHA_COMPANION, OCHA_MIN_SIZE,
    OCHA_TAIL, OCHA_SOURCE, OCHA_PREVIEW
} OchaCondition;

typedef struct OchaStrategy {
    OchaCondition kind;
    const char *text;
    unsigned value;
} OchaStrategy;

OCHA_INLINE OchaStrategy ocha_prefix(const char *bytes, unsigned length) {
    OchaStrategy s = {OCHA_SIGNATURE, bytes, length};
    return s;
}
#ifdef __cplusplus
struct OchaSignature : OchaStrategy {};
template <size_t N>
constexpr OchaSignature ocha_signature(const char (&literal)[N]) {
    static_assert(N > 1 && N <= OCHA_MAX_PREFIX + 1);
    return {ocha_prefix(literal, N - 1)};
}
#else
#define ocha_signature(literal) ocha_prefix("" literal, sizeof(literal) - 1)
#endif
OCHA_INLINE OchaStrategy ocha_contains(const char *text) {
    OchaStrategy s = {OCHA_CONTAINS, text, 0};
    return s;
}
OCHA_INLINE OchaStrategy ocha_companion(const char *path) {
    OchaStrategy s = {OCHA_COMPANION, path, 0};
    return s;
}
OCHA_INLINE OchaStrategy ocha_min_size(unsigned bytes) {
    OchaStrategy s = {OCHA_MIN_SIZE, NULL, bytes};
    return s;
}
OCHA_INLINE OchaStrategy ocha_tail(unsigned bytes) {
    OchaStrategy s = {OCHA_TAIL, NULL, bytes};
    return s;
}
OCHA_INLINE OchaStrategy ocha_source(void) {
    OchaStrategy s = {OCHA_SOURCE, NULL, 0};
    return s;
}
OCHA_INLINE OchaStrategy ocha_preview_as(const char *filename) {
    OchaStrategy s = {OCHA_PREVIEW, filename, 0};
    return s;
}
OCHA_INLINE OchaStrategy ocha_preview(void) {
    OchaStrategy s = {OCHA_PREVIEW, NULL, 0};
    return s;
}

OCHA_INLINE OchaDetector ocha_build_detector(const char *path, const char *tag,
                                             const OchaStrategy *options, size_t count) {
    OchaDetector d = {path, tag, NULL, NULL, NULL, NULL, 0, 16, 0, 0, OCHA_NATIVE, NULL, NULL};
    unsigned seen = 0;
    for (size_t i = 0; i < count; ++i) {
        OchaStrategy s = options[i];
        if ((unsigned)s.kind > OCHA_PREVIEW || (seen & (1u << s.kind)) ||
            ((s.kind == OCHA_SIGNATURE || s.kind == OCHA_CONTAINS || s.kind == OCHA_COMPANION) &&
             !s.text) || (s.kind == OCHA_TAIL && !s.value)) {
            d.path = NULL;
            return d;
        }
        seen |= 1u << s.kind;
        switch (s.kind) {
        case OCHA_SIGNATURE: d.prefix = s.text; d.length = s.value; break;
        case OCHA_CONTAINS: d.contains = s.text; break;
        case OCHA_COMPANION: d.companion = s.text; break;
        case OCHA_MIN_SIZE: d.minimum = s.value; break;
        case OCHA_TAIL: d.tail = s.value; break;
        case OCHA_SOURCE: d.source = 1; break;
        case OCHA_PREVIEW:
            if (s.text) { d.preview = s.text; break; }
            d.preview = path;
            for (const char *p = path; p && *p; ++p)
                if (*p == '/') d.preview = p + 1;
            break;
        }
    }
    return d;
}
#undef OCHA_INLINE

#ifdef __cplusplus
#include <type_traits>
constexpr OchaDetector ocha_web_page(const char *marker, const char *asset = "",
                                     const char *second = "", OchaPageKind page = OCHA_HTML) {
    return {".html", "HTML5", nullptr, marker, nullptr, nullptr, 0, 40, 0, 0, unsigned(page), second, asset};
}

template <class... Options>
    requires ((std::is_same_v<Options, OchaStrategy> || std::is_same_v<Options, OchaSignature>) && ...)
constexpr OchaDetector ocha_create_detector(const char *path, const char *tag, Options... options) {
    if constexpr (sizeof...(options) == 0) {
        return ocha_build_detector(path, tag, nullptr, 0);
    } else {
        const OchaStrategy list[] = {options...};
        return ocha_build_detector(path, tag, list, sizeof...(options));
    }
}
// A printable signature (no embedded NUL) can serve as its own format label.
template <class... Options>
    requires ((std::is_same_v<Options, OchaStrategy> || std::is_same_v<Options, OchaSignature>) && ...)
constexpr OchaDetector ocha_create_detector(const char *path, OchaSignature signature, Options... options) {
    return ocha_create_detector(path, signature.text, signature, options...);
}
#else
#define ocha_create_detector(path, tag, ...)                                                        \
    ocha_build_detector(path, tag, (const OchaStrategy[]){__VA_ARGS__},                            \
                        sizeof((const OchaStrategy[]){__VA_ARGS__}) / sizeof(OchaStrategy))
#endif

static inline int ocha_valid_path_n(const char *path, size_t length) {
    if (!path || !length || length > 1024) return 0;
    size_t start = 0;
    for (size_t i = 0; i <= length; ++i) {
        if (i == length || path[i] == '/') {
            const size_t n = i - start;
            if (!n || (n == 1 && path[start] == '.') ||
                (n == 2 && path[start] == '.' && path[start + 1] == '.')) return 0;
            start = i + 1;
        } else if (path[i] == '\\' || path[i] == ':' || (unsigned char)path[i] < 32) {
            return 0;
        }
    }
    return 1;
}

static inline int ocha_valid_path(const char *path) {
    return path && ocha_valid_path_n(path, strlen(path));
}

static inline int ocha_valid_detector(const OchaDetector *d) {
    if (!d || !ocha_valid_path(d->path) || !d->tag || !*d->tag || !d->minimum ||
        d->length > OCHA_MAX_PREFIX || d->length > d->minimum || (!!d->prefix != !!d->length) ||
        d->tail > OCHA_MAX_PREFIX || d->tail > d->minimum || (d->tail && d->length > d->tail) ||
        d->source > 1 || d->page > OCHA_HTML_PARSE) return 0;
    if (d->contains && (!*d->contains || strlen(d->contains) > (d->tail ? d->tail : 16384)))
        return 0;
    if (d->companion && !ocha_valid_path(d->companion)) return 0;
    if (d->preview && (!ocha_valid_path(d->preview) || strchr(d->preview, '/') ||
                       strlen(d->preview) > OCHA_MAX_FILENAME || d->tail)) return 0;
    if (d->page)
        return !strcmp(d->path, ".html") && d->contains && !d->tail && !d->prefix &&
               !d->companion && (!d->asset || !*d->asset || ocha_valid_path(d->asset));
    return !d->asset && !d->second;
}
#endif

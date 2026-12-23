#pragma once
#include <stdint.h>

// The decoder retains the frame data until the next call.
struct OchaMediaFrame {
    const uint32_t *rgba;
    unsigned width, height;
    const int16_t *samples;
    unsigned count;
    double time;
};

#ifdef _WIN32
#define OCHA_MEDIA_EXPORT extern "C" __declspec(dllexport)
#else
#define OCHA_MEDIA_EXPORT extern "C" __attribute__((visibility("default")))
#endif

OCHA_MEDIA_EXPORT void *ocha_media_open(const char *path, const char *format);
OCHA_MEDIA_EXPORT int ocha_media_next(void *, OchaMediaFrame *);
OCHA_MEDIA_EXPORT void ocha_media_close(void *);

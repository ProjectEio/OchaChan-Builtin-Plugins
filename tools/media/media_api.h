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
// Select one stream on a newly opened decoder. Return the original set of
// available streams, or zero if the requested track cannot be decoded.
enum { OCHA_MEDIA_VIDEO = 1, OCHA_MEDIA_AUDIO = 2 };
OCHA_MEDIA_EXPORT unsigned ocha_media_select(void *p, unsigned stream);
OCHA_MEDIA_EXPORT int ocha_media_next(void *, OchaMediaFrame *);
OCHA_MEDIA_EXPORT void ocha_media_close(void *);

#pragma once
#include "media_api.h"

// Optional Bink 2 interface. The original RGBA entry point remains available.
// For video, frame.time/width/height describe an 8-bit, full-range YUV420
// image, optionally with a full-resolution alpha plane. Strides are in bytes.
// The last two returned pictures stay valid across audio packets so a player
// can stop at its first future picture and upload only the one currently due.
struct OchaBinkPlanes {
    const uint8_t *data[4];
    int stride[4];
};
OCHA_MEDIA_EXPORT int ocha_bink_next(void *, OchaMediaFrame *, OchaBinkPlanes *);

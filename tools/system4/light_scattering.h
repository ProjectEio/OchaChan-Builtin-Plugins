#ifndef OCHA_LIGHT_SCATTERING_H
#define OCHA_LIGHT_SCATTERING_H

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

struct ls_settings {
    int type;
    float near_distance, far_distance, fog_color[3];
    float beta_r, beta_m, g, distance;
    float direction[3], light[3], sun[3];
};

// LS0 version 0 stores a fog selector and 18 little-endian floats.
// Decode the entire record before replacing the current scene's settings.
static inline bool ls_decode(const uint8_t *bytes, size_t size, struct ls_settings *out)
{
    if (!bytes || !out || size != 84 || memcmp(bytes, "LS0\0\0\0\0\0", 8) ||
        bytes[8] > 2 || bytes[9] || bytes[10] || bytes[11])
        return false;

    float v[18];
    for (int i = 0; i < 18; ++i) {
        const uint8_t *p = bytes + 12 + i * 4;
        uint32_t bits = p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
        memcpy(&v[i], &bits, sizeof(bits));
        if (!isfinite(v[i]))
            return false;
    }
    if (bytes[8] == 2 && (v[5] < 0 || v[6] < 0 || fabsf(v[7]) > 1 || v[8] <= 0))
        return false;

    *out = (struct ls_settings) {
        .type = bytes[8], .near_distance = v[0], .far_distance = v[1],
        .fog_color = {v[2], v[3], v[4]},
        .beta_r = v[5], .beta_m = v[6], .g = v[7], .distance = v[8],
        .direction = {v[9], v[10], v[11]},
        .light = {v[12], v[13], v[14]}, .sun = {v[15], v[16], v[17]},
    };
    return true;
}

#endif

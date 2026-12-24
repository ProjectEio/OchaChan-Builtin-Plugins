#ifndef OCHA_VORBIS_CODEBOOKS_H
#define OCHA_VORBIS_CODEBOOKS_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t id;
    uint32_t size;
    const uint8_t *data;
} vcb_info_t;

#endif

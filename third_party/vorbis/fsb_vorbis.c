/* Ocha built-in FSB5 Vorbis decoder library (libvorbis.so / vorbis.dll).
   Loaded through Ocha's unified mmap ELF64 loader (host->lib_open(ctx, "vorbis")).
   Wraps FSB5 stripped Vorbis packets with the FMOD codebook setup header into a
   standard Ogg Vorbis stream in memory and decodes via stb_vorbis. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"
#include "vorbis_codebooks_fsb.h"

#if defined(_WIN32)
#define OCHA_VORBIS_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) || defined(__clang__)
#define OCHA_VORBIS_EXPORT __attribute__((visibility("default")))
#else
#define OCHA_VORBIS_EXPORT
#endif

static uint32_t ogg_crc32_table[256];
static int ogg_crc32_ready = 0;

static void init_ogg_crc(void) {
    if (ogg_crc32_ready)
        return;
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t r = i << 24;
        for (int j = 0; j < 8; ++j) {
            if (r & 0x80000000u)
                r = (r << 1) ^ 0x04c11db7u;
            else
                r <<= 1;
        }
        ogg_crc32_table[i] = r;
    }
    ogg_crc32_ready = 1;
}

static uint32_t ogg_crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0;
    for (size_t i = 0; i < len; ++i)
        crc = (crc << 8) ^ ogg_crc32_table[((crc >> 24) ^ data[i]) & 0xffu];
    return crc;
}

typedef struct {
    uint8_t *data;
    size_t len;
    size_t cap;
} ByteBuf;

static int buf_reserve(ByteBuf *b, size_t extra) {
    if (extra > SIZE_MAX - b->len)
        return 0;
    size_t need = b->len + extra;
    if (need <= b->cap)
        return 1;
    size_t cap = b->cap ? b->cap : 65536u;
    while (cap < need) {
        if (cap > SIZE_MAX / 2u) {
            cap = need;
            break;
        }
        cap *= 2u;
    }
    uint8_t *p = (uint8_t *)realloc(b->data, cap);
    if (!p)
        return 0;
    b->data = p;
    b->cap = cap;
    return 1;
}

static int buf_append(ByteBuf *b, const void *src, size_t n) {
    if (!buf_reserve(b, n))
        return 0;
    if (n)
        memcpy(b->data + b->len, src, n);
    b->len += n;
    return 1;
}

static void write_u32le(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xffu);
    dst[1] = (uint8_t)((v >> 8) & 0xffu);
    dst[2] = (uint8_t)((v >> 16) & 0xffu);
    dst[3] = (uint8_t)((v >> 24) & 0xffu);
}

static void write_u64le(uint8_t *dst, uint64_t v) {
    write_u32le(dst, (uint32_t)(v & 0xffffffffu));
    write_u32le(dst + 4, (uint32_t)(v >> 32));
}

static uint16_t read_u16le(const uint8_t *src) {
    return (uint16_t)src[0] | ((uint16_t)src[1] << 8);
}

static int write_ogg_page(ByteBuf *out, uint8_t header_type, uint64_t granule, uint32_t seq,
                          const uint8_t *packet, size_t packet_len) {
    /* Split packet into Ogg lacing segments (max 255 bytes each; 255 means continued). */
    size_t nsegs = (packet_len / 255u) + 1u;
    if (nsegs > 255u) {
        /* Emit packet across multiple Ogg pages when > 65025 bytes. */
        size_t pos = 0;
        uint8_t first = header_type;
        while (pos < packet_len) {
            size_t chunk = packet_len - pos;
            int more = 0;
            if (chunk > 255u * 255u) {
                chunk = 255u * 255u;
                more = 1;
            }
            if (!write_ogg_page(out, first, more ? ~0ull : granule, seq++, packet + pos, chunk))
                return 0;
            pos += chunk;
            first = (uint8_t)((header_type & ~0x02u) | 0x01u);
        }
        return 1;
    }

    size_t page_start = out->len;
    uint8_t header[27 + 255];
    memset(header, 0, sizeof(header));
    header[0] = 'O';
    header[1] = 'g';
    header[2] = 'g';
    header[3] = 'S';
    header[4] = 0; /* version */
    header[5] = header_type;
    write_u64le(header + 6, granule);
    write_u32le(header + 14, 1u); /* serial */
    write_u32le(header + 18, seq);
    header[26] = (uint8_t)nsegs;
    size_t rem = packet_len;
    for (size_t i = 0; i < nsegs; ++i) {
        if (rem >= 255u) {
            header[27 + i] = 255u;
            rem -= 255u;
        } else {
            header[27 + i] = (uint8_t)rem;
            rem = 0;
        }
    }
    size_t hdr_len = 27u + nsegs;
    if (!buf_append(out, header, hdr_len) || !buf_append(out, packet, packet_len))
        return 0;
    uint32_t crc = ogg_crc32(out->data + page_start, hdr_len + packet_len);
    write_u32le(out->data + page_start + 22, crc);
    return 1;
}

static const vcb_info_t *find_fsb_codebook(uint32_t setup_id) {
    for (int i = 0; i < vcb_list_count; ++i) {
        if (vcb_list[i].id == setup_id)
            return &vcb_list[i];
    }
    return NULL;
}

OCHA_VORBIS_EXPORT int ocha_fsb5_vorbis_decode(const uint8_t *fsbPayload, uint32_t payloadSize,
                                               uint32_t vorbisCrc, uint32_t channels,
                                               uint32_t sampleRate, float **outInterleavedPcm,
                                               uint32_t *outFrames) {
    if (!fsbPayload || payloadSize < 2 || !channels || channels > 2 || !sampleRate ||
        !outInterleavedPcm || !outFrames)
        return -1;
    *outInterleavedPcm = NULL;
    *outFrames = 0;

    const vcb_info_t *cb = find_fsb_codebook(vorbisCrc);
    if (!cb || !cb->data || !cb->size)
        return -2;

    init_ogg_crc();

    ByteBuf ogg;
    memset(&ogg, 0, sizeof(ogg));

    uint32_t seq = 0;
    /* 1. Identification header (FSB5 standard blocksizes: long=2048 (11), short=256 (8)). */
    uint8_t id_pkt[30];
    memset(id_pkt, 0, sizeof(id_pkt));
    id_pkt[0] = 0x01;
    memcpy(id_pkt + 1, "vorbis", 6);
    write_u32le(id_pkt + 7, 0);
    id_pkt[11] = (uint8_t)channels;
    write_u32le(id_pkt + 12, sampleRate);
    id_pkt[28] = 0xb8; /* (11 << 4) | 8 */
    id_pkt[29] = 0x01;
    if (!write_ogg_page(&ogg, 0x02, 0, seq++, id_pkt, sizeof(id_pkt))) {
        free(ogg.data);
        return -3;
    }

    /* 2. Comment header (empty vendor + 0 comments). */
    uint8_t cmt_pkt[16];
    memset(cmt_pkt, 0, sizeof(cmt_pkt));
    cmt_pkt[0] = 0x03;
    memcpy(cmt_pkt + 1, "vorbis", 6);
    cmt_pkt[15] = 0x01;
    if (!write_ogg_page(&ogg, 0x00, 0, seq++, cmt_pkt, sizeof(cmt_pkt))) {
        free(ogg.data);
        return -3;
    }

    /* 3. Setup header from FMOD CRC codebook table. */
    if (!write_ogg_page(&ogg, 0x00, 0, seq++, cb->data, cb->size)) {
        free(ogg.data);
        return -3;
    }

    /* 4. Audio packets: each preceded by a u16le length. 0 / 0xffff marks end/padding. */
    uint32_t pos = 0;
    while (pos + 2 <= payloadSize) {
        uint16_t pkt_len = read_u16le(fsbPayload + pos);
        pos += 2;
        if (pkt_len == 0 || pkt_len == 0xffffu || pkt_len > payloadSize - pos)
            break;
        int is_last = (pos + pkt_len + 2 > payloadSize);
        if (!is_last) {
            uint16_t next_len = read_u16le(fsbPayload + pos + pkt_len);
            if (next_len == 0 || next_len == 0xffffu)
                is_last = 1;
        }
        if (!write_ogg_page(&ogg, is_last ? 0x04 : 0x00, 0, seq++, fsbPayload + pos, pkt_len)) {
            free(ogg.data);
            return -3;
        }
        pos += pkt_len;
    }

    int err = 0;
    stb_vorbis *v = stb_vorbis_open_memory(ogg.data, (int)ogg.len, &err, NULL);
    if (!v) {
        free(ogg.data);
        return -4;
    }

    /* Decode all samples into a growing float32 interleaved buffer. */
    size_t cap_frames = 65536u;
    size_t total_frames = 0;
    float *pcm = (float *)malloc(cap_frames * channels * sizeof(float));
    if (!pcm) {
        stb_vorbis_close(v);
        free(ogg.data);
        return -5;
    }

    for (;;) {
        if (total_frames + 4096u > cap_frames) {
            size_t next_cap = cap_frames * 2u;
            float *np = (float *)realloc(pcm, next_cap * channels * sizeof(float));
            if (!np)
                break;
            pcm = np;
            cap_frames = next_cap;
        }
        int got = stb_vorbis_get_samples_float_interleaved(
            v, (int)channels, pcm + total_frames * channels,
            (int)((cap_frames - total_frames) * channels));
        if (got <= 0)
            break;
        total_frames += (size_t)got;
    }

    stb_vorbis_close(v);
    free(ogg.data);

    if (total_frames == 0) {
        free(pcm);
        return -6;
    }
    *outInterleavedPcm = pcm;
    *outFrames = (uint32_t)total_frames;
    return 0;
}

OCHA_VORBIS_EXPORT void ocha_fsb5_vorbis_free(float *pcm) {
    free(pcm);
}

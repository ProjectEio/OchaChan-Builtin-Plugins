// Standalone ARM64 smoke test for the installed ABI. No commercial files needed.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern uint64_t brotato_ticks_usec(void);
extern void brotato_delay_usec(uint32_t usec);
extern uint8_t brotato_get8(uint8_t *, uint64_t, uint64_t *);
extern uint64_t brotato_read(uint8_t *, uint64_t, uint64_t *, uint8_t *, uint64_t);
extern void brotato_mount_pack(const char *path);
extern const uint8_t *brotato_pack_data(const char *path, uint64_t *size);

int main(int argc, char **argv) {
    assert(argc == 2);
    uint64_t start = brotato_ticks_usec();
    brotato_delay_usec(5000);
    assert(brotato_ticks_usec() - start >= 5000);
    uint8_t data[88] = "GDPC\1\0\0\0\3\0\0\0\7\0\0\0";
    FILE *file = fopen(argv[1], "wbx");
    assert(file && fwrite(data, 1, sizeof(data), file) == sizeof(data) && !fclose(file));
    brotato_mount_pack(argv[1]);
    uint64_t length = 0;
    assert(!brotato_pack_data("another.pck", &length));
    const uint8_t *mapped = brotato_pack_data(argv[1], &length);
    assert(mapped && length == sizeof(data) && !memcmp(mapped, data, length));
    uint8_t dst[8] = {0};
    uint64_t pos = 0;
    assert(brotato_get8(data, 4, &pos) == 'G' && pos == 1);
    assert(brotato_read(data, 4, &pos, dst, 0) == 0 && pos == 1);
    assert(brotato_read(data, 4, &pos, dst, 7) == 3 && pos == 4);
    assert(!memcmp(dst, "DPC\0", 4));
    assert(brotato_get8(data, 4, &pos) == 0 && pos == 5);
    assert(!brotato_read(data, 4, &pos, dst, 8) && pos == 5);
    pos = UINT64_MAX;
    assert(!brotato_get8(data, 4, &pos) && pos == UINT64_MAX);
    assert(!brotato_read(data, 4, &pos, dst, 8));
    assert(brotato_read(data, 4, &pos, NULL, 1) == UINT64_MAX);
    puts("PASS Android timer, mapping, short read, EOF and invalid cursors");
}

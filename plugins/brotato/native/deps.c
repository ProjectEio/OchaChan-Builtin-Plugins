// The public ABI uses plain C scalars and buffers. No Windows object or
// virtual method pointer crosses into the Android engine.
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdatomic.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <android/log.h>
#endif

// The runtime owns one mapping per loaded session. Map it before engine worker
// threads start and keep it valid until the last library handle closes.
static const uint8_t *pack;
static size_t pack_size;
static char pack_path[PATH_MAX];

void brotato_mount_pack(const char *path) {
    if (pack || !path || *path != '/' || strlen(path) >= sizeof(pack_path)) return;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return;
    struct stat info;
    if (!fstat(fd, &info) && S_ISREG(info.st_mode) && info.st_size >= 88) {
        void *addr = mmap(NULL, info.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (addr != MAP_FAILED) {
            if (!memcmp(addr, "GDPC\1\0\0\0\3\0\0\0\7\0\0\0", 16)) {
                pack_size = info.st_size;
                memcpy(pack_path, path, strlen(path) + 1);
                pack = addr;
#ifdef __ANDROID__
                __android_log_print(ANDROID_LOG_INFO, "Brotato", "Mapped %zu bytes read-only", pack_size);
#endif
            } else {
                munmap(addr, info.st_size);
            }
        }
    }
    close(fd);
}

const uint8_t *brotato_pack_data(const char *path, uint64_t *size) {
    if (!pack || !path || !size || strcmp(path, pack_path)) return NULL;
    *size = pack_size;
    return pack;
}

__attribute__((destructor)) static void close_pack(void) {
    if (pack) munmap((void *)pack, pack_size);
}

#ifdef BROTATO_IDA
typedef struct { uint64_t QuadPart; } LARGE_INTEGER;

static void QueryPerformanceCounter(LARGE_INTEGER *out) {
    struct timespec now = {0};
    clock_gettime(CLOCK_MONOTONIC, &now);
    out->QuadPart = (uint64_t)now.tv_sec * 1000000000 + now.tv_nsec;
}

static void Sleep(uint32_t milliseconds) {
    struct timespec wait = {milliseconds / 1000, (milliseconds % 1000) * 1000000};
    while (nanosleep(&wait, &wait) != 0 && errno == EINTR) {}
}

typedef struct {
    uint64_t reserved[2];
    uint8_t *data;
    uint64_t length, pos;
} bt_cursor;

static void bt_copy(void *dst, const void *src, uint64_t count) {
    if (count) memcpy(dst, src, count);
}

#ifdef __ANDROID__
#define bt_error(fn, file, line, msg) __android_log_print(ANDROID_LOG_ERROR, "Brotato", "%s: %s", fn, msg)
#define bt_warn(fn, file, line, msg) __android_log_print(ANDROID_LOG_WARN, "Brotato", "%s: %s", fn, msg)
#else
#define bt_error(fn, file, line, msg) ((void)0)
#define bt_warn(fn, file, line, msg) ((void)0)
#endif

#include "bt_modules.inc"

// Only two slots in the original OS_Windows layout are read by the export.
static uint64_t timer[1606];

__attribute__((constructor)) static void start_clock(void) {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    timer[1604] = now.QuadPart;
    timer[1605] = 1000000000;
}
#else
static uint64_t origin;
static uint64_t now_usec(void) {
    struct timespec now = {0};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000 + now.tv_nsec / 1000;
}

__attribute__((constructor)) static void start_clock(void) {
    origin = now_usec();
}
#endif

uint8_t brotato_get8(uint8_t *data, uint64_t length, uint64_t *pos) {
    if (!data || !pos || *pos == UINT64_MAX) return 0;
#ifdef BROTATO_IDA
    bt_cursor cursor = {.data = data, .length = length, .pos = *pos};
    uint8_t value = bt_get8(&cursor);
    *pos = cursor.pos;
    return value;
#else
    uint64_t index = (*pos)++;
    return index < length ? data[index] : 0;
#endif
}

uint64_t brotato_read(uint8_t *data, uint64_t length, uint64_t *pos, uint8_t *dst, uint64_t count) {
    if (!pos || !data || (!dst && count)) return UINT64_MAX;
    // Reject out-of-range seeks before subtracting the cursor from the length.
    if (*pos >= length || !count) return 0;
#ifdef BROTATO_IDA
    bt_cursor cursor = {.data = data, .length = length, .pos = *pos};
    uint64_t read = bt_read(&cursor, dst, count);
    *pos = cursor.pos;
    return read;
#else
    if (count > length - *pos) count = length - *pos;
    memcpy(dst, data + *pos, count);
    *pos += count;
    return count;
#endif
}

uint64_t brotato_ticks_usec(void) {
#ifdef BROTATO_IDA
#ifdef __ANDROID__
    static atomic_int reported;
    if (!atomic_load_explicit(&reported, memory_order_relaxed) &&
        !atomic_exchange_explicit(&reported, 1, memory_order_relaxed))
        __android_log_print(ANDROID_LOG_INFO, "Brotato", "IDA clock active, RVA 7dc0 / b930");
#endif
    return bt_ticks(timer);
#else
    return now_usec() - origin;
#endif
}

void brotato_delay_usec(uint32_t usec) {
#ifdef BROTATO_IDA
    bt_delay(usec);
#else
    struct timespec wait = {usec / 1000000, (usec % 1000000) * 1000};
    while (nanosleep(&wait, &wait) != 0 && errno == EINTR) {}
#endif
}

// Sequential ZIP extraction for seekable Android documents. Directory validation
// and destination selection stay in Storage. The source descriptor is borrowed.
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

namespace {
constexpr size_t kChunk = 1024 * 1024;
constexpr uint64_t kMaxEntry = 32ull << 30;
using Report = void (*)(int64_t);

bool readAt(int fd, uint8_t *dst, size_t size, uint64_t offset) {
    while (size) {
        const ssize_t n = pread(fd, dst, size, static_cast<off_t>(offset));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        dst += n;
        size -= n;
        offset += n;
    }
    return true;
}

uint16_t word(const uint8_t *p) { return p[0] | (p[1] << 8); }

struct Output {
    int fd;
    uint64_t remaining;
    uint32_t crc = 0;
    Report report;

    bool append(const uint8_t *p, size_t size) {
        crc = crc32(crc, p, static_cast<uInt>(size));
        remaining -= size;
        size_t pending = size;
        while (pending) {
            const ssize_t n = write(fd, p, pending);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            pending -= n;
            p += n;
        }
        if (size && report) report(size);
        return true;
    }
};

int copyEntry(int fd, uint64_t at, uint64_t packed, int method, Output &out) {
    auto input = std::make_unique_for_overwrite<uint8_t[]>(std::min<uint64_t>(packed, kChunk));
    if (method == 0) {
        if (packed != out.remaining) return 3;
        while (packed) {
            const size_t n = std::min<uint64_t>(packed, kChunk);
            if (!readAt(fd, input.get(), n, at)) return 1;
            if (!out.append(input.get(), n)) return 2;
            at += n;
            packed -= n;
        }
        return 0;
    }
    // Leave one byte for inflate to signal an oversized or empty entry.
    const auto capacity = std::min<uint64_t>(kChunk, out.remaining + 1);
    auto decoded = std::make_unique_for_overwrite<uint8_t[]>(capacity);
    z_stream stream{};
    if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) return 3;
    struct End {
        z_stream *s;
        ~End() { inflateEnd(s); }
    } end{&stream};
    for (;;) {
        if (!stream.avail_in && packed) {
            const size_t n = std::min<uint64_t>(packed, kChunk);
            if (!readAt(fd, input.get(), n, at)) return 1;
            stream.next_in = input.get();
            stream.avail_in = n;
            at += n;
            packed -= n;
        }
        stream.next_out = decoded.get();
        stream.avail_out = capacity;
        const int status = inflate(&stream, Z_NO_FLUSH);
        if (status != Z_OK && status != Z_STREAM_END) return 3;
        const size_t n = capacity - stream.avail_out;
        if (n > out.remaining) return 3;
        if (!out.append(decoded.get(), n)) return 2;
        if (status == Z_STREAM_END) return (packed || stream.avail_in) ? 3 : 0;
    }
}
} // namespace

extern "C" __attribute__((visibility("default"))) int
ocha_extract_entry(int fd, int64_t offset, int64_t packed, int64_t unpacked, int method,
                   uint32_t expectedCrc, const char *dest, Report report) {
    struct stat st{};
    if (fd < 0 || !dest || offset < 0 || packed < 0 || unpacked < 0 ||
        static_cast<uint64_t>(unpacked) > kMaxEntry || (method != 0 && method != 8) ||
        fstat(fd, &st) != 0 || st.st_size < 30 || offset > st.st_size - 30)
        return 3;
    std::array<uint8_t, 30> header{};
    if (!readAt(fd, header.data(), header.size(), offset)) return 1;
    const auto *p = header.data();
    if (word(p) != 0x4b50 || word(p+2) != 0x0403 || (word(p+6) & 1) || word(p+8) != method)
        return 3;
    const uint64_t at = static_cast<uint64_t>(offset) + 30u + word(p+26) + word(p+28);
    if (at > static_cast<uint64_t>(st.st_size) || packed > st.st_size - static_cast<int64_t>(at))
        return 3;
    const int target = open(dest, O_CREAT | O_WRONLY | O_CLOEXEC | O_NOFOLLOW | O_EXCL, 0600);
    if (target < 0) return 2;
    Output out{target, static_cast<uint64_t>(unpacked), 0, report};
    int result = 0;
    try {
        result = copyEntry(fd, at, packed, method, out);
    } catch (...) {
        result = 4;
    }
    if (close(target) != 0 && result == 0) result = 2;
    if (!result && (out.remaining || out.crc != expectedCrc)) result = 3;
    if (result) unlink(dest);
    return result;
}

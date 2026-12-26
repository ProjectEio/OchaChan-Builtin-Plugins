#pragma once
#include <atomic>
#include <cerrno>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <mutex>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace fusion64 {

struct ObbFdSlot {
    std::atomic<bool> active{false};
    const uint8_t *data{nullptr};
    size_t size{0};
    std::atomic<int64_t> pos{0};
};

struct ObbMemFile {
    std::atomic<bool> inUse{false};
    const uint8_t *data{nullptr};
    size_t size{0};
    int64_t pos{0};
    int realFd{-1};
    bool eof{false};
    bool err{false};
};

// Zero-syscall mmap-backed file I/O interceptor for libunity.so's read-only .obb reads.
// Eliminates hundreds of thousands of lseek64/read/fseeko/fread kernel transitions during
// Unity's synchronous Resources.Load sweep in GameAPP.Awake.
struct ObbMmapHook {
    static constexpr size_t kMaxFds = 4096;
    static constexpr size_t kMaxFiles = 64;
    using FdSlot = ObbFdSlot;
    using MemFile = ObbMemFile;

    static inline std::mutex mapMu;
    static inline std::string mappedPath;
    static inline const uint8_t *mappedData = nullptr;
    static inline size_t mappedSize = 0;

    static inline FdSlot fdSlots[kMaxFds]{};
    static inline MemFile memPool[kMaxFiles]{};

    // Original libc function pointers
    using OpenFn = int (*)(const char *, int, ...);
    using CloseFn = int (*)(int);
    using ReadFn = ssize_t (*)(int, void *, size_t);
    using PreadFn = ssize_t (*)(int, void *, size_t, off_t);
    using LseekFn = off_t (*)(int, off_t, int);
    using Lseek64Fn = off64_t (*)(int, off64_t, int);
    using FopenFn = FILE *(*)(const char *, const char *);
    using FdopenFn = FILE *(*)(int, const char *);
    using FcloseFn = int (*)(FILE *);
    using FreadFn = size_t (*)(void *, size_t, size_t, FILE *);
    using FseekoFn = int (*)(FILE *, off_t, int);
    using FtelloFn = off_t (*)(FILE *);
    using FseekFn = int (*)(FILE *, long, int);
    using FtellFn = long (*)(FILE *);
    using FeofFn = int (*)(FILE *);
    using FerrorFn = int (*)(FILE *);
    using FilenoFn = int (*)(FILE *);
    using SetvbufFn = int (*)(FILE *, char *, int, size_t);
    using SetbufFn = void (*)(FILE *, char *);
    using ClearerrFn = void (*)(FILE *);
    using FflushFn = int (*)(FILE *);
    using FgetsFn = char *(*)(char *, int, FILE *);

    static inline OpenFn origOpen = nullptr;
    static inline CloseFn origClose = nullptr;
    static inline ReadFn origRead = nullptr;
    static inline PreadFn origPread = nullptr;
    static inline LseekFn origLseek = nullptr;
    static inline Lseek64Fn origLseek64 = nullptr;
    static inline FopenFn origFopen = nullptr;
    static inline FdopenFn origFdopen = nullptr;
    static inline FcloseFn origFclose = nullptr;
    static inline FreadFn origFread = nullptr;
    static inline FseekoFn origFseeko = nullptr;
    static inline FtelloFn origFtello = nullptr;
    static inline FseekFn origFseek = nullptr;
    static inline FtellFn origFtell = nullptr;
    static inline FeofFn origFeof = nullptr;
    static inline FerrorFn origFerror = nullptr;
    static inline FilenoFn origFileno = nullptr;
    static inline SetvbufFn origSetvbuf = nullptr;
    static inline SetbufFn origSetbuf = nullptr;
    static inline ClearerrFn origClearerr = nullptr;
    static inline FflushFn origFflush = nullptr;
    static inline FgetsFn origFgets = nullptr;

    static bool isObbPath(const char *path) {
        if (!path) return false;
        const size_t n = std::strlen(path);
        return n > 4 && std::memcmp(path + n - 4, ".obb", 4) == 0;
    }

    static bool ensureMapped(const char *path, int fd, const uint8_t *&outData, size_t &outSize) {
        std::lock_guard<std::mutex> g(mapMu);
        if (mappedData && mappedPath == path) {
            outData = mappedData;
            outSize = mappedSize;
            return true;
        }
        struct stat st{};
        if (fstat(fd, &st) != 0 || st.st_size <= 0) return false;
        const size_t sz = static_cast<size_t>(st.st_size);
        void *p = mmap(nullptr, sz, PROT_READ, MAP_SHARED, fd, 0);
        if (p == MAP_FAILED) return false;
#ifdef MADV_HUGEPAGE
        madvise(p, sz, MADV_HUGEPAGE);
#endif
        mappedPath = path;
        mappedData = static_cast<const uint8_t *>(p);
        mappedSize = sz;
        outData = mappedData;
        outSize = mappedSize;
        return true;
    }

    static __attribute__((always_inline)) inline MemFile *asMemFile(FILE *fp) {
        const auto addr = reinterpret_cast<uintptr_t>(fp);
        const auto base = reinterpret_cast<uintptr_t>(memPool);
        if (__builtin_expect(addr >= base && addr < base + sizeof(memPool), 0)) {
            return reinterpret_cast<MemFile *>(fp);
        }
        return nullptr;
    }

    static MemFile *allocMemFile(const uint8_t *data, size_t size, int64_t pos, int realFd) {
        for (size_t i = 0; i < kMaxFiles; ++i) {
            bool expected = false;
            if (memPool[i].inUse.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                memPool[i].data = data;
                memPool[i].size = size;
                memPool[i].pos = pos;
                memPool[i].realFd = realFd;
                memPool[i].eof = false;
                memPool[i].err = false;
                return &memPool[i];
            }
        }
        return nullptr;
    }

    static int hookOpen(const char *path, int flags, ...) {
        mode_t mode = 0;
        if (flags & (O_CREAT | O_TMPFILE)) {
            va_list ap;
            va_start(ap, flags);
            mode = static_cast<mode_t>(va_arg(ap, int));
            va_end(ap);
        }
        int fd = (flags & (O_CREAT | O_TMPFILE)) ? origOpen(path, flags, mode) : origOpen(path, flags);
        if (fd >= 0 && static_cast<size_t>(fd) < kMaxFds &&
            (flags & O_ACCMODE) == O_RDONLY && isObbPath(path)) {
            const uint8_t *data = nullptr;
            size_t size = 0;
            if (ensureMapped(path, fd, data, size)) {
                auto &s = fdSlots[fd];
                s.data = data;
                s.size = size;
                s.pos.store(0, std::memory_order_relaxed);
                s.active.store(true, std::memory_order_release);
            }
        }
        return fd;
    }

    static int hookClose(int fd) {
        if (fd >= 0 && static_cast<size_t>(fd) < kMaxFds) {
            fdSlots[fd].active.store(false, std::memory_order_release);
        }
        return origClose(fd);
    }

    static ssize_t hookRead(int fd, void *buf, size_t count) {
        if (__builtin_expect(fd >= 0 && static_cast<size_t>(fd) < kMaxFds &&
                             fdSlots[fd].active.load(std::memory_order_acquire), 0)) {
            auto &s = fdSlots[fd];
            int64_t p = s.pos.load(std::memory_order_relaxed);
            if (p < 0 || static_cast<size_t>(p) >= s.size) return 0;
            const size_t avail = s.size - static_cast<size_t>(p);
            const size_t n = count < avail ? count : avail;
            if (n > 0) {
                std::memcpy(buf, s.data + p, n);
                s.pos.store(p + static_cast<int64_t>(n), std::memory_order_relaxed);
            }
            return static_cast<ssize_t>(n);
        }
        return origRead(fd, buf, count);
    }

    static ssize_t hookPread(int fd, void *buf, size_t count, off_t offset) {
        if (__builtin_expect(fd >= 0 && static_cast<size_t>(fd) < kMaxFds &&
                             fdSlots[fd].active.load(std::memory_order_acquire), 0)) {
            auto &s = fdSlots[fd];
            if (offset < 0) { errno = EINVAL; return -1; }
            if (static_cast<size_t>(offset) >= s.size) return 0;
            const size_t avail = s.size - static_cast<size_t>(offset);
            const size_t n = count < avail ? count : avail;
            if (n > 0) std::memcpy(buf, s.data + offset, n);
            return static_cast<ssize_t>(n);
        }
        return origPread(fd, buf, count, offset);
    }

    static off64_t hookLseek64(int fd, off64_t offset, int whence) {
        if (__builtin_expect(fd >= 0 && static_cast<size_t>(fd) < kMaxFds &&
                             fdSlots[fd].active.load(std::memory_order_acquire), 0)) {
            auto &s = fdSlots[fd];
            int64_t next = 0;
            if (whence == SEEK_SET) next = offset;
            else if (whence == SEEK_CUR) next = s.pos.load(std::memory_order_relaxed) + offset;
            else if (whence == SEEK_END) next = static_cast<int64_t>(s.size) + offset;
            else { errno = EINVAL; return -1; }
            if (next < 0) { errno = EINVAL; return -1; }
            s.pos.store(next, std::memory_order_relaxed);
            return static_cast<off64_t>(next);
        }
        return origLseek64(fd, offset, whence);
    }

    static off_t hookLseek(int fd, off_t offset, int whence) {
        return static_cast<off_t>(hookLseek64(fd, static_cast<off64_t>(offset), whence));
    }

    static FILE *hookFopen(const char *path, const char *mode) {
        if (isObbPath(path) && mode && mode[0] == 'r' && !std::strchr(mode, '+')) {
            int fd = origOpen(path, O_RDONLY | O_CLOEXEC);
            if (fd >= 0) {
                const uint8_t *data = nullptr;
                size_t size = 0;
                if (ensureMapped(path, fd, data, size)) {
                    if (static_cast<size_t>(fd) < kMaxFds) {
                        auto &s = fdSlots[fd];
                        s.data = data;
                        s.size = size;
                        s.pos.store(0, std::memory_order_relaxed);
                        s.active.store(true, std::memory_order_release);
                    }
                    if (auto *mf = allocMemFile(data, size, 0, fd)) {
                        return reinterpret_cast<FILE *>(mf);
                    }
                }
                origClose(fd);
            }
        }
        return origFopen(path, mode);
    }

    static FILE *hookFdopen(int fd, const char *mode) {
        if (fd >= 0 && static_cast<size_t>(fd) < kMaxFds &&
            fdSlots[fd].active.load(std::memory_order_acquire) &&
            mode && mode[0] == 'r' && !std::strchr(mode, '+')) {
            auto &s = fdSlots[fd];
            if (auto *mf = allocMemFile(s.data, s.size, s.pos.load(std::memory_order_relaxed), fd)) {
                return reinterpret_cast<FILE *>(mf);
            }
        }
        return origFdopen(fd, mode);
    }

    static int hookFclose(FILE *fp) {
        if (auto *mf = asMemFile(fp)) {
            int fd = mf->realFd;
            mf->realFd = -1;
            mf->inUse.store(false, std::memory_order_release);
            if (fd >= 0) hookClose(fd);
            return 0;
        }
        return origFclose(fp);
    }

    static size_t hookFread(void *ptr, size_t size, size_t nmemb, FILE *fp) {
        if (auto *mf = asMemFile(fp)) {
            if (!size || !nmemb) return 0;
            if (mf->pos < 0 || static_cast<size_t>(mf->pos) >= mf->size) {
                mf->eof = true;
                return 0;
            }
            const size_t avail = mf->size - static_cast<size_t>(mf->pos);
            const size_t want = size * nmemb;
            const size_t bytes = want <= avail ? want : (avail / size) * size;
            if (bytes > 0) {
                std::memcpy(ptr, mf->data + mf->pos, bytes);
                mf->pos += static_cast<int64_t>(bytes);
            }
            if (bytes < want) mf->eof = true;
            return bytes / size;
        }
        return origFread(ptr, size, nmemb, fp);
    }

    static int hookFseeko(FILE *fp, off_t offset, int whence) {
        if (auto *mf = asMemFile(fp)) {
            int64_t next = 0;
            if (whence == SEEK_SET) next = offset;
            else if (whence == SEEK_CUR) next = mf->pos + offset;
            else if (whence == SEEK_END) next = static_cast<int64_t>(mf->size) + offset;
            else { errno = EINVAL; return -1; }
            if (next < 0) { errno = EINVAL; return -1; }
            mf->pos = next;
            mf->eof = false;
            return 0;
        }
        return origFseeko(fp, offset, whence);
    }

    static int hookFseek(FILE *fp, long offset, int whence) {
        if (auto *mf = asMemFile(fp)) {
            return hookFseeko(fp, static_cast<off_t>(offset), whence);
        }
        return origFseek(fp, offset, whence);
    }

    static off_t hookFtello(FILE *fp) {
        if (auto *mf = asMemFile(fp)) return static_cast<off_t>(mf->pos);
        return origFtello(fp);
    }

    static long hookFtell(FILE *fp) {
        if (auto *mf = asMemFile(fp)) return static_cast<long>(mf->pos);
        return origFtell(fp);
    }

    static int hookFeof(FILE *fp) {
        if (auto *mf = asMemFile(fp)) return mf->eof ? 1 : 0;
        return origFeof(fp);
    }

    static int hookFerror(FILE *fp) {
        if (auto *mf = asMemFile(fp)) return mf->err ? 1 : 0;
        return origFerror(fp);
    }

    static int hookFileno(FILE *fp) {
        if (auto *mf = asMemFile(fp)) return mf->realFd;
        return origFileno(fp);
    }

    static int hookSetvbuf(FILE *fp, char *buf, int mode, size_t size) {
        if (asMemFile(fp)) return 0;
        return origSetvbuf(fp, buf, mode, size);
    }

    static void hookSetbuf(FILE *fp, char *buf) {
        if (asMemFile(fp)) return;
        origSetbuf(fp, buf);
    }

    static void hookClearerr(FILE *fp) {
        if (auto *mf = asMemFile(fp)) { mf->eof = false; mf->err = false; return; }
        origClearerr(fp);
    }

    static int hookFflush(FILE *fp) {
        if (fp && asMemFile(fp)) return 0;
        return origFflush(fp);
    }

    static char *hookFgets(char *s, int n, FILE *fp) {
        if (auto *mf = asMemFile(fp)) {
            if (n <= 0) return nullptr;
            if (mf->pos < 0 || static_cast<size_t>(mf->pos) >= mf->size) { mf->eof = true; return nullptr; }
            int i = 0;
            while (i < n - 1 && static_cast<size_t>(mf->pos) < mf->size) {
                char c = static_cast<char>(mf->data[mf->pos++]);
                s[i++] = c;
                if (c == '\n') break;
            }
            s[i] = '\0';
            return i > 0 ? s : nullptr;
        }
        return origFgets(s, n, fp);
    }

    static int install(uintptr_t unityBase) {
        if (!unityBase) return 0;

        // Pinned libunity.so GOT offsets (BuildId bd91b6ea47dd25af9c7a684f8dd3dc8d0df996f8).
        // Verify each slot matches dlsym(RTLD_DEFAULT, name) before patching!
        struct Slot {
            uintptr_t off;
            const char *sym;
            void **origOut;
            void *hook;
        };
        Slot table[] = {
            {0x017ebb80, "open",    reinterpret_cast<void **>(&origOpen),    reinterpret_cast<void *>(hookOpen)},
            {0x017ebb08, "close",   reinterpret_cast<void **>(&origClose),   reinterpret_cast<void *>(hookClose)},
            {0x017ebb28, "read",    reinterpret_cast<void **>(&origRead),    reinterpret_cast<void *>(hookRead)},
            {0x017ec5e8, "pread",   reinterpret_cast<void **>(&origPread),   reinterpret_cast<void *>(hookPread)},
            {0x017ebfc0, "lseek",   reinterpret_cast<void **>(&origLseek),   reinterpret_cast<void *>(hookLseek)},
            {0x017ebc18, "lseek64", reinterpret_cast<void **>(&origLseek64), reinterpret_cast<void *>(hookLseek64)},
            {0x017ebbc8, "fopen",   reinterpret_cast<void **>(&origFopen),   reinterpret_cast<void *>(hookFopen)},
            {0x017ec6b0, "fdopen",  reinterpret_cast<void **>(&origFdopen),  reinterpret_cast<void *>(hookFdopen)},
            {0x017ebbd0, "fclose",  reinterpret_cast<void **>(&origFclose),  reinterpret_cast<void *>(hookFclose)},
            {0x017ebd10, "fread",   reinterpret_cast<void **>(&origFread),   reinterpret_cast<void *>(hookFread)},
            {0x017eb2c0, "fread",   reinterpret_cast<void **>(&origFread),   reinterpret_cast<void *>(hookFread)},
            {0x017ebcf0, "fseeko",  reinterpret_cast<void **>(&origFseeko),  reinterpret_cast<void *>(hookFseeko)},
            {0x017ebcf8, "ftello",  reinterpret_cast<void **>(&origFtello),  reinterpret_cast<void *>(hookFtello)},
            {0x017ebda8, "fseek",   reinterpret_cast<void **>(&origFseek),   reinterpret_cast<void *>(hookFseek)},
            {0x017ebda0, "ftell",   reinterpret_cast<void **>(&origFtell),   reinterpret_cast<void *>(hookFtell)},
            {0x017ec670, "feof",     reinterpret_cast<void **>(&origFeof),     reinterpret_cast<void *>(hookFeof)},
            {0x017ec2e0, "ferror",   reinterpret_cast<void **>(&origFerror),   reinterpret_cast<void *>(hookFerror)},
            {0x017ec6a8, "fileno",   reinterpret_cast<void **>(&origFileno),   reinterpret_cast<void *>(hookFileno)},
            {0x017ebd40, "setvbuf",  reinterpret_cast<void **>(&origSetvbuf),  reinterpret_cast<void *>(hookSetvbuf)},
            {0x017ec3d0, "setbuf",   reinterpret_cast<void **>(&origSetbuf),   reinterpret_cast<void *>(hookSetbuf)},
            {0x017ec2e8, "clearerr", reinterpret_cast<void **>(&origClearerr), reinterpret_cast<void *>(hookClearerr)},
            {0x017ebd08, "fflush",   reinterpret_cast<void **>(&origFflush),   reinterpret_cast<void *>(hookFflush)},
            {0x017ec3a8, "fgets",    reinterpret_cast<void **>(&origFgets),    reinterpret_cast<void *>(hookFgets)},
        };
        // Safety check: ensure every single slot currently points inside libc.so.
        for (const auto &s : table) {
            void *actual = *reinterpret_cast<void **>(unityBase + s.off);
            Dl_info info{};
            if (!actual || !dladdr(actual, &info) || !info.dli_fname ||
                !std::strstr(info.dli_fname, "libc.so")) {
                return -1;
            }
            *s.origOut = actual;
        }
        const uintptr_t pageStart = (unityBase + 0x017eb000) & ~uintptr_t(4095);
        const size_t pageLen = 0x2000;
        if (mprotect(reinterpret_cast<void *>(pageStart), pageLen, PROT_READ | PROT_WRITE) != 0) return -2;
        int patched = 0;
        for (const auto &s : table) {
            *reinterpret_cast<void **>(unityBase + s.off) = s.hook;
            ++patched;
        }
        // Note: 0x017ec860+ on page 0x017ec000 contains writable .data; keep RW!
        return patched;
    }
};

} // namespace fusion64

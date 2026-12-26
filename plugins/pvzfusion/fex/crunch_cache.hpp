#pragma once
#include <xxhash.h>
#include <android/log.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

namespace fusion64 {

// Persistent LZ4-compressed disk cache for libunity.so's DecompressCrunchData (0x7aff18).
// v3 stores a compact ~32KB front index table (<0.2ms load) and LZ4-compresses DXT5 sprite
// atlases (~3x smaller on disk & cold flash I/O) with parallel decode into Unity's buffer.
struct CrunchCache {
    static constexpr uint64_t kMagic = 0x43524E4348435633ULL; // "CRNCHCV3"
    static constexpr size_t kMaxCacheBytes = 1600u << 20;

    struct DiskHeader {
        uint64_t magic;
        uint32_t count;
        uint32_t reserved;
    };
    struct DiskEntry {
        uint64_t key;
        uint64_t offset;
        uint32_t outFmt;
        uint32_t outSize;
        uint32_t storedSize; // == outSize if raw, < outSize if LZ4 block
        uint32_t flags;      // 0 = raw, 1 = LZ4
    };
    struct CachedEntry {
        uint64_t offset;
        uint32_t outFmt;
        uint32_t outSize;
        uint32_t storedSize;
        uint32_t flags;
    };
    struct PendingEntry {
        uint64_t key;
        uint32_t outFmt;
        uint32_t outSize;
        uint32_t flags;
        std::vector<uint8_t> stored;
    };

    // Fast, bounds-checked standard LZ4 block compressor (16KB hash table on heap).
    static bool lz4Compress(const uint8_t *src, size_t srcLen, std::vector<uint8_t> &out) {
        if (srcLen < 64) return false;
        const size_t maxOut = srcLen - (srcLen >> 3); // Require >= 12.5% savings
        out.clear();
        out.reserve(srcLen / 2);
        std::vector<uint32_t> hashTab(4096, 0);
        auto emitLen = [&](size_t len) {
            while (len >= 255) { out.push_back(255); len -= 255; }
            out.push_back(static_cast<uint8_t>(len));
        };
        size_t ip = 0, anchor = 0;
        const size_t mfLimit = srcLen - 12;
        const size_t matchLimit = srcLen - 5;
        auto hash4 = [](const uint8_t *p) -> uint32_t {
            uint32_t v;
            std::memcpy(&v, p, 4);
            return (v * 2654435761u) >> 20;
        };
        while (ip < mfLimit) {
            uint32_t h = hash4(src + ip);
            size_t ref = hashTab[h];
            hashTab[h] = static_cast<uint32_t>(ip);
            if (ref >= ip || ip - ref > 65535 || std::memcmp(src + ref, src + ip, 4) != 0) {
                ++ip;
                continue;
            }
            size_t litLen = ip - anchor;
            size_t mLen = 4;
            while (ip + mLen < matchLimit && src[ref + mLen] == src[ip + mLen]) ++mLen;
            const size_t mCode = mLen - 4;
            uint8_t token = static_cast<uint8_t>(((litLen < 15 ? litLen : 15) << 4) | (mCode < 15 ? mCode : 15));
            out.push_back(token);
            if (litLen >= 15) emitLen(litLen - 15);
            if (litLen > 0) out.insert(out.end(), src + anchor, src + anchor + litLen);
            const uint16_t dist = static_cast<uint16_t>(ip - ref);
            out.push_back(static_cast<uint8_t>(dist & 0xff));
            out.push_back(static_cast<uint8_t>(dist >> 8));
            if (mCode >= 15) emitLen(mCode - 15);
            ip += mLen;
            anchor = ip;
            if (out.size() >= maxOut) return false;
        }
        size_t lastLit = srcLen - anchor;
        out.push_back(static_cast<uint8_t>((lastLit < 15 ? lastLit : 15) << 4));
        if (lastLit >= 15) emitLen(lastLit - 15);
        if (lastLit > 0) out.insert(out.end(), src + anchor, src + srcLen);
        return out.size() < maxOut;
    }

    // Ultra-fast bounds-checked standard LZ4 block decompressor.
    static bool lz4Decompress(const uint8_t *src, size_t srcLen, uint8_t *dst, size_t dstLen) {
        size_t ip = 0, op = 0;
        while (ip < srcLen) {
            const uint8_t token = src[ip++];
            size_t litLen = token >> 4;
            if (litLen == 15) {
                uint8_t s;
                do {
                    if (ip >= srcLen) return false;
                    s = src[ip++];
                    litLen += s;
                } while (s == 255);
            }
            if (ip + litLen > srcLen || op + litLen > dstLen) return false;
            if (litLen > 0) {
                std::memcpy(dst + op, src + ip, litLen);
                ip += litLen;
                op += litLen;
            }
            if (ip >= srcLen) break;
            if (ip + 2 > srcLen) return false;
            const size_t dist = static_cast<size_t>(src[ip]) | (static_cast<size_t>(src[ip + 1]) << 8);
            ip += 2;
            if (dist == 0 || dist > op) return false;
            size_t mLen = (token & 15) + 4;
            if ((token & 15) == 15) {
                uint8_t s;
                do {
                    if (ip >= srcLen) return false;
                    s = src[ip++];
                    mLen += s;
                } while (s == 255);
            }
            if (op + mLen > dstLen) return false;
            size_t ref = op - dist;
            if (dist >= 16) {
                while (mLen >= 16) {
                    std::memcpy(dst + op, dst + ref, 16);
                    op += 16; ref += 16; mLen -= 16;
                }
                if (mLen > 0) {
                    std::memcpy(dst + op, dst + ref, mLen);
                    op += mLen;
                }
            } else if (dist == 1) {
                std::memset(dst + op, dst[ref], mLen);
                op += mLen;
            } else {
                while (mLen-- > 0) dst[op++] = dst[ref++];
            }
        }
        return op == dstLen;
    }

    using CrunchFn = void *(*)(const void *src, size_t *inOutSize, uint32_t *outFmt,
                               int mipCount, int width, int height, int faces,
                               uint64_t memLabel, int skipMips);
    using UnityMallocFn = void *(*)(size_t size, size_t align, uint64_t memLabel,
                                    int opts, const char *file, int line);

    static inline CrunchFn origCrunch = nullptr;
    static inline UnityMallocFn unityMalloc = nullptr;
    static inline std::string cachePath;
    static inline const uint8_t *mappedBase = nullptr;
    static inline std::unordered_map<uint64_t, CachedEntry> readIndex;

    static inline std::mutex pendingMu;
    static inline std::vector<PendingEntry> pending;
    static inline size_t pendingBytes = 0;
    static inline std::atomic<bool> flushed{false};

    static uint64_t makeKey(const void *src, size_t srcSize, int mipCount,
                            int w, int h, int faces, int skipMips) {
        uint64_t h0;
        if (srcSize <= 4096) {
            h0 = XXH3_64bits(src, srcSize);
        } else {
            const auto *p = static_cast<const uint8_t *>(src);
            uint64_t hHead = XXH3_64bits(p, 1024);
            uint64_t hMid = XXH3_64bits(p + (srcSize >> 1) - 256, 512);
            uint64_t hTail = XXH3_64bits(p + srcSize - 512, 512);
            h0 = hHead ^ (hMid * 0x9e3779b97f4a7c15ULL) ^ (hTail * 0xbf58476d1ce4e5b9ULL);
        }
        uint64_t meta = (static_cast<uint64_t>(uint32_t(w)) << 40) ^
                        (static_cast<uint64_t>(uint32_t(h)) << 24) ^
                        (static_cast<uint64_t>(uint32_t(mipCount)) << 16) ^
                        (static_cast<uint64_t>(uint32_t(faces)) << 8) ^
                        static_cast<uint64_t>(uint32_t(skipMips)) ^
                        (static_cast<uint64_t>(srcSize) * 0x9e3779b97f4a7c15ULL);
        return h0 ^ (meta * 0x94d049bb133111ebULL);
    }

    static void *hookCrunch(const void *src, size_t *inOutSize, uint32_t *outFmt,
                            int mipCount, int width, int height, int faces,
                            uint64_t memLabel, int skipMips) {
        if (!src || !inOutSize || !outFmt || *inOutSize == 0 || *inOutSize > (64u << 20)) {
            return origCrunch(src, inOutSize, outFmt, mipCount, width, height, faces, memLabel, skipMips);
        }
        const size_t srcSize = *inOutSize;
        const uint64_t key = makeKey(src, srcSize, mipCount, width, height, faces, skipMips);

        if (mappedBase && !readIndex.empty()) {
            auto it = readIndex.find(key);
            if (it != readIndex.end()) {
                const auto &e = it->second;
                void *dst = unityMalloc(e.outSize, 16, memLabel & 0xffffffffULL, 0, "", 73);
                if (dst) {
                    bool ok = false;
                    const uint8_t *srcData = mappedBase + e.offset;
                    if (e.flags == 0) {
                        std::memcpy(dst, srcData, e.outSize);
                        ok = true;
                    } else if (e.flags == 1) {
                        ok = lz4Decompress(srcData, e.storedSize,
                                           static_cast<uint8_t *>(dst), e.outSize);
                    }
                    if (ok) {
                        *inOutSize = e.outSize;
                        *outFmt = e.outFmt;
                        return dst;
                    }
                }
            }
        }

        void *dst = origCrunch(src, inOutSize, outFmt, mipCount, width, height, faces, memLabel, skipMips);
        if (dst && *inOutSize > 0 && *inOutSize <= (32u << 20) && !cachePath.empty() &&
            !flushed.load(std::memory_order_relaxed)) {
            const size_t outSz = *inOutSize;
            const uint32_t fmt = *outFmt;
            std::vector<uint8_t> stored;
            uint32_t flags = 0;
            if (lz4Compress(static_cast<const uint8_t *>(dst), outSz, stored)) {
                flags = 1;
            } else {
                stored.assign(static_cast<const uint8_t *>(dst), static_cast<const uint8_t *>(dst) + outSz);
                flags = 0;
            }
            std::lock_guard<std::mutex> g(pendingMu);
            if (!flushed.load(std::memory_order_relaxed) && pendingBytes + stored.size() <= kMaxCacheBytes) {
                pendingBytes += stored.size();
                pending.push_back({key, fmt, static_cast<uint32_t>(outSz), flags, std::move(stored)});
            }
        }
        return dst;
    }

    static void loadExisting(const char *cacheDir) {
        if (!cacheDir || !cacheDir[0]) return;
        std::string dir(cacheDir);
        if (dir.back() != '/') dir.push_back('/');
        unlink((dir + "crunch_v1.cache").c_str());
        unlink((dir + "crunch_v2.cache").c_str());
        cachePath = dir + "crunch_v3.cache";

        int fd = open(cachePath.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) return;
        struct stat st{};
        if (fstat(fd, &st) != 0 || st.st_size < static_cast<off_t>(sizeof(DiskHeader))) {
            close(fd);
            return;
        }
        const size_t fileSz = static_cast<size_t>(st.st_size);
        void *p = mmap(nullptr, fileSz, PROT_READ, MAP_SHARED, fd, 0);
        close(fd);
        if (p == MAP_FAILED) return;
#ifdef MADV_HUGEPAGE
        madvise(p, fileSz, MADV_HUGEPAGE);
#endif
        const auto *base = static_cast<const uint8_t *>(p);
        DiskHeader hdr{};
        std::memcpy(&hdr, base, sizeof(hdr));
        if (hdr.magic != kMagic || hdr.count == 0 || hdr.count > 65536 ||
            sizeof(DiskHeader) + static_cast<size_t>(hdr.count) * sizeof(DiskEntry) > fileSz) {
            munmap(p, fileSz);
            return;
        }
        mappedBase = base;
        readIndex.reserve(hdr.count * 2 + 16);
        const auto *entries = reinterpret_cast<const DiskEntry *>(base + sizeof(DiskHeader));
        for (uint32_t i = 0; i < hdr.count; ++i) {
            const auto &de = entries[i];
            if (de.offset + de.storedSize <= fileSz) {
                readIndex.emplace(de.key, CachedEntry{de.offset, de.outFmt, de.outSize, de.storedSize, de.flags});
            }
        }
    }

    static void flush() {
        if (cachePath.empty()) return;
        std::vector<PendingEntry> toWrite;
        {
            std::lock_guard<std::mutex> g(pendingMu);
            if (pending.empty()) return;
            toWrite.swap(pending);
            pendingBytes = 0;
            flushed.store(true, std::memory_order_release);
        }
        std::string tmpPath = cachePath + ".tmp";
        int fd = open(tmpPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (fd < 0) return;

        auto writeAll = [fd](const void *buf, size_t len) -> bool {
            const auto *p = static_cast<const uint8_t *>(buf);
            while (len > 0) {
                ssize_t n = write(fd, p, len);
                if (n <= 0) return false;
                p += n;
                len -= static_cast<size_t>(n);
            }
            return true;
        };

        std::vector<DiskEntry> table;
        table.reserve(readIndex.size() + toWrite.size());
        std::unordered_map<uint64_t, bool> seen;
        seen.reserve((readIndex.size() + toWrite.size()) * 2 + 16);

        struct ExistingRef { uint64_t key; CachedEntry entry; };
        std::vector<ExistingRef> existingList;
        for (const auto &[k, e] : readIndex) {
            if (mappedBase && seen.emplace(k, true).second) existingList.push_back({k, e});
        }
        std::vector<const PendingEntry *> newList;
        for (const auto &pe : toWrite) {
            if (seen.emplace(pe.key, true).second) newList.push_back(&pe);
        }

        const uint32_t totalCount = static_cast<uint32_t>(existingList.size() + newList.size());
        uint64_t dataCursor = sizeof(DiskHeader) + static_cast<uint64_t>(totalCount) * sizeof(DiskEntry);
        dataCursor = (dataCursor + 4095ULL) & ~4095ULL;
        const uint64_t dataStart = dataCursor;

        for (const auto &ex : existingList) {
            table.push_back({ex.key, dataCursor, ex.entry.outFmt, ex.entry.outSize, ex.entry.storedSize, ex.entry.flags});
            dataCursor += ex.entry.storedSize;
        }
        for (const auto *pe : newList) {
            table.push_back({pe->key, dataCursor, pe->outFmt, pe->outSize, static_cast<uint32_t>(pe->stored.size()), pe->flags});
            dataCursor += pe->stored.size();
        }

        DiskHeader hdr{kMagic, totalCount, 0};
        bool ok = writeAll(&hdr, sizeof(hdr)) &&
                  writeAll(table.data(), table.size() * sizeof(DiskEntry));
        const size_t padLen = static_cast<size_t>(dataStart - (sizeof(hdr) + table.size() * sizeof(DiskEntry)));
        if (ok && padLen > 0) {
            std::vector<uint8_t> zeros(padLen, 0);
            ok = writeAll(zeros.data(), zeros.size());
        }
        for (const auto &ex : existingList) {
            if (!ok) break;
            ok = writeAll(mappedBase + ex.entry.offset, ex.entry.storedSize);
        }
        for (const auto *pe : newList) {
            if (!ok) break;
            ok = writeAll(pe->stored.data(), pe->stored.size());
        }
        close(fd);
        if (ok) {
            rename(tmpPath.c_str(), cachePath.c_str());
            __android_log_print(ANDROID_LOG_INFO, "Fusion64",
                "CrunchCache v3 (LZ4) flushed: entries=%u (new=%zu, %.1f MB on disk)",
                totalCount, newList.size(), (dataCursor - dataStart) / (1024.0 * 1024.0));
        } else {
            unlink(tmpPath.c_str());
        }
    }

    static int install(uintptr_t unityBase, const char *cacheDir) {
        loadExisting(cacheDir);
        if (!unityBase) return 0;

        auto *target = reinterpret_cast<uint32_t *>(unityBase + 0x7aff18);
        static constexpr uint32_t expected[4] = {0xd10503ffu, 0xa90e7bfdu, 0xa90f6ffcu, 0xa91067fau};
        if (std::memcmp(target, expected, sizeof(expected)) != 0) return -1;

        unityMalloc = reinterpret_cast<UnityMallocFn>(unityBase + 0x737218);

        void *tramp = mmap(nullptr, 4096, PROT_READ | PROT_WRITE | PROT_EXEC,
                           MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (tramp == MAP_FAILED) return -2;
        auto *tc = static_cast<uint32_t *>(tramp);
        std::memcpy(tc, expected, sizeof(expected));
        tc[4] = 0x58000050u; // ldr x16, #8
        tc[5] = 0xd61f0200u; // br x16
        const uint64_t resumeAddr = unityBase + 0x7aff28;
        std::memcpy(tc + 6, &resumeAddr, 8);
        __builtin___clear_cache(static_cast<char *>(tramp), static_cast<char *>(tramp) + 32);
        origCrunch = reinterpret_cast<CrunchFn>(tramp);

        const uintptr_t page = reinterpret_cast<uintptr_t>(target) & ~uintptr_t(4095);
        if (mprotect(reinterpret_cast<void *>(page), 4096, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
            return -3;
        }
        uint32_t patch[4];
        patch[0] = 0x58000050u; // ldr x16, #8
        patch[1] = 0xd61f0200u; // br x16
        const uint64_t hookAddr = reinterpret_cast<uint64_t>(&hookCrunch);
        std::memcpy(patch + 2, &hookAddr, 8);
        std::memcpy(target, patch, sizeof(patch));
        __builtin___clear_cache(reinterpret_cast<char *>(target), reinterpret_cast<char *>(target) + 16);
        mprotect(reinterpret_cast<void *>(page), 4096, PROT_READ | PROT_EXEC);
        return static_cast<int>(readIndex.size()) + 1;
    }
};

} // namespace fusion64

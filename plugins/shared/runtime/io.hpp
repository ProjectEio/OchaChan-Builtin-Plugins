#pragma once
#include "common.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace ocha::runtime {

// Plugin-owned session arena: frees every block deterministically on reset().
struct Arena {
    static constexpr u32 kMaxBlocks = 1024;
    static constexpr u64 kMaxBytes = 256ull << 20;

    void *blocks[kMaxBlocks]{};
    u32 count = 0;
    u64 used = 0;

    void *alloc(u32 size) noexcept {
        if (!size || count >= kMaxBlocks || size > kMaxBytes - used)
            return nullptr;
        void *p = std::calloc(1, size);
        if (!p)
            return nullptr;
        blocks[count++] = p;
        used += size;
        return p;
    }

    char *dupStr(const char *s, u32 len) noexcept {
        auto *p = static_cast<char *>(alloc(len + 1));
        if (!p)
            return nullptr;
        if (len)
            std::memcpy(p, s, len);
        p[len] = 0;
        return p;
    }

    void reset() noexcept {
        for (u32 i = 0; i < count; ++i) {
            std::free(blocks[i]);
            blocks[i] = nullptr;
        }
        count = 0;
        used = 0;
    }
};

inline FILE *openBinary(const char *utf8Path, const char *mode) noexcept {
    if (!utf8Path || !*utf8Path)
        return nullptr;
#ifdef _WIN32
    wchar_t wpath[2048];
    wchar_t wmode[8];
    if (!MultiByteToWideChar(CP_UTF8, 0, utf8Path, -1, wpath, 2048))
        return nullptr;
    if (!MultiByteToWideChar(CP_UTF8, 0, mode, -1, wmode, 8))
        return nullptr;
    return _wfopen(wpath, wmode);
#else
    return std::fopen(utf8Path, mode);
#endif
}

inline bool seekOffset(FILE *f, u64 offset, int origin) noexcept {
#ifdef _WIN32
    return _fseeki64(f, static_cast<__int64>(offset), origin) == 0;
#else
    return fseeko(f, static_cast<off_t>(offset), origin) == 0;
#endif
}

inline u64 tellOffset(FILE *f) noexcept {
#ifdef _WIN32
    const __int64 p = _ftelli64(f);
    return p >= 0 ? static_cast<u64>(p) : 0;
#else
    const off_t p = ftello(f);
    return p >= 0 ? static_cast<u64>(p) : 0;
#endif
}

inline int readFileAt(const char *absPath, u64 offset, void *dst, u32 size) noexcept {
    if (!absPath || !dst || !size)
        return -1;
    FILE *f = openBinary(absPath, "rb");
    if (!f)
        return -1;
    if (offset > 0 && !seekOffset(f, offset, SEEK_SET)) {
        std::fclose(f);
        return -1;
    }
    const size_t got = std::fread(dst, 1, size, f);
    std::fclose(f);
    return static_cast<int>(got);
}

inline bool prefixEquals(const char *absPath, const char *magic) noexcept {
    if (!absPath || !magic)
        return false;
    char buf[96];
    const u32 n = ocha_len(magic);
    if (n >= sizeof(buf) || readFileAt(absPath, 0, buf, n) != static_cast<int>(n))
        return false;
    buf[n] = 0;
    return ocha_equal(buf, magic);
}

inline u8 *loadFileIntoArena(Arena &arena, const char *absPath, u32 &outSize) noexcept {
    outSize = 0;
    FILE *f = openBinary(absPath, "rb");
    if (!f)
        return nullptr;
    if (!seekOffset(f, 0, SEEK_END)) {
        std::fclose(f);
        return nullptr;
    }
    const u64 len = tellOffset(f);
    if (len == 0 || len > (128ull << 20)) {
        std::fclose(f);
        return nullptr;
    }
    if (!seekOffset(f, 0, SEEK_SET)) {
        std::fclose(f);
        return nullptr;
    }
    auto *data = static_cast<u8 *>(arena.alloc(static_cast<u32>(len)));
    if (!data) {
        std::fclose(f);
        return nullptr;
    }
    const size_t got = std::fread(data, 1, static_cast<size_t>(len), f);
    std::fclose(f);
    if (got != static_cast<size_t>(len))
        return nullptr;
    outSize = static_cast<u32>(len);
    return data;
}

inline bool joinPath(char *out, u32 cap, const char *dir, const char *rel) noexcept {
    const u32 d = ocha_len(dir);
    const u32 r = ocha_len(rel);
    if (!d || !r || d + 1 + r >= cap)
        return false;
    std::memcpy(out, dir, d);
    out[d] = '/';
    std::memcpy(out + d + 1, rel, r);
    out[d + 1 + r] = 0;
    return true;
}

inline bool loadSaveFile(const char *saveDir, const char *pluginId, void *dst, u32 size) noexcept {
    if (!saveDir || !*saveDir || !pluginId || !dst || !size)
        return false;
    char name[128], path[2048];
    const u32 idLen = ocha_len(pluginId);
    if (idLen + 6 >= sizeof(name))
        return false;
    std::memcpy(name, pluginId, idLen);
    std::memcpy(name + idLen, ".save", 6);
    if (!joinPath(path, sizeof(path), saveDir, name))
        return false;
    return readFileAt(path, 0, dst, size) == static_cast<int>(size);
}

inline bool writeSaveFile(const char *saveDir, const char *pluginId, const void *src,
                          u32 size) noexcept {
    if (!saveDir || !*saveDir || !pluginId || !src || !size)
        return false;
    char name[128], path[2048], tmp[2064];
    const u32 idLen = ocha_len(pluginId);
    if (idLen + 10 >= sizeof(name))
        return false;
    std::memcpy(name, pluginId, idLen);
    std::memcpy(name + idLen, ".save", 6);
    if (!joinPath(path, sizeof(path), saveDir, name))
        return false;
    std::memcpy(name + idLen, ".save.new", 10);
    if (!joinPath(tmp, sizeof(tmp), saveDir, name))
        return false;
    FILE *f = openBinary(tmp, "wb");
    if (!f)
        return false;
    const bool ok = std::fwrite(src, 1, size, f) == size && std::fflush(f) == 0;
    std::fclose(f);
    if (!ok)
        return false;
#ifdef _WIN32
    wchar_t wold[2048], wnew[2064];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, wold, 2048) ||
        !MultiByteToWideChar(CP_UTF8, 0, tmp, -1, wnew, 2064))
        return false;
    DeleteFileW(wold);
    return MoveFileW(wnew, wold) != 0;
#else
    return std::rename(tmp, path) == 0;
#endif
}

// Plugin-owned directory index scanned directly from ocha_data_dir(host).
struct FileIndex {
    static constexpr u32 kMaxFiles = 100000;

    struct Entry {
        char *rel = nullptr; // UTF-8 relative path with '/' separators
        char *abs = nullptr; // UTF-8 absolute path
        u32 relLen = 0;
    };

    Entry *entries = nullptr;
    u32 count = 0;
    u32 capacity = 0;
    char *rootDir = nullptr;

    void reset() noexcept {
        entries = nullptr;
        count = 0;
        capacity = 0;
        rootDir = nullptr;
    }

    static bool equalIgnoreCase(const char *a, const char *b) noexcept {
        if (!a || !b)
            return false;
        while (*a && lowerChar(*a) == lowerChar(*b)) {
            ++a;
            ++b;
        }
        return *a == *b;
    }

    void addFile(Arena &arena, const char *rel) noexcept {
        if (count >= capacity)
            return;
        const u32 rlen = ocha_len(rel);
        char absBuf[2048];
        if (!joinPath(absBuf, sizeof(absBuf), rootDir, rel))
            return;
        char *rCopy = arena.dupStr(rel, rlen);
        char *aCopy = arena.dupStr(absBuf, ocha_len(absBuf));
        if (!rCopy || !aCopy)
            return;
        entries[count++] = {rCopy, aCopy, rlen};
    }

    void scanDir(Arena &arena, const char *relPrefix, int depth) noexcept {
        if (depth > 24 || count >= capacity)
            return;
        char dirBuf[2048];
        if (relPrefix[0]) {
            if (!joinPath(dirBuf, sizeof(dirBuf), rootDir, relPrefix))
                return;
        } else {
            const u32 n = ocha_len(rootDir);
            if (n >= sizeof(dirBuf))
                return;
            std::memcpy(dirBuf, rootDir, n + 1);
        }
#ifdef _WIN32
        wchar_t pattern[2064];
        char patUtf8[2064];
        if (!joinPath(patUtf8, sizeof(patUtf8), dirBuf, "*"))
            return;
        if (!MultiByteToWideChar(CP_UTF8, 0, patUtf8, -1, pattern, 2064))
            return;
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE)
            return;
        do {
            if (fd.cFileName[0] == L'.' &&
                (fd.cFileName[1] == 0 || (fd.cFileName[1] == L'.' && fd.cFileName[2] == 0)))
                continue;
            char nameUtf8[512];
            if (!WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, nameUtf8, sizeof(nameUtf8),
                                     nullptr, nullptr))
                continue;
            char childRel[1024];
            if (relPrefix[0]) {
                if (!joinPath(childRel, sizeof(childRel), relPrefix, nameUtf8))
                    continue;
            } else {
                const u32 nl = ocha_len(nameUtf8);
                if (nl >= sizeof(childRel))
                    continue;
                std::memcpy(childRel, nameUtf8, nl + 1);
            }
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                scanDir(arena, childRel, depth + 1);
            else
                addFile(arena, childRel);
        } while (FindNextFileW(h, &fd) && count < capacity);
        FindClose(h);
#else
        DIR *d = opendir(dirBuf);
        if (!d)
            return;
        while (struct dirent *ent = readdir(d)) {
            if (ent->d_name[0] == '.' &&
                (ent->d_name[1] == 0 || (ent->d_name[1] == '.' && ent->d_name[2] == 0)))
                continue;
            char childRel[1024];
            if (relPrefix[0]) {
                if (!joinPath(childRel, sizeof(childRel), relPrefix, ent->d_name))
                    continue;
            } else {
                const u32 nl = ocha_len(ent->d_name);
                if (nl >= sizeof(childRel))
                    continue;
                std::memcpy(childRel, ent->d_name, nl + 1);
            }
            char childAbs[2048];
            if (!joinPath(childAbs, sizeof(childAbs), rootDir, childRel))
                continue;
            struct stat st {};
            if (stat(childAbs, &st) != 0)
                continue;
            if (S_ISDIR(st.st_mode))
                scanDir(arena, childRel, depth + 1);
            else if (S_ISREG(st.st_mode))
                addFile(arena, childRel);
        }
        closedir(d);
#endif
    }

    bool scan(Arena &arena, const char *dataDir) noexcept {
        reset();
        if (!dataDir || !*dataDir)
            return false;
        capacity = kMaxFiles;
        entries = static_cast<Entry *>(arena.alloc(capacity * sizeof(Entry)));
        if (!entries)
            return false;
        rootDir = arena.dupStr(dataDir, ocha_len(dataDir));
        if (!rootDir)
            return false;
        scanDir(arena, "", 0);
        return count > 0;
    }

    const Entry *findExact(const char *rel) const noexcept {
        if (!rel || !*rel)
            return nullptr;
        for (u32 i = 0; i < count; ++i)
            if (equalIgnoreCase(entries[i].rel, rel))
                return entries + i;
        return nullptr;
    }

    const char *findByTail(const char *tail) const noexcept {
        if (!tail || !*tail)
            return nullptr;
        for (u32 i = 0; i < count; ++i) {
            if (equalIgnoreCase(entries[i].rel, tail))
                return entries[i].abs;
            if (ocha_suffix(entries[i].rel, tail)) {
                const u32 tlen = ocha_len(tail);
                if (entries[i].relLen > tlen && entries[i].rel[entries[i].relLen - tlen - 1] == '/')
                    return entries[i].abs;
            }
        }
        return nullptr;
    }
};

} // namespace ocha::runtime

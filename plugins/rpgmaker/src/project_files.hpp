#pragma once
#include "retro_player.hpp"
#include <filesystem>

// EasyRPG requests the frontend's native file callbacks. Keep them private to
// this plugin, with ordinary OS file handles confined to this imported project.
namespace ocha::rpg {
namespace fs = std::filesystem;
struct File { FILE *f; std::string path; };
struct Directory {
    fs::directory_iterator it;
    std::string name;
    bool directory;
};

inline fs::path fromUtf8(const char *s) {
    std::string text(s ? s : "");
    std::replace(text.begin(), text.end(), '\\', '/');
    return fs::path(std::u8string(text.begin(), text.end()));
}
inline std::string utf8(const fs::path &path) {
    auto s = path.generic_u8string();
    return {s.begin(), s.end()};
}
inline std::string local(const char *name) {
    if (!name || !*name || !retro::Player::current()) return {};
    std::error_code ec;
    const auto root = fs::weakly_canonical(fromUtf8(retro::Player::current()->root.c_str()), ec);
    if (ec || root.empty()) return {};
    auto target = fromUtf8(name);
    if (!target.is_absolute()) target = root / target;
    auto path = fs::weakly_canonical(target, ec);
    if (ec) return {};
    auto inside = [&](const fs::path &base) {
        auto relative = path.lexically_relative(base);
        return !relative.empty() && *relative.begin() != "..";
    };
    if (inside(root)) return utf8(path);
    const auto &save = retro::Player::current()->saveDir;
    if (save.empty() || !inside(fromUtf8(save.c_str()) / "easyrpg-player")) return {};
    return utf8(path);
}
inline int inspect(const char *name, int64_t *size) {
    auto path = fromUtf8(local(name).c_str());
    std::error_code ec;
    if (path.empty()) return 0;
    auto st = fs::status(path, ec);
    if (ec) return 0;
    if (fs::is_directory(st)) return 3;
    if (!fs::is_regular_file(st)) return 0;
    if (size) *size = int64_t(fs::file_size(path, ec));
    return ec ? 0 : 1;
}
struct Callbacks {
    const char *(*path)(File *) = [](File *f) { return f->path.c_str(); };
    File *(*open)(const char *, unsigned, unsigned) = [](const char *name, unsigned mode, unsigned) -> File * {
        auto path = local(name);
        if (path.empty()) return nullptr;
        auto f = runtime::openBinary(path.c_str(), !(mode & 2) ? "rb" : mode & 4 ? "r+b" : "w+b");
        return f ? new File{f, path} : nullptr;
    };
    int (*close)(File *) = [](File *f) { int r = fclose(f->f); delete f; return r; };
    int64_t (*size)(File *) = [](File *f) -> int64_t {
        auto saved = runtime::tellOffset(f->f);
        if (!runtime::seekOffset(f->f, 0, SEEK_END)) return -1;
        auto end = runtime::tellOffset(f->f);
        return runtime::seekOffset(f->f, saved, SEEK_SET) ? int64_t(end) : -1;
    };
    int64_t (*tell)(File *) = [](File *f) { return int64_t(runtime::tellOffset(f->f)); };
    int64_t (*seek)(File *, int64_t, int) = [](File *f, int64_t offset, int origin) -> int64_t {
#ifdef _WIN32
        if (_fseeki64(f->f, offset, origin)) return -1;
#else
        if (fseeko(f->f, offset, origin)) return -1;
#endif
        return runtime::tellOffset(f->f);
    };
    int64_t (*read)(File *, void *, uint64_t) = [](File *f, void *dst, uint64_t n) -> int64_t {
        size_t got = fread(dst, 1, n, f->f);
        return ferror(f->f) ? -1 : int64_t(got);
    };
    int64_t (*write)(File *, const void *, uint64_t) = [](File *f, const void *src, uint64_t n) -> int64_t {
        return int64_t(fwrite(src, 1, n, f->f));
    };
    int (*flush)(File *) = [](File *f) { return fflush(f->f); };
    int (*remove)(const char *) = [](const char *) { return -1; };
    int (*rename)(const char *, const char *) = [](const char *, const char *) { return -1; };
    int64_t (*truncate)(File *, int64_t) = [](File *, int64_t) -> int64_t { return -1; };
    int (*stat)(const char *, int32_t *) = [](const char *name, int32_t *size) {
        int64_t bytes = 0;
        int flags = inspect(name, size ? &bytes : nullptr);
        if (size) *size = int32_t(bytes);
        return flags;
    };
    int (*mkdir)(const char *) = [](const char *name) {
        auto path = local(name);
        if (path.empty()) return -1;
        std::error_code ec;
        return fs::create_directory(fromUtf8(path.c_str()), ec) ? 0 : ec ? -1 : -2;
    };
    Directory *(*opendir)(const char *, bool) = [](const char *name, bool) -> Directory * {
        auto path = local(name);
        if (path.empty()) return nullptr;
        std::error_code ec;
        fs::directory_iterator it(fromUtf8(path.c_str()), ec);
        return ec ? nullptr : new Directory{it, {}, false};
    };
    bool (*next)(Directory *) = [](Directory *d) {
        if (d->it == fs::directory_iterator{}) return false;
        std::error_code ec;
        d->name = utf8(d->it->path().filename());
        d->directory = d->it->is_directory(ec);
        d->it.increment(ec);
        return true;
    };
    const char *(*name)(Directory *) = [](Directory *d) { return d->name.c_str(); };
    bool (*isDir)(Directory *) = [](Directory *d) { return d->directory; };
    int (*closedir)(Directory *) = [](Directory *d) { delete d; return 0; };
    int (*stat64)(const char *, int64_t *) = inspect;
};
inline bool projectFiles(void *arg) {
    struct Request { unsigned version; const Callbacks *callbacks; };
    static constexpr Callbacks callbacks{};
    auto &request = *static_cast<Request *>(arg);
    if (request.version > 4) return false;
    request.callbacks = &callbacks;
    return true;
}
} // namespace ocha::rpg

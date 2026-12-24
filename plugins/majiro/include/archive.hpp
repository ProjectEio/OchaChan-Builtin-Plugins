#pragma once
#include "../../shared/runtime/resources.hpp"
#include <memory>

namespace ocha::majiro {
using namespace ocha::playback;
inline string scriptKind(const u8 *data) {
    for (const char *tag : {"MajiroObjX1.000", "MajiroObjV1.000", "MjPlainBytecode"})
        if (!memcmp(data, tag, 16))
            return tag;
    return {};
}

inline string scriptFormat(const Entry &file) {
    u8 h[32];
    if (file.size < sizeof h || file.size > 8u << 20 ||
        runtime::readFileAt(file.path.c_str(), file.offset, h, sizeof h) != sizeof h)
        return {};
    string tag = scriptKind(h);
    u32 count = le(h + 24);
    if (tag.empty() || count > (file.size - 32) / 8)
        return {};
    u32 start = 32 + count * 8;
    u8 length[4];
    if (runtime::readFileAt(file.path.c_str(), u64(file.offset) + start - 4, length, 4) != 4)
        return {};
    u32 n = le(length);
    return n <= file.size - start && le(h + 16) < n ? tag : string();
}

struct Program;
struct Player;
struct Archive : Resources {
    // Script code is immutable. Bookmarks and call frames keep separate cursors.
    mutable unordered_map<string, shared_ptr<const Program>> programs;
    mutable size_t codeBytes = 0;
    mutable vector<shared_ptr<const Player>> bookmarks;
    string root, entry, environment;
    vector<string> scripts;
    // Function directories are part of the MJO header. The resolved owner
    // always refers to the version selected by the archive/loose-file order.
    unordered_map<u32, size_t> functions;
    bool multiple = false;
    u32 version = 0;

    bool indexFunctions() {
        for (size_t i = 0; i < scripts.size(); ++i) {
            auto &source = files.at(scripts[i]);
            u8 h[28];
            if (runtime::readFileAt(source.path.c_str(), source.offset, h, sizeof h) != sizeof h)
                return false;
            u32 n = le(h + 24);
            if (n > 65536 || n > (source.size - 32) / 8)
                return false;
            Bytes directory(n * 8 + 4);
            if (runtime::readFileAt(source.path.c_str(), u64(source.offset) + sizeof h,
                                    directory.data(), directory.size()) != int(directory.size()))
                return false;
            u32 size = le(directory.data() + 8 * n);
            for (u32 j = 0; j < n; ++j) {
                auto row = directory.data() + j * 8;
                u32 id = le(row);
                if (!id || le(row + 4) >= size)
                    continue;
                auto [it, fresh] = functions.emplace(id, i);
                if (!fresh)
                    it->second = scripts.size();
                if (functions.size() > 500000)
                    return false;
            }
        }
        return true;
    }
    const string *owner(u32 id) const {
        auto it = functions.find(id);
        return it != functions.end() && it->second < scripts.size() ? &scripts[it->second]
                                                                    : nullptr;
    }
    static const char *movieFormat(string_view name) {
        if (name.ends_with(".avi"))
            return "avi";
        if (name.ends_with(".wmv") || name.ends_with(".asf"))
            return "asf";
        if (name.ends_with(".mpg") || name.ends_with(".mpeg"))
            return "mpeg";
        return nullptr;
    }

    static unsigned header(const string &path, u8 (&h)[28]) {
        if (runtime::readFileAt(path.c_str(), 0, h, 28) != 28 || memcmp(h, "MajiroArcV", 10) ||
            memcmp(h + 11, ".000", 5) || h[10] < '1' || h[10] > '3')
            return 0;
        return h[10] - '0';
    }

    bool mount(const string &path) {
        u8 h[28];
        unsigned v = header(path, h);
        if (!v)
            return false;
        u32 count = le(h + 16), names = le(h + 20), start = le(h + 24);
        u32 stride = 4 + 4 * v;
        u64 size = fileSize(path);
        if (!count || count > 150000 || files.size() + count > 250000 ||
            names < 28 + stride * count + (v == 1 ? 8 : 0) || names >= start || start > size ||
            start > (16u << 20))
            return false;
        Bytes table = Entry{path, 0, start}.read();
        if (table.empty())
            return false;
        vector<pair<string, Entry>> entries;
        for (u32 i = 0; i < count; ++i) {
            auto row = table.data() + 28 + i * stride;
            u32 off = le(row + (v == 3 ? 8 : 4));
            u32 len = v == 1 ? le(row + 12) - off : le(row + stride - 4);
            if (off < start || u64(off) + len > size || names >= start)
                return false;
            auto end = static_cast<const u8 *>(memchr(table.data() + names, 0, start - names));
            if (!end || end <= table.data() + names || end - table.data() - names > 1024)
                return false;
            auto name = resourceName(utf8({reinterpret_cast<char *>(table.data() + names),
                                           size_t(end - table.data() - names)}));
            names = u32(end - table.data()) + 1;
            entries.emplace_back(std::move(name), Entry{path, off, len, v});
        }
        for (auto &e : entries)
            files.insert_or_assign(std::move(e.first), std::move(e.second));
        version = max(version, v);
        fingerprint = (fingerprint ^ runtime::fnv1a(table.data(), start)) * 16777619u;
        return true;
    }

    // Mount from the bottom of the overlay stack. Numeric suffixes are
    // compared as decimal strings so even long patch numbers never overflow.
    static auto packOrder(const string &path) {
        string stem = lower(path.substr(path.rfind('/') + 1));
        stem.resize(stem.size() - 4);
        size_t split = stem.find_last_not_of("0123456789") + 1;
        string number = stem.substr(split);
        number.erase(0, number.find_first_not_of('0'));
        stem.resize(split);
        static constexpr string_view families[] = {"voice",    "stream",   "slowdata", "data",
                                                   "scenario", "fastdata", "update"};
        auto i = std::find(begin(families), end(families), stem);
        return tuple(i == end(families) ? -1 : int(i - begin(families)), stem, number.size(),
                     number, path);
    }

    bool loadFolder(const string &dir, const vector<string> &paths) {
        vector<string> packs;
        for (const auto &rel : paths)
            if (lower(rel).ends_with(".arc"))
                packs.push_back(rel);
        sort(packs.begin(), packs.end(),
             [](auto &a, auto &b) { return packOrder(a) < packOrder(b); });
        for (auto &rel : packs)
            mount(dir + rel);
        for (auto &rel : paths) {
            string name = resourceName(rel.substr(root.size()));
            if (name.ends_with(".arc"))
                continue;
            string path = dir + rel;
            u64 n = fileSize(path);
            if (!n || n > UINT32_MAX)
                continue;
            if (font.empty() && (name.ends_with(".ttf") || name.ends_with(".otf")) &&
                n <= 32u << 20) {
                font = path;
                fontSize = u32(n);
            }
            if (name.ends_with(".mjo") || name.ends_with(".env")) {
                fingerprint =
                    (fingerprint ^
                     runtime::fnv1a(reinterpret_cast<const u8 *>(name.data()), name.size()) ^
                     u32(n)) *
                    16777619u;
            }
            files.insert_or_assign(std::move(name), Entry{path, 0, u32(n)});
        }
        vector<string> configs;
        for (auto &[name, file] : files) {
            if (name.ends_with(".mjo") && !scriptFormat(file).empty())
                scripts.push_back(name);
            if (name.ends_with(".env"))
                configs.push_back(name);
            addAlias(name);
        }
        sort(scripts.begin(), scripts.end());
        if (scripts.empty() || !indexFunctions())
            return false;
        if (find("majiro.env"))
            environment = config("majiro.env");
        else if (configs.size() == 1)
            environment = config(configs.front());
        entry = find(scripts.front())->path.substr(dir.size());
        return true;
    }

    bool scan(const char *dir) {
        *this = {};
        namespace fs = std::filesystem;
        const fs::path base(reinterpret_cast<const char8_t *>(dir));
        const string prefix = string(dir) + "/";
        error_code ec;
        vector<string> paths;
        set<string> roots, configs;
        size_t count = 0;
        for (fs::recursive_directory_iterator
                 it(base, fs::directory_options::skip_permission_denied, ec),
             end;
             !ec && it != end; it.increment(ec)) {
            if (++count > 200000)
                return false;
            if (it.depth() >= 48)
                it.disable_recursion_pending();
            if (!fs::is_regular_file(it->symlink_status(ec)) || ec)
                continue;
            auto bytes = it->path().lexically_relative(base).generic_u8string();
            string rel(reinterpret_cast<const char *>(bytes.data()), bytes.size());
            string name = lower(rel.substr(rel.rfind('/') + 1));
            if (name.ends_with(".env")) {
                auto folder = rel.substr(0, rel.rfind('/') + 1);
                configs.insert(folder);
                roots.insert(folder);
            } else if (name.ends_with(".arc") || name.ends_with(".mjo"))
                roots.insert(rel.substr(0, rel.rfind('/') + 1));
            else if (!(name.ends_with(".ttf") || name.ends_with(".otf") || name.ends_with(".cfg") ||
                       name.ends_with(".rct") || name.ends_with(".png") ||
                       name.ends_with(".webp") || name.ends_with(".jpg") ||
                       name.ends_with(".jpeg") || name.ends_with(".rc8") ||
                       name.ends_with(".bmp") || name.ends_with(".ogg") || name.ends_with(".wav") ||
                       movieFormat(name)))
                continue;
            paths.push_back(std::move(rel));
        }
        if (ec || roots.empty())
            return false;
        // Treat common resource folders next to an environment file as a
        // single install. A nested game with its own environment stays separate.
        for (auto &folder : configs) {
            for (auto it = roots.upper_bound(folder);
                 it != roots.end() && it->starts_with(folder);) {
                string sub = lower(it->substr(folder.size()));
                if (!configs.count(*it) && (sub == "data/" || sub == "scenario/" ||
                                            sub == "script/" || sub == "scripts/" || sub == "arc/"))
                    it = roots.erase(it);
                else
                    ++it;
            }
        }
        // Files belong to the nearest install directory. Never overlay siblings.
        map<string, vector<string>> groups;
        sort(paths.begin(), paths.end());
        for (const auto &path : paths) {
            auto parent = path.substr(0, path.rfind('/') + 1);
            while (!parent.empty() && !roots.count(parent))
                parent.resize(parent.size() == 1 ? 0 : parent.rfind('/', parent.size() - 2) + 1);
            if (roots.count(parent))
                groups[parent].push_back(path);
        }
        for (auto &[folder, group] : groups) {
            Archive parsed;
            parsed.root = folder;
            if (!parsed.loadFolder(prefix, group))
                continue;
            if (!scripts.empty()) {
                multiple = true;
                break;
            }
            *this = std::move(parsed);
        }
        return !scripts.empty();
    }
};

inline string setting(const string &env, const string &key) {
    for (size_t p = 0; p < env.size();) {
        size_t end = env.find_first_of("\r\n", p);
        string line = env.substr(p, end - p);
        size_t k = line.find_first_not_of(" \t");
        if (k != string::npos && lower(line.substr(k, key.size())) == lower(key) &&
            line.size() > k + key.size() && strchr(" \t=", line[k + key.size()])) {
            size_t a = line.find_first_not_of(" \t=", k + key.size());
            if (a != string::npos) {
                bool quoted = line[a] == '"';
                if (quoted)
                    ++a;
                string v = line.substr(a, line.find_first_of(quoted ? "\"" : " \t", a) - a);
                replace(v.begin(), v.end(), '|', ' ');
                return v;
            }
        }
        if (end == string::npos)
            break;
        p = end + 1;
    }
    return {};
}
} // namespace ocha::majiro

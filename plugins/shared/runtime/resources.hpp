#pragma once
#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX
#endif
#include <algorithm>
#include <array>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include "io.hpp"

namespace ocha::playback {
using namespace std;
using runtime::le;
using runtime::le16;
using runtime::u32;
using runtime::u64;
using runtime::u8;
using Bytes = vector<u8>;

inline string lower(string name) {
    for (char &c : name)
        c = runtime::lowerChar(c);
    // Full-width Latin letters are common in Japanese chapter filenames.
    for (size_t i = 0; i + 2 < name.size(); ++i) {
        if (u8(name[i]) == 0xef && u8(name[i + 1]) == 0xbc && u8(name[i + 2]) >= 0xa1 &&
            u8(name[i + 2]) <= 0xba) {
            name[i + 1] = char(0xbd);
            name[i + 2] = char(u8(name[i + 2]) - 32);
        }
    }
    return name;
}

// A build-time CP932 map keeps Android independent of platform iconv support.
// Convert before folding ASCII case (a trail byte can itself be 'A'..'Z').
inline string utf8(string_view encoded) {
    static constexpr uint16_t map[] = {
#include "cp932.inc"
    };
    string result;
    for (size_t i = 0; i < encoded.size(); ++i) {
        unsigned c = u8(encoded[i]);
        if (c >= 0xa1 && c <= 0xdf)
            c += 0xff61 - 0xa1;
        else if (c >= 0x80) {
            bool lead = (c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xfc);
            if (lead && i + 1 < encoded.size()) {
                unsigned trail = u8(encoded[++i]);
                unsigned row = c < 0xa0 ? c - 0x81 : c - 0xe0 + 31;
                c = trail >= 64 && trail <= 252 ? map[row * 189 + trail - 64] : 0xfffd;
            } else
                c = 0xfffd;
        }
        if (c < 128)
            result += char(c);
        else {
            if (c >= 2048) {
                result += char(0xe0 | (c >> 12));
                result += char(0x80 | ((c >> 6) & 63));
            } else
                result += char(0xc0 | (c >> 6));
            result += char(0x80 | (c & 63));
        }
    }
    return result;
}

inline string resourceName(string name) {
    replace(name.begin(), name.end(), '\\', '/');
    while (name.starts_with("./"))
        name.erase(0, 2);
    return lower(std::move(name));
}

struct Entry {
    string path;
    u32 offset, size;
    u32 archiveVersion = 0;
    // Optional loader for segmented or compressed members. Limits are checked first.
    function<Bytes()> unpack = {};
    Bytes read(u32 limit = 32u << 20) const {
        if (!size || size > limit)
            return {};
        if (unpack)
            return unpack();
        Bytes bytes(size);
        if (runtime::readFileAt(path.c_str(), offset, bytes.data(), size) != int(size))
            return {};
        return bytes;
    }
};

inline u64 fileSize(const string &path) {
    FILE *f = runtime::openBinary(path.c_str(), "rb");
    if (!f)
        return 0;
    u64 bytes = runtime::seekOffset(f, 0, SEEK_END) ? runtime::tellOffset(f) : 0;
    fclose(f);
    return bytes;
}

struct Image;
struct Resources {
    unordered_map<string, Entry> files;
    string font;
    unordered_map<string, string> aliases;
    u32 fontSize = 0;
    u32 fingerprint = 2166136261u;
    // A plugin can own the entire image lookup and decoding operation.
    bool (*decodeImage)(const Resources &, const string &, Image &) = nullptr;

    // A basename is usable only when it identifies one path. A later archive
    // may replace the same path without making the basename ambiguous.
    void addAlias(const string &key) {
        const auto slash = key.rfind('/');
        if (slash == string::npos) return;
        auto [it, inserted] = aliases.try_emplace(key.substr(slash + 1), key);
        if (!inserted && it->second != key) it->second.clear();
    }
    void put(string key, Entry entry) {
        addAlias(key);
        files.insert_or_assign(std::move(key), std::move(entry));
    }
    const Entry *lookup(const string &key) const {
        if (auto it = files.find(key); it != files.end()) return &it->second;
        auto alias = aliases.find(key);
        if (alias == aliases.end() || alias->second.empty()) return nullptr;
        auto it = files.find(alias->second);
        return it == files.end() ? nullptr : &it->second;
    }
    const Entry *find(const string &name) const {
        return lookup(resourceName(name));
    }
    bool hasImage(const string &stem) const {
        auto key = resourceName(stem);
        const auto length = key.size();
        for (auto suffix : {".rct", ".rc8", ".bmp", ".png", ".jpg", ".jpeg", ".webp"}) {
            key.resize(length);
            if (lookup(key.append(suffix))) return true;
        }
        return false;
    }
    Bytes read(const string &name, u32 limit = 32u << 20) const {
        auto f = find(name);
        return f ? f->read(limit) : Bytes{};
    }
    string config(const string &name) const {
        auto b = read(name, 1u << 20);
        if (b.empty())
            return {};
        string_view raw(reinterpret_cast<const char *>(b.data()), b.size());
        if (raw.starts_with("\xef\xbb\xbf"))
            return string(raw.substr(3));
        return utf8(raw);
    }
};
} // namespace ocha::playback

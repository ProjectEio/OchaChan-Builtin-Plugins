#pragma once
#include "typeset.hpp"
#include "bitmap.hpp"
#include "slots.hpp"
#include <array>

namespace supernekox {
inline bool decodeString(string_view raw, string &out) {
    if (raw.size() > 8192 || raw.find_first_of("\r\n\x1c\x1d\x1e") != string_view::npos)
        return false;
    out = utf8(raw);
    return out.find("\xef\xbf\xbd") == string::npos && out.find('\0') == string::npos;
}

struct Module {
    Bytes bytes;
    size_t first = 0, last = 0;
    int width = 800, height = 600;
    string title;
    map<size_t, string> strings;
    // Each command records its consumed byte range. A subsequent jump must
    // not reinterpret a parameter, an expression or an inline address table.
    mutable map<size_t, size_t> extents;
    bool address(size_t pc) const { return first <= pc && pc < last; }
    bool boundary(size_t start, size_t end) const {
        if (!address(start) || end <= start || end > last)
            return false;
        auto it = extents.lower_bound(start);
        if (it != extents.end() && it->first == start)
            return it->second == end;
        if (it != extents.end() && it->first < end)
            return false;
        if (it != extents.begin() && prev(it)->second > start)
            return false;
        extents.emplace_hint(it, start, end);
        return true;
    }
    bool parse(Bytes input) {
        if (input.size() < 10 || input.size() > 65535 || memcmp(input.data(), "SNX", 3))
            return false;
        size_t table = le16(input.data() + 3);
        if (table < 6 || table + 3 >= input.size() || input[table - 1] != 'X')
            return false;
        // Linked configuration fields precede X. Every link is absolute.
        set<unsigned> keys;
        for (size_t i = 5; i < table - 1;) {
            if (i + 3 > table - 1 || !keys.insert(input[i]).second)
                return false;
            size_t next = le16(input.data() + i + 1);
            if (next <= i + 3 || next >= table)
                return false;
            const u8 *arg = input.data() + i + 3;
            size_t size = next - i - 3;
            switch (input[i]) {
            case 'N':
            case 'P': {
                if (size != 4)
                    return false;
                int w = le16(arg), h = le16(arg + 2);
                if (!w || !h || w > 8192 || h > 8192)
                    return false;
                if (input[i] == 'P' || !keys.contains('P')) {
                    width = w;
                    height = h;
                }
                break;
            }
            case 'T':
            case 'M':
            case 'C':
            case 'E': {
                if (size < 3 || arg[0] != '"' || arg[size - 1] != 0)
                    return false;
                string value;
                if (!decodeString(string_view(reinterpret_cast<const char *>(arg), size - 1),
                                  value))
                    return false;
                if (input[i] == 'T') {
                    if (value.size() < 3 || value.back() != '"')
                        return false;
                    title = value.substr(1, value.size() - 2);
                }
                break;
            }
            case 'D':
            case 'B':
            case 'F':
            case 'I':
            case 'W':
            case 'L':
            case 'S':
            case 'V':
            case 'Q':
                if (size != 2)
                    return false;
                break;
            default:
                return false;
            }
            i = next;
        }
        first = table + 2;
        size_t pool = le16(input.data() + table);
        if (pool <= first + 1 || pool > input.size() || input[pool - 1] != 0xff)
            return false;
        last = pool - 1;
        for (size_t pos = pool; pos < input.size();) {
            auto end = std::find(input.begin() + pos, input.end(), u8(0));
            if (end == input.end())
                return false;
            size_t size = size_t(end - (input.begin() + pos));
            string value;
            if (!decodeString(string_view(reinterpret_cast<const char *>(input.data() + pos), size),
                              value))
                return false;
            strings.emplace(pos - pool, std::move(value));
            pos += size + 1;
        }
        bytes = std::move(input);
        return true;
    }
};

struct Cursor {
    const Module &module;
    size_t pos;
    bool valid = true;
    unsigned byte() {
        if (!valid || pos >= module.last) {
            valid = false;
            return 0;
        }
        return module.bytes[pos++];
    }
    unsigned word() {
        unsigned lo = byte();
        return lo | (byte() << 8);
    }
};

struct Player;
struct Program : Resources, Typeset {
    shared_ptr<const Player> checkpoint;
    Module boot;
    SlotBank slots;
    bool interactive=false;
    u32 bootHash=0;
    map<string, ocha::pack::MountedPack> archives;
    // Only members explicitly addressed by SNX commands are loaded.
    using Key = pair<string, int>;
    mutable map<Key, Module> scripts;
    mutable map<Key, vector<string>> records;
    mutable size_t loaded = 0;
    mutable map<Key,weak_ptr<const Image>> pictures;
    Bitmap picture(const Key &key) const {
        if (auto it=pictures.find(key);it!=pictures.end())
            if (auto img=it->second.lock()) return img;
        auto file=archives.find(key.first);
        Bytes bytes;
        if(file==archives.end() || key.second<0 ||
            !readMember(file->second,key.second,bytes)) return {};
        auto img=bitmap(bytes);
        if(img) pictures[key]=img;
        return img;
    }
    mutable string error;
    bool parse(Bytes input) {
        Bytes data;
        if (input.size() >= 3 && !memcmp(input.data(), "SNX", 3))
            data = std::move(input);
        else if (!unpackSnx(input, data))
            return false;
        fingerprint = bootHash = ocha::runtime::fnv1a(data.data(), u32(data.size()));
        return boot.parse(std::move(data));
    }
    bool fetch(const Key &key, Bytes &data) const {
        auto file = archives.find(key.first);
        if (file == archives.end() || key.second < 0 ||
            !readSlot(file->second, size_t(key.second), data, 65535) ||
            data.size() > (32u << 20) - loaded || scripts.size() + records.size() >= 2048)
            return false;
        loaded += data.size();
        return true;
    }
    const Module *script(const Key &key) const {
        if (auto it = scripts.find(key); it != scripts.end())
            return &it->second;
        Bytes data;
        Module module;
        if (!fetch(key, data) || !module.parse(std::move(data)))
            return nullptr;
        return &scripts.emplace(key, std::move(module)).first->second;
    }
    const vector<string> *table(const Key &key) const {
        if (auto it = records.find(key); it != records.end())
            return &it->second;
        Bytes data;
        if (!fetch(key, data) || data.empty() || data.back())
            return nullptr;
        string_view part(reinterpret_cast<const char *>(data.data()), data.size());
        vector<string> rows;
        while (!part.empty()) {
            size_t n = part.find('\0');
            string value;
            if (n == string_view::npos || rows.size() >= 8192 ||
                !decodeString(part.substr(0, n), value))
                return nullptr;
            rows.push_back(std::move(value));
            part.remove_prefix(n + 1);
        }
        return &records.emplace(key, std::move(rows)).first->second;
    }
    void finishFingerprint() {
        fingerprint=bootHash;
        auto mix = [&](u8 v) { fingerprint = (fingerprint ^ v) * 16777619u; };
        auto addKey = [&](const Key &key) {
            for (u8 c : key.first)
                mix(c);
            mix(0);
            for (unsigned i = 0; i < 32; i += 8)
                mix(u8(u32(key.second) >> i));
        };
        for(const auto &[name,pack]:archives){
            addKey({name,int(pack.entries.size())});
            for(const auto &e:pack.entries) {
                for(unsigned n=0;n<32;n+=8) {
                    mix(u8(e.offset>>n));mix(u8(e.size>>n));
                }
            }
        }
        // A windowed script can visit other modules at any time. The save
        // identity must not depend on which assets the caller has cached.
        if(interactive)return;
        for (auto &[key, unit] : scripts) {
            addKey(key);
            for (u8 c : unit.bytes)
                mix(c);
        }
        for (auto &[key, rows] : records) {
            addKey(key);
            for (auto &row : rows) {
                for (u8 c : row)
                    mix(c);
                mix(0);
            }
        }
    }
};
} // namespace supernekox

#pragma once
#include "resources.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <map>
#include <filesystem>

namespace pvzfex {
// Import-time data only. Keep the Win32 file format out of the CPU and renderer.
struct Image {
    using U = uint32_t;
    struct Binding {
        U offset, id;
    };
    U base = 0, entry = 0;
    std::vector<unsigned char> bytes;
    std::vector<Resource> resources;
    std::vector<Binding> bindings;
    std::vector<std::string> missing;
    static constexpr U limit = 64u << 20;
    static constexpr const char *api[] = {
#define IMPORT(lib, name, arity) #lib "!" #name,
#include "imports.inc"
#undef IMPORT
#define STRING_OP(op, n, name, a, w)                                                                         \
    "msvcp90!" name "?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@" a,
#define FREE_OP(op, a, w) "msvcp90!" a,
#define MEMBER_OP(op, n, a, w) "msvcp90!" a,
#include "msvc90.inc"
#undef STRING_OP
#define STRING_OP(op, n, name, a, w)                                                                         \
    "msvcp90!" name "?$basic_string@_WU?$char_traits@_W@std@@V?$allocator@_W@2@@std@@" w,
#define FREE_OP(op, a, w) "msvcp90!" w,
#define MEMBER_OP(op, n, a, w) "msvcp90!" w,
#include "msvc90.inc"
#undef STRING_OP
    };

    struct Module {
        U address, init;
    };
    std::vector<Module> modules;
    std::map<std::string, U> exports;

    // Only link the two optional, same-folder game components. Their bytes
    // remain guest data: neither library is ever handed to the native loader.
    bool gameLibraries(const std::string &directory) {
        if (directory.empty())
            return true;
        for (const char *file : {"DynamicContentLib.dll", "XLayout.dll"}) {
            std::string prefix = file;
            prefix.resize(prefix.size() - 4);
            for (char &c : prefix)
                if (c >= 'A' && c <= 'Z')
                    c += 'a' - 'A';
            prefix += "!";
            if (std::none_of(missing.begin(), missing.end(),
                             [&](const auto &symbol) { return symbol.starts_with(prefix); }))
                continue;
            auto path = std::filesystem::path(directory) / file;
            std::error_code ec;
            if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(path, ec)))
                continue;
            FILE *f = std::fopen(path.string().c_str(), "rb");
            if (!f)
                continue;
            Image lib;
            U pos = (bytes.size() + 65535u) & ~65535u;
            bool ok = lib.load(f, base + pos);
            std::fclose(f);
            if (!ok || pos > limit || lib.bytes.size() > limit - pos ||
                lib.missing.size() + missing.size() > 8192)
                return false;
            modules.push_back({base + pos, base + pos + lib.entry});
            bytes.resize(pos);
            bytes.insert(bytes.end(), lib.bytes.begin(), lib.bytes.end());
            auto out = bindings.begin();
            for (auto item : bindings) {
                U idx = item.id - 0x80000000u;
                if (idx < missing.size() && missing[idx].starts_with(prefix)) {
                    auto it = lib.exports.find(missing[idx].substr(prefix.size()));
                    if (it != lib.exports.end()) {
                        U ptr = it->second;
                        if (item.offset > pos - 4)
                            return false;
                        std::memcpy(bytes.data() + item.offset, &ptr, 4);
                        continue;
                    }
                }
                *out++ = item;
            }
            bindings.erase(out, bindings.end());
            for (auto [off, id] : lib.bindings)
                bindings.push_back({pos + off, id >= 0x80000000u ? id + U(missing.size()) : id});
            missing.insert(missing.end(), lib.missing.begin(), lib.missing.end());
        }
        return true;
    }

    bool load(FILE *file, U target = 0) {
        if (!file || fseek(file, 0, SEEK_END))
            return false;
        long size = ftell(file);
        if (size < 24 || size > limit || fseek(file, 0, SEEK_SET))
            return false;
        std::vector<unsigned char> raw(size);
        if (fread(raw.data(), 1, size, file) != size_t(size))
            return false;
        auto get = [](const auto &v, U i, U n = 4) {
            U val = 0;
            if (i <= v.size() && n <= v.size() - i)
                std::memcpy(&val, v.data() + i, n);
            return val;
        };
        if (!std::memcmp(raw.data(), "OCHA386\1", 8)) {
            if (target)
                return false;
            base = get(raw, 8);
            entry = get(raw, 12);
            U n = get(raw, 20);
            if (!n || n > 8192 || raw.size() != 24 + 8 * n + uint64_t(get(raw, 16)))
                return false;
            bindings.resize(n);
            std::memcpy(bindings.data(), raw.data() + 24, 8 * n);
            bytes.assign(raw.begin() + 24 + 8 * n, raw.end());
            return true;
        }
        U pe = get(raw, 60);
        if (get(raw, 0, 2) != 0x5a4d || pe < 64 || pe > raw.size() || raw.size() - pe < 136 ||
            get(raw, pe) != 0x4550 || get(raw, pe + 4, 2) != 0x14c ||
            (get(raw, pe + 22, 2) & 0x2002) != (target ? 0x2002u : 2u))
            return false;
        U opt = pe + 24, optional = get(raw, pe + 20, 2), sections = get(raw, pe + 6, 2);
        if (get(raw, opt, 2) != 0x10b || optional < 112 || !sections || sections > 96 ||
            opt + optional + 40 * sections > raw.size())
            return false;
        U ndir = get(raw, opt + 92);
        if (ndir < 2 || ndir > (optional - 96) / 8)
            return false;
        for (U i : {9u, 13u, 14u})
            if (ndir > i && get(raw, opt + 96 + 8 * i))
                return false;
        base = get(raw, opt + 28);
        entry = get(raw, opt + 16);
        U length = get(raw, opt + 56), head = get(raw, opt + 60);
        if (length > limit || entry >= length || head > length || head > raw.size() ||
            head < opt + optional + 40 * sections)
            return false;
        bytes.resize(length);
        std::memcpy(bytes.data(), raw.data(), head);
        bool code = false;
        U last = head;
        for (U i = 0; i < sections; ++i) {
            U s = opt + optional + 40 * i, va = get(raw, s + 12), n = get(raw, s + 16),
              pos = get(raw, s + 20);
            U vs = std::max(n, get(raw, s + 8));
            if (va < last || va > length || vs > length - va || pos > raw.size() || n > raw.size() - pos)
                return false;
            last = va + vs;
            if (entry >= va && entry - va < n && (get(raw, s + 36) & 0x20000000))
                code = true;
            if (n)
                std::memcpy(bytes.data() + va, raw.data() + pos, n);
        }
        if (ndir > 2 && !indexResources(resources, bytes, get(raw, opt + 112), get(raw, opt + 116), get))
            return false;
        U desc = get(raw, opt + 104), count = get(raw, opt + 108);
        if (!code || desc < head || desc > length || count > length - desc || count > 65536)
            return false;
        auto name = [&](U p) -> std::string {
            if (p >= length)
                return {};
            auto a = reinterpret_cast<const char *>(bytes.data() + p);
            auto z = static_cast<const char *>(memchr(a, 0, std::min<U>(length - p, 512)));
            return z ? std::string(a, z) : std::string{};
        };
        if (target) {
            if (ndir < 6)
                return false;
            U dir = get(raw, opt + 96), dirSize = get(raw, opt + 100);
            if (dirSize < 40 || dir > length || dirSize > length - dir)
                return false;
            U num = get(bytes, dir + 20), n = get(bytes, dir + 24), table = get(bytes, dir + 28),
              names = get(bytes, dir + 32), ordinals = get(bytes, dir + 36);
            if (n > 8192 || num > 8192 || uint64_t(table) + num * 4 > length ||
                uint64_t(names) + n * 4 > length || uint64_t(ordinals) + n * 2 > length)
                return false;
            for (U i = 0; i < n; ++i) {
                U id = get(bytes, ordinals + 2 * i, 2);
                if (id >= num)
                    return false;
                U value = get(bytes, table + 4 * id);
                if (value < head || value >= length || (value >= dir && value - dir < dirSize))
                    continue;
                exports.emplace(name(get(bytes, names + 4 * i)), target + value);
            }
            U pos = get(raw, opt + 136), total = get(raw, opt + 140);
            if (pos > length || !total || total > length - pos)
                return false;
            for (U end = pos + total; pos < end;) {
                if (end - pos < 8)
                    return false;
                U page = get(bytes, pos), len = get(bytes, pos + 4);
                if (page >= length || len < 8 || len % 2 || len > end - pos)
                    return false;
                for (U j = 8; j < len; j += 2) {
                    U item = get(bytes, pos + j, 2), kind = item >> 12;
                    if (!kind)
                        continue;
                    U where = page + (item & 4095);
                    if (kind != 3 || where < head || where > length - 4)
                        return false;
                    U value = get(bytes, where) + target - base;
                    std::memcpy(bytes.data() + where, &value, 4);
                }
                pos += len;
            }
            base = target;
        }
        for (U end = desc + count; desc + 20 <= end; desc += 20) {
            U iat = get(bytes, desc + 16), dll = get(bytes, desc + 12), lookup = get(bytes, desc);
            if (!iat && !dll && !lookup)
                return !bindings.empty();
            if (!lookup)
                lookup = iat;
            std::string lib = name(dll);
            if (lib.empty() || iat < head || lookup < head)
                return false;
            for (char &c : lib)
                if (c >= 'A' && c <= 'Z')
                    c += 'a' - 'A';
            if (lib.ends_with(".dll"))
                lib.resize(lib.size() - 4);
            for (;; iat += 4, lookup += 4) {
                if (lookup > length - 4 || iat > length - 4)
                    return false;
                U ref = get(bytes, lookup);
                if (!ref)
                    break;
                if (bindings.size() >= 8192)
                    return false;
                auto symbol = ref & 0x80000000 ? "#" + std::to_string(ref & 65535) : name(ref + 2);
                if (symbol.empty())
                    return false;
                // MSVC x86 operator new and delete use the same single-argument CRT heap ABI.
                if (lib == "msvcr90") {
                    if (symbol == "??2@YAPAXI@Z" || symbol == "??_U@YAPAXI@Z")
                        symbol = "malloc";
                    if (symbol == "??3@YAXPAX@Z" || symbol == "??_V@YAXPAX@Z")
                        symbol = "free";
                }
                if (lib == "wsock32" && (ref & 0x80000000)) {
                    switch (ref & 65535) {
                    case 115:
                        symbol = "WSAStartup";
                        break;
                    case 11:
                        symbol = "inet_addr";
                        break;
                    case 52:
                        symbol = "gethostbyname";
                        break;
                    }
                }
                if (lib == "oleaut32" && (ref & 0x80000000)) {
                    switch (ref & 65535) {
                    case 2:
                        symbol = "SysAllocString";
                        break;
                    case 3:
                        symbol = "SysReAllocString";
                        break;
                    case 4:
                        symbol = "SysAllocStringLen";
                        break;
                    case 5:
                        symbol = "SysReAllocStringLen";
                        break;
                    case 6:
                        symbol = "SysFreeString";
                        break;
                    case 7:
                        symbol = "SysStringLen";
                        break;
                    case 8:
                        symbol = "VariantInit";
                        break;
                    case 16:
                        symbol = "SafeArrayDestroy";
                        break;
                    case 19:
                        symbol = "SafeArrayGetUBound";
                        break;
                    case 20:
                        symbol = "SafeArrayGetLBound";
                        break;
                    case 23:
                        symbol = "SafeArrayAccessData";
                        break;
                    case 24:
                        symbol = "SafeArrayUnaccessData";
                        break;
                    case 25:
                        symbol = "SafeArrayGetElement";
                        break;
                    case 9:
                        symbol = "VariantClear";
                        break;
                    case 38:
                        symbol = "SafeArrayDestroyDescriptor";
                        break;
                    case 411:
                        symbol = "SafeArrayCreateVector";
                        break;
                    case 149:
                        symbol = "SysStringByteLen";
                        break;
                    case 150:
                        symbol = "SysAllocStringByteLen";
                        break;
                    }
                }
                auto full = (lib == "gdi42" ? "gdi32" : lib) + "!" + symbol;
                auto match = std::find(std::begin(api), std::end(api), full);
                U id = match - std::begin(api);
                if (match == std::end(api)) {
                    id = 0x80000000u + missing.size();
                    missing.push_back(full);
                }
                bindings.push_back({iat, id});
            }
        }
        return false;
    }
};
} // namespace pvzfex

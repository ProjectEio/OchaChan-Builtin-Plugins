#pragma once
#include "ocha.h"
#include "runtime/io.hpp"
#include <map>
#include <string>
#include <vector>

namespace pvz {
using namespace ocha::runtime;
using std::string;

inline constexpr char pakHeader[] = "\x37\xbd\x37\x4d\xf7\xf7\xf7\xf7";

inline string fold(string name) {
    for (char &c : name) c = lowerChar(c);
    return name;
}

// Match game names, never pick an arbitrary installer, trainer or launcher
// just because its directory also contains PopCap resources.
inline int gameName(string name) {
    if (!name.ends_with(".exe")) return 0;
    name.resize(name.size() - 4);
    const auto end = name.find_last_not_of("0123456789.v -_");
    if (end != name.npos) name.resize(end + 1);
    for (const char *base : {"plantsvszombies", "plants vs zombies", "plants vs. zombies",
                             "植物大战僵尸", "pvz", ""}) {
        if (!name.starts_with(base)) continue;
        auto suffix = name.substr(strlen(base));
        suffix.erase(0, suffix.find_first_not_of(" -_"));
        if (suffix.starts_with('(') && suffix.ends_with(')'))
            suffix = suffix.substr(1, suffix.size() - 2);
        if (suffix.starts_with("（") && suffix.ends_with("）"))
            suffix = suffix.substr(3, suffix.size() - 6);
        if (suffix == "屑版" || suffix == "屑版重置" || suffix == "非常屑版" || suffix == "非常屑" ||
            suffix == "屑版重制") return 2;
        if (*base && (suffix.empty() || suffix == "原版" || suffix == "goty" ||
                      suffix == "年度版" || suffix == "中文版")) return 1;
    }
    return 0;
}

// Some archives ship both 非常屑1.3.exe and 非常屑1.36.exe. Compare
// numeric components independently of ZIP order and directory enumeration.
inline std::vector<unsigned> version(const string &name) {
    std::vector<unsigned> parts;
    auto pos = name.find_first_of("0123456789");
    while (pos < name.size() && name[pos] >= '0' && name[pos] <= '9') {
        unsigned part = 0;
        do {
            if (part >= 100000000) return {};
            part = part * 10 + name[pos++] - '0';
        } while (pos < name.size() && name[pos] >= '0' && name[pos] <= '9');
        parts.push_back(part);
        if (pos == name.size() || name[pos++] != '.') break;
    }
    return parts;
}

// Check the PE/COFF header, machine, executable flag and section table.
// MZ alone also matches installers, DLLs and 64-bit programs.
inline bool executable(const string &path) {
    FILE *f = openBinary(path.c_str(), "rb");
    if (!f) return false;
    u8 dos[64], pe[24 + 96];
    auto read = [&](u32 offset, auto &bytes) {
        return seekOffset(f, offset, SEEK_SET) && fread(bytes, 1, sizeof(bytes), f) == sizeof(bytes);
    };
    const auto size = seekOffset(f, 0, SEEK_END) ? tellOffset(f) : 0;
    bool valid = read(0, dos) && !memcmp(dos, "MZ", 2);
    const u64 pos = valid ? le(dos + 60) : 0;
    valid = pos >= sizeof(dos) && pos + sizeof(pe) <= size && read(u32(pos), pe) &&
            !memcmp(pe, "PE\0\0", 4) && le16(pe + 4) == 0x14c &&
            (le16(pe + 22) & 0x2002) == 2 && le16(pe + 24) == 0x10b &&
            le16(pe + 20) >= 96 && le16(pe + 6) && le16(pe + 6) <= 96 &&
            pos + 24 + le16(pe + 20) + le16(pe + 6) * 40 <= size;
    fclose(f);
    return valid;
}

struct Files {
    string pak, manifest, strings, exe;
    int edition = 0;
    bool valid = false;
};

struct Detection {
    int onParse(ocha_session h) {
        const string data = string(ocha_data_dir(h)) + "/";
        std::map<string, Files> roots;
        for (auto query : {".exe", "main.pak", "resources.xml", "lawnstrings.txt"}) {
            auto list = ocha_list_files(h, query);
            char file[1025];
            while (ocha_next_path(&list, file, sizeof(file)) > 0) {
                if (!ocha_valid_path(file)) continue;
                const string path(file);
                auto slash = path.rfind('/') + 1;
                const auto name = fold(path.substr(slash));
                auto dir = path.substr(0, slash);
                if (name == "main.pak") {
                    u8 head[sizeof(pakHeader) - 1];
                    FILE *f = openBinary((data + path).c_str(), "rb");
                    if (!f) continue;
                    if (fread(head, 1, sizeof(head), f) == sizeof(head) &&
                        !memcmp(head, pakHeader, sizeof(head)) &&
                        seekOffset(f, 0, SEEK_END) && tellOffset(f) >= 4096)
                        roots[dir].pak = path;
                    fclose(f);
                } else if (name == "resources.xml" || name == "lawnstrings.txt") {
                    if (dir.empty()) continue;
                    const auto parent = dir.substr(0, dir.size() - 1);
                    const auto start = parent.rfind('/') + 1;
                    if (fold(parent.substr(start)) != "properties") continue;
                    auto &set = roots[dir.substr(0, start)];
                    char buf[4096];
                    FILE *f = openBinary((data + path).c_str(), "rb");
                    if (!f) continue;
                    const auto n = fread(buf, 1, sizeof(buf), f);
                    fclose(f);
                    if (name == "lawnstrings.txt" && n) set.strings = path;
                    if (name == "resources.xml" &&
                        fold(string(buf, n)).find("<resourcemanifest") != string::npos)
                        set.manifest = path;
                } else if (int edition = gameName(name)) {
                    auto &set = roots[dir];
                    const bool valid = executable(data + path);
                    const bool preferred = edition != set.edition ? edition > set.edition :
                        version(name) > version(set.exe.substr(slash));
                    if (valid != set.valid ? valid : preferred) {
                        set.exe = path;
                        set.edition = edition;
                        set.valid = valid;
                    }
                }
            }
        }
        // Keep EXEs and data in the same game root even with nested ZIPs.
        int best = 0;
        const char *reason = nullptr;
        for (const auto &[dir, set] : roots) {
            const bool loose = !set.manifest.empty() && !set.strings.empty();
            const bool resources = loose || !set.pak.empty();
            if (!set.edition && !loose) continue;
            if (!set.valid && !resources) continue;
            const int score = (set.valid && resources ? 10 : set.valid ? 5 : 1) + set.edition;
            if (score <= best) continue;
            best = score;
            const bool mod = set.edition == 2 || dir.find("屑版") != string::npos ||
                             strstr(ocha_get(h, OCHA_FIELD_TITLE), "屑版");
            const auto &resource = set.pak.empty() ? set.manifest : set.pak;
            ocha_set_entry(h, set.exe.empty() ? resource.c_str() : set.exe.c_str(),
                           "FEXCore / ARM64", mod ? "植物大战僵尸屑版" : "植物大战僵尸",
                           resource.c_str());
            ocha_set(h, OCHA_FIELD_BINARY, set.exe.c_str());
            if (!set.valid) reason = "请保留同目录的 32 位 Windows 游戏主程序（EXE）";
            else if (!resources) reason = "请保留同目录的完整 main.pak 或解包后的 properties 和游戏资源";
            else reason = nullptr;
        }
        if (!best) return OCHA_DECLINED;
        if (reason) return ocha_index_only(h, reason);
#ifdef __ANDROID__
        if (sysconf(_SC_PAGESIZE) != 4096) return ocha_index_only(h, "FEX 直通版需要 4 KiB 系统页");
        return OCHA_READY;
#else
        return ocha_index_only(h, "请在 Android ARM64 上使用 FEX 直通插件");
#endif
    }
};
} // namespace pvz

#pragma once
#include "formats.hpp"
#include "runtime/io.hpp"
#include <string>
#include <vector>

namespace reallive {
using namespace ocha::runtime;
using std::string;
using std::vector;

inline string folded(string s) {
    for (char &c : s) c = lowerChar(c);
    return s;
}

// RealLive stores 10,000 (offset, size) pairs before the scenario bodies.
// Verify every extent and the requested start scene before entering the VM.
inline bool checkScenes(FILE *f, u32 start, u32 &version) {
    constexpr size_t tableSize = 10000 * 8;
    if (!seekOffset(f, 0, SEEK_END)) return false;
    const auto size = tellOffset(f);
    vector<u8> index(tableSize);
    if (size <= tableSize || !seekOffset(f, 0, SEEK_SET) ||
        fread(index.data(), 1, tableSize, f) != tableSize) return false;
    u32 entry = 0;
    for (u32 i = 0; i < 10000; ++i) {
        auto *record = index.data() + 8 * i;
        const u32 offset = le(record), length = le(record + 4);
        if (!length && !offset) continue;
        if (offset < tableSize || length <= 0x1d0 || u64(offset) + length > size) return false;
        if (i == start) entry = offset;
    }
    u8 head[8];
    if (!entry || !seekOffset(f, entry, SEEK_SET) || fread(head, 1, 8, f) != 8 ||
        le(head) != 0x1d0) return false;
    version = le(head + 4);
    return version == 10002 || version == 110002 || version == 1110002;
}

inline bool config(FILE *f, u32 &start) {
    bool disk = false;
    char line[4096];
    start = 0;
    while (fgets(line, sizeof(line), f)) {
        const string text = folded(line);
        auto key = text.find_first_not_of(" \t");
        if (key == string::npos || text[key] != '#') continue;
        auto end = text.find_first_of(" \t=", key);
        if (end == string::npos) continue;
        auto eq = text.find_first_not_of(" \t", end);
        if (eq == string::npos || text[eq] != '=') continue;
        auto val = text.find_first_not_of(" \t\r\n", eq + 1);
        if (val == string::npos) continue;
        auto field = text.substr(key, end - key);
        if (field == "#diskmark") disk = true;
        if (field != "#seen_start") continue;
        if (text[val] < '0' || text[val] > '9') return false;
        auto number = strtoul(text.c_str() + val, nullptr, 10);
        if (number >= 10000) return false;
        start = u32(number);
    }
    return disk && !ferror(f);
}

struct Player {
    static int onParse(ocha_session h) {
        const string base = string(ocha_data_dir(h)) + "/";
        const char *scenes = ocha_list_files(h, "seen.txt");
        char file[1025], configPath[1025];
        while (ocha_next_path(&scenes, file, sizeof(file)) > 0) {
            const string path(file);
            const string dir = path.substr(0, path.rfind('/') + 1);
            if (!ocha_valid_path(file) || folded(path.substr(dir.size())) != "seen.txt") continue;
            const char *configs = ocha_list_files(h, "gameexe.ini");
            while (ocha_next_path(&configs, configPath, sizeof(configPath)) > 0) {
                const string name(configPath);
                if (!ocha_valid_path(configPath) || !name.starts_with(dir) ||
                    folded(name.substr(dir.size())) != "gameexe.ini") continue;
                FILE *ini = openBinary((base + name).c_str(), "rb");
                if (!ini) continue;
                u32 start = 0, version = 0;
                bool valid = config(ini, start);
                fclose(ini);
                if (!valid) continue;
                FILE *archive = openBinary((base + path).c_str(), "rb");
                if (!archive) continue;
                valid = checkScenes(archive, start, version);
                fclose(archive);
                if (!valid) continue;
                ocha_set_entry(h, file, "RLVM", "RealLive", configPath);
                ocha_set(h, OCHA_FIELD_VERSION, std::to_string(version).c_str());
                if (!ocha_lib_path(h, "librlvm.so") || !ocha_lib_path(h, "libc++_shared.so"))
                    return ocha_index_only(h, "需要包含 RealLive 运行库的 Android 版 Ocha");
                return OCHA_READY;
            }
        }
        return ocha_index_only(h, "请检查同目录的 Gameexe.ini、Seen.txt 和起始场景");
    }

    static int onStart(ocha_session h, ocha_event) {
        return ocha_open_player(h, ocha_get(h, OCHA_FIELD_ENTRY));
    }
};
} // namespace reallive

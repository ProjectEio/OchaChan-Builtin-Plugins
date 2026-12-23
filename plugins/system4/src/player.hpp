#pragma once
#include "ain.hpp"
#include "formats.hpp"

namespace system4 {
#include "system4_charset.inc"

inline string decode(const string &raw, bool japanese) {
    string out;
    for (size_t i = 0; i < raw.size(); ++i) {
        unsigned c = u8(raw[i]);
        if (c < 128) {
            out += char(c);
            continue;
        }
        if (japanese && c >= 0xa1 && c <= 0xdf) {
            c += 0xff61 - 0xa1;
        } else {
            if (c < 0x81 || c > 0xfe || ++i == raw.size())
                return {};
            const unsigned trail = u8(raw[i]);
            if (trail < 0x40 || trail > 0xfe)
                return {};
            c = (japanese ? cp932 : gbk)[c - 0x81][trail - 0x40];
            if (!c || c == 0xfffd)
                return {};
        }
        if (c >= 0x800) {
            out += char(0xe0 | c >> 12);
            out += char(0x80 | ((c >> 6) & 63));
        } else {
            out += char(0xc0 | c >> 6);
        }
        out += char(0x80 | (c & 63));
    }
    return out;
}

inline string codeName(const Bytes &ini) {
    if (ini.empty() || std::find(ini.begin(), ini.end(), 0) != ini.end())
        return {};
    string text(ini.begin(), ini.end());
    size_t pos = text.starts_with("\xef\xbb\xbf") ? 3 : 0;
    while (pos < text.size()) {
        size_t end = text.find_first_of("\r\n", pos);
        auto line = text.substr(pos, end - pos);
        size_t p = line.find_first_not_of(" \t");
        if (p != string::npos && !line.compare(p, 8, "CodeName")) {
            p = line.find_first_not_of(" \t", p + 8);
            if (p != string::npos && line[p] == '=') {
                p = line.find_first_not_of(" \t", p + 1);
                if (p == string::npos || line[p] != '"')
                    return {};
                auto last = line.find('"', p + 1);
                return last == string::npos ? string{} : line.substr(p + 1, last - p - 1);
            }
        }
        if (end == string::npos)
            break;
        pos = end + 1;
    }
    return {};
}

inline string lower(string s) {
    for (char &c : s)
        c = lowerChar(c);
    return s;
}

// Match the actual indexed leaf, preserving case and byte spelling. A legacy
// Japanese name can have been unpacked on a Chinese Windows installation.
inline string locate(ocha_session h, const string &ini) {
    const string raw = codeName(read(string(ocha_data_dir(h)) + "/" + ini, 1 << 20));
    if (raw.empty() || raw.size() > 512)
        return {};
    const string dir = ini.substr(0, ini.rfind('/') + 1);
    const string variants[] = {raw, decode(raw, false), decode(raw, true)};
    string candidates[3];
    for (unsigned i = 0; i < 3; ++i) {
        auto name = lower(variants[i]);
        if (name.ends_with(".ain") && name.find_first_of("/\\:\r\n\t") == string::npos)
            candidates[i] = dir + name;
    }
    auto *list = openBinary((string(ocha_save_dir(h)) + "/index.tsv").c_str(), "rb");
    if (!list)
        return {};
    char row[1200];
    string found;
    unsigned best = 3;
    while (best && fgets(row, sizeof(row), list)) {
        auto *rel = strchr(row, '\t');
        if (!rel) continue;
        ++rel;
        rel[strcspn(rel, "\r\n")] = 0;
        string path(rel);
        if (!path.starts_with(dir) || path.size() <= dir.size())
            continue;
        const auto match = dir + lower(path.substr(dir.size()));
        for (unsigned i = 0; i < best; ++i) {
            if (match == candidates[i]) {
                found = path;
                best = i;
                break;
            }
        }
    }
    fclose(list);
    return found;
}

struct Player {
    static int onParse(ocha_session h) {
        const string entry = ocha_get(h, OCHA_FIELD_ENTRY);
        if (lower(entry).ends_with(".afa"))
            return ocha_index_only(h, "仅发现 AFA 资源，需要 AliceStart.ini 和对应的 AIN 主脚本");
        const string script = lower(entry).ends_with(".ini") ? locate(h, entry) : entry;
        if (script.empty())
            return ocha_index_only(h, "找不到 AliceStart.ini 的 CodeName 指定的 AIN 主脚本");
        const u32 v = version(string(ocha_data_dir(h)) + "/" + script);
        if (!v)
            return ocha_index_only(h, "AIN 主脚本损坏或版本不受支持");
        ocha_set(h, OCHA_FIELD_ENTRY, script.c_str());
        ocha_set(h, OCHA_FIELD_METADATA, entry.c_str());
        ocha_set(h, OCHA_FIELD_FORMAT, "AIN");
        ocha_set(h, OCHA_FIELD_VERSION, std::to_string(v).c_str());
        if (!ocha_lib_path(h, "libxsystem4.so") || !ocha_lib_path(h, "libSDL2.so"))
            return ocha_index_only(h, "需要包含 xsystem4 和 SDL2 的 Android 版 Ocha");
        ocha_set(h, OCHA_FIELD_RUNTIME, "xsystem4");
        return OCHA_READY;
    }

    static int onStart(ocha_session h, ocha_event) {
        return ocha_open_player(h, ocha_get(h, OCHA_FIELD_METADATA));
    }
};
} // namespace system4

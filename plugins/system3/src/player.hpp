#pragma once
#include "formats.hpp"
#include "package.hpp"

namespace system3 {
using namespace ocha::pack;

inline string lower(string s) {
    for (char &c : s) c = ocha::runtime::lowerChar(c);
    return s;
}

// System 1–3 DRI maps page one through a disk/link pair into a table of
// one-based 256-byte sectors. Reject a missing or out-of-volume first page.
inline bool firstPage(FILE *f, u64 size) {
    u8 h[4], link[2], page[3];
    if (size < 768 || !readExactAt(f, 0, h, 4)) return false;
    const u32 links = le16(h), data = le16(h + 2);
    if (links < 2 || data <= links || 256ull * data > size ||
        !readExactAt(f, 256ull * (links - 1), link, 2) || link[0] != 1 || !link[1])
        return false;
    const u32 offset = 2u * link[1];
    if (offset + 4 > 256u * (links - 1) || !readExactAt(f, offset, h, 4)) return false;
    const u32 begin = le16(h), end = le16(h + 2);
    return begin >= data && end > begin && 256ull * (end - 1) <= size &&
           readExactAt(f, 256ull * (begin - 1), page, 3) && page[2] && page[2] != 0x1a;
}

// An ALD resource volume on its own does not contain runnable scenario code.
inline bool scenario(FILE *f, u64 size) {
    MountedPack pack;
    if (!mountSystem3Ald(f, size, pack)) return false;
    const auto &file = pack.entries.front();
    u8 h[16];
    if (!lower(file.name).ends_with(".sco") || file.size <= sizeof(h) ||
        !readExactAt(f, file.offset, h, sizeof(h)) ||
        h[0] != 'S' || h[1] != '3' || h[2] < '5' || h[2] > '9' ||
        h[3] < '0' || h[3] > '9')
        return false;
    const u32 start = le(h + 4), length = le(h + 8);
    return start >= sizeof(h) && start < length && length <= file.size && le(h + 12) == 0;
}

struct Player {
    static int onParse(ocha_session h) {
        const string original = ocha_get(h, OCHA_FIELD_ENTRY);
        bool recognized = false;
        for (const bool legacy : {true, false}) {
            const char *list = ocha_list_files(h, legacy ? ".dat" : ".ald");
            char rel[1025];
            while (ocha_next_path(&list, rel, sizeof(rel)) > 0) {
                if (!ocha_valid_path(rel)) continue;
                const string path(rel);
                const string name = lower(path.substr(path.rfind('/') + 1));
                if (legacy ? name != "adisk.dat"
                           : name != "adisk.ald" && !name.ends_with("sa.ald") &&
                             !name.ends_with("sa_chs.ald"))
                    continue;
                recognized = true;
                auto *f = ocha::runtime::openBinary((string(ocha_data_dir(h)) + "/" + path).c_str(), "rb");
                if (!f) continue;
                const auto size = ocha::runtime::seekOffset(f, 0, SEEK_END)
                                      ? ocha::runtime::tellOffset(f) : 0;
                const bool ok = legacy ? firstPage(f, size) : scenario(f, size);
                fclose(f);
                if (!ok) continue;
                const char *runtime = legacy ? "system3" : "xsystem35";
                ocha_set_entry(h, rel, runtime, legacy ? "AliceSoft DRI" : "AliceSoft ALD", rel);
                if (!ocha_lib_path(h, "libSDL2.so") ||
                    !ocha_lib_path(h, legacy ? "libsystem3.so" : "libxsystem35.so"))
                    return ocha_index_only(h, "需要含 System 1–3.x 运行库的 Android 版 Ocha");
                return OCHA_READY;
            }
        }
        if (!recognized && !lower(original).ends_with("adisk.ald")) return OCHA_DECLINED;
        return ocha_index_only(h, "缺少可读取的 ADISK.DAT 首页或 ALD 主脚本卷");
    }

    static int onStart(ocha_session h, ocha_event) {
        return ocha_open_player(h, ocha_get(h, OCHA_FIELD_ENTRY));
    }
};
} // namespace system3

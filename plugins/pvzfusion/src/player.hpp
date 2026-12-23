#pragma once
#include "formats.hpp"
#include "runtime/io.hpp"

namespace ocha::pvzfusion {
struct Player {
    static bool starts(const char *root, const char *rel, unsigned long long size,
                       const char *header, unsigned n) {
        char path[4096];
        if (!runtime::joinPath(path, sizeof(path), root, rel) || n > 64) return false;
        auto *f = runtime::openBinary(path, "rb");
        if (!f) return false;
        char data[64]{};
        const bool ok = std::fread(data, 1, n, f) == n && !std::memcmp(data, header, n) &&
                        runtime::seekOffset(f, 0, SEEK_END) && runtime::tellOffset(f) == size;
        std::fclose(f);
        return ok;
    }

    int onParse(ocha_session env) {
        constexpr char exe[] = "PlantsVsZombiesRH.exe";
        const char *entry = ocha_get(env, OCHA_FIELD_ENTRY);
        if (!ocha_valid_path(entry)) return OCHA_DECLINED;
        auto *leaf = std::strrchr(entry, '/');
        if (std::strcmp(leaf ? leaf + 1 : entry, exe)) return OCHA_DECLINED;
        char path[4096];
        if (!runtime::joinPath(path, sizeof(path), ocha_data_dir(env), entry)) return OCHA_DECLINED;
        *std::strrchr(path, '/') = 0;
        if (!starts(path, exe, 666624, "MZ", 2) ||
            !starts(path, "PlantsVsZombiesRH_Data/app.info", 29, "LanPiaoPiao\nPlantsVsZombiesRH", 29) ||
            !starts(path, "GameAssembly.dll", 62642176, "MZ", 2) ||
            !starts(path, "UnityPlayer.dll", 31105872, "MZ", 2) ||
            !starts(path, "PlantsVsZombiesRH_Data/data.unity3d", 456324097,
                    "UnityFS\0\0\0\0\x08" "5.x.x\0" "2022.3.62f1c1\0", 32) ||
            !starts(path, "PlantsVsZombiesRH_Data/il2cpp_data/Metadata/global-metadata.dat",
                    14444160, "\xaf\x1b\xb1\xfa\x1f\0\0\0", 8))
            return ocha_index_only(env, "需要完整的电脑版融合版 4.2 原包和 v31 元数据");
        char boot[4096], config[512]{};
        if (!runtime::joinPath(boot, sizeof(boot), path, "PlantsVsZombiesRH_Data/boot.config") ||
            runtime::readFileAt(boot, 0, config, sizeof(config)-1) <= 0 ||
            !std::strstr(config, "build-guid=47572e0eada34f898e2fbbcb74e126f0"))
            return ocha_index_only(env, "融合版的 Unity 构建版本不匹配");
        ocha_set(env, OCHA_FIELD_VERSION, "4.2");
        ocha_set(env, OCHA_FIELD_FORMAT, "Unity 2022.3.62f1c1 · IL2CPP v31");
        return ocha_index_only(env, "已识别融合版 4.2。FEX 兼容层尚未实现 IL2CPP 初始化和 Windows 依赖，暂时无法启动");
    }
};
} // namespace ocha::pvzfusion

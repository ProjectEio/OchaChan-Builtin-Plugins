#pragma once
#include "gxp_fixture.hpp"
// Exercise registration and file reads in the actual packaged module. These cases
// never contribute to playable.tsv, even when every directory entry is valid.
static void testPackageImports(ocha::Engine &host, const fs::path &root) {
    auto file = [](string magic, size_t size, initializer_list<pair<size_t, unsigned>> words) {
        magic.resize(size);
        for (auto [at, value] : words)
            magic.replace(at, 4, native_scenarios::little(value));
        return magic;
    };
    unsigned cases = 0;
    auto check = [&](string id, string name, string bytes, string intact = "共 1 个条目",
                     string truncated = "资源包结构不完整") {
        ++cases;
        auto dir = root / id;
        put(dir / "title.txt", id);
        for (int i = 0; i < 2; ++i) {
            put(dir / "data" / name, bytes);
            put(dir / "index.tsv", to_string(bytes.size()) + "\t" + name + "\n");
            auto result = host.analyze(dir.string(), false);
            const auto &expected = i ? truncated : intact;
            if (result.find("engine_id\t" + id + "\n") == string::npos ||
                result.find("playable\tno\n") == string::npos ||
                result.find(expected) == string::npos) {
                cerr << dir << " expected " << expected << '\n' << result << endl;
                abort();
            }
            bytes.pop_back();
        }
    };
    check("activesoft", "pack.pak", file("ADPACK32", 81, {{12, 2}, {16, 'a'}, {44, 80}, {76, 81}}));
    check("caramelbox", "pack.bin",
          file("ARC4", 56, {{4, 0x10000}, {8, 8}, {12, 4}, {16, 1}, {20, 48}, {28, 52}, {36, 54}}),
          "文件头");
    check("caramelbox", "pack.bin",
          file("arc3", 33, {{8, 0x1000000}, {24, 0x20000000}, {28, 0x1000000}}), "文件头");
    check("cherry", "pack.pak",
          file("CHERRY PACK 2.0", 53, {{20, 1}, {24, 52}, {28, 'n'}, {48, 1}}),
          "没有可执行的 SCW 脚本", "GsWin 资源包目录或边界无效");
    check(
        "den", "pack.dat",
        file("DAF1", 51, {{4, 24}, {8, 1}, {16, 50}, {24, 26}, {28, 50}, {32, 1}, {46, 0x610000}}));
    auto record = file("", 54, {{0, 54}, {8, 1}, {12, 1}});
    record[52] = 'a';
    for (bool packed : {false, true}) {
        auto table = packed ? native_scenarios::storedZlib(record) : record;
        auto size = unsigned(table.size());
        auto header = file("DAF2", 48,
                           {{8, 1}, {16, size}, {20, 54}, {24, packed ? 1u : 0u}, {28, 48 + size}});
        check("den", "pack.dat", header + table + "X");
    }
    string list = "FILECMB-DATA-LIST-IN\na.dat\t48\t49\nLIST-END\n";
    list.resize(49, 'x');
    check("djsystem", "pack.dat", list);
    check("e3", "pack.cab",
          file("PackDat3", 281, {{8, 1}, {12, 'a'}, {268, 280}, {272, 1}, {276, 16}}));
    check("flyingshine", "pack.pd",
          file("PackPlus", 217, {{64, 1}, {72, 'a'}, {200, 216}, {208, 1}}),
          "PackPlus 目录共 1 项", "DSF PD 数据包目录损坏");
    check("gem", "pack.axr", file("AXRe", 17, {}), "文件头");
    check("giga", "pack.gxp", gxp_fixture::bundle({{u"sample.bin", "X"}}),
          "未找到 moacode.mwb", "GXP 资源目录或数据范围无效");
    check("ism", "pack.isa", file("ISM ARCHIVED", 49, {{12, 1}, {16, 'a'}, {32, 48}, {36, 1}}),
          "ISM 目录缺少有效的启动调用", "ISA 索引无效或不受支持");
    check("ism", "pack.isa",
          file("ISM ARCHIVED", 81, {{12, 0x10001}, {16, 'b'}, {68, 80}, {72, 1}}),
          "ISM 目录缺少有效的启动调用", "ISA 索引无效或不受支持");
    auto kpc = file("SCRPACK1", 65, {{8, 1}, {12, 32}, {32, 'a'}, {56, 64}, {60, 1}});
    for (size_t i = 32; i < 64; ++i)
        kpc[i] ^= 0x45;
    check("kscript", "pack.kpc", kpc);
    check("lambda", "pack.dat",
          file("CLS_FILELINK", 97, {{16, 1}, {24, 32}, {32, 'x'}, {76, 96}, {80, 1}}));
    check("nekopack", "pack.dat", file("NEKOPACK", 32, {{20, 8}}), "文件头");
    check("supernekox", "pack.gpc", file("Gpc7", 21, {{4, 1}, {8, 12}, {16, 1}}));
    check("taskforce", "pack.dat",
          file("tskforce", 281, {{8, 1}, {12, 'a'}, {268, 280}, {272, 16}, {276, 1}}));
    check("winters", "scr.ifp",
          file("IAGS_IFP_01     ", 49, {{16, 1}, {24, 32}, {32, 0x15}, {36, 48}, {40, 1}}),
          "ISD 表或指令损坏", "SCR.IFP 数据包损坏");
    check("winters", "scr.ifp",
          file("IAGS_IFP_01     ", 66,
               {{16, 1}, {24, 48}, {48, 0xb000c}, {52, 64}, {56, 1}, {60, 1}}),
          "缺少 0 号主脚本", "SCR.IFP 数据包损坏");
    check("xuse", "pack.xarc",
          file("XARC", 50, {{4, 1}, {8, 14}, {14, 0x41544144}, {38, 1}, {42, 1}, {46, 'x'}}),
          "CD3 没有启动入口", "XARC 或 MIKO 目录、边界或校验无效");
    cout << "PASS 17 package plugins, " << cases << " valid structures and " << cases
         << " truncations, all non-playable" << endl;
}

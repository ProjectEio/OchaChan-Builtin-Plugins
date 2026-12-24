#pragma once
namespace native_scenarios {
#include "xuse_fixture.hpp"
namespace xuse_fixture {
static string word(unsigned n) { return little(n).substr(0, 2); }
static string encode(string s) {
    for (char &c : s)
        c ^= 0x53;
    return s;
}
// Equivalent to the numbered scenario verified by yy487/VisualNoveltools
// (one scenario, three records, two links). The independent checksum vectors
// include malformed operands so integrity is not the only rejection tested.
static string scene(int bad = 0) {
    static const string checksum[] = {
        "\x3d\xec\x2c\xfa\x07\x82\x2a\x49\xff\x69\x33\xf0\x2d\x95\x1c\x58"s,
        "\x86\xad\x9b\xb7\x11\xb2\xc6\x49\x4e\xcb\x41\x14\x18\x14\x6a\x00"s,
        "\xb0\xdd\x6a\x40\x6a\x4c\xea\x81\x1b\x92\x6c\x96\x98\xce\x6c\x4b"s,
        "\x19\x12\xf5\x7f\x1f\x11\x1d\x92\x62\xb5\xcc\x37\x32\x89\x31\xf8"s};
    string table =
        little(1) + little(0) + little(48) + little(1) + little(1) + little(bad == 1 ? 71 : 72);
    string data, code;
    auto op = [&](unsigned k, unsigned mode, string arg) {
        code += word(k) + word(mode) + little(unsigned(data.size())) + little(0);
        data += arg;
    };
    auto record = [](initializer_list<string> lines) {
        string body = little(0) + little(unsigned(lines.size()));
        for (auto &s : lines)
            body += little(unsigned(s.size())) + encode(s);
        return little(0) + little(unsigned(body.size())) + body + little(4) + little(0);
    };
    for (int i = 0; i < 2; i++)
        op(0x46, 0,
           word(1) + word(i * 5 + 1) + word(bad == 2 ? 25 : 4) + little(0) + little(i) + little(0));
    op(bad == 3 ? 0x11 : 0x40, 0x13, record({"Guide", "East West"}));
    op(0x53, 0, {});
    op(0x41, 0x12, record({"Harbour"}));
    op(0x53, 0, {});
    op(0x40, 0x12, record({"Summit"}));
    op(0x53, 0, {});
    return "\xb5\xf6\xe9\xdc\x78\x11\x0a\x37\x95\xb4\x25\x95\x7c\x34\x95\xc9"s + string(16, 0) +
           string(260, 22) + little(2) + little(unsigned(code.size())) +
           little(unsigned(data.size())) + table + code + data + checksum[bad];
}
static string smk(int bad = 0) {
    string data, code;
    auto line = [&](unsigned op, initializer_list<string> parts) {
        code += word(bad == 1 ? 5 : op) + word(unsigned(parts.size() + 1)) +
                word(unsigned(parts.size())) + word(0);
        code += word(3) + word(0) + little(unsigned(data.size()));
        data += string(8, 0);
        for (auto &s : parts) {
            code +=
                word(5) + word(unsigned(s.size())) + little(bad == 2 ? 1 : unsigned(data.size()));
            data += encode(s);
        }
    };
    line(1, {"Morning"});
    line(0x3c, {"Traveller", "Train arrived"});
    const char *crc[] = {"\xd6\x4a", "\x2f\x2d", "\xd8\xb6"};
    return "SMK "s + little(65536) + string(24, 0) + little(unsigned(code.size())) +
           little(unsigned(data.size())) + "\xfc\xdc" + string(6, 0) + code + crc[bad] + data +
           "\x8c\x27";
}
static string xarc(const string &bytes) {
    return "XARC"s + little(1) + little(14) + word(0) + "DATA" + string(20, 0) + little(1) +
           little(unsigned(bytes.size())) + "a" + word(0) + bytes;
}
} // namespace xuse_fixture
static void playXuse(ocha::Engine &host, const fs::path &root) {
    using namespace xuse_fixture;
    for (int i = 0; i < 16; i++) {
        Game game(host, root / to_string(i));
        if (i == 0 || (i >= 3 && i < 8) || i >= 14) {
            auto bytes = scene(i >= 3 && i <= 5 ? i - 2 : 0);
            if (i == 6)
                bytes.back() ^= 1;
            if (i == 7)
                game.add("other.cd", bytes);
            game.add(i == 14 ? "002.cd" : i == 15 ? "other.cd" : "001.cd", bytes);
        } else {
            auto data = smk(i == 8 || i == 9 ? i - 7 : 0);
            if (i == 10)
                data.back() ^= 1;
            if (i == 11)
                data[40] ^= 1;
            if (i == 12)
                data.resize(52);
            if (i == 13)
                game.add("other.cd3", data);
            if (i == 2 || i == 10)
                game.add("scenes.xarc", xarc(data));
            else
                game.add("episode.cd3", data);
        }
        game.check("xuse", i < 3);
        if (i == 0) {
            game.expect("Enter", "Guide");
            game.key("F5");
            game.expect("Enter", "East");
            game.expect("Enter", "Harbour");
            game.expect("F9", "East West");
            game.expect("Enter", "West");
            game.key("F5");
            game.expect("Enter", "Harbour");
            game.expect("F9", "West");
            game.key("ArrowDown");
            game.expect("Enter", "Summit");
            game.expect("Enter", "剧本已结束");
        } else if (i < 3) {
            game.expect("Enter", "Morning");
            game.key("F5");
            game.expect("Enter", "Train arrived");
            game.expect("F9", "Morning");
            game.expect("Enter", "Traveller");
            game.expect("Enter", "剧本已结束");
        }
        if (i < 3)
            game.stop();
    }
    // The import order does not determine the starting scenario. The root
    // uses identical offsets across files, so a local jump yields the wrong text.
    for (int i = 0; i < 8; ++i) {
        Game game(host, root / ("links" + to_string(i)));
        auto target = scene();
        target.replace(target.find(encode("Harbour")), 7, encode("Shelter"));
        target.replace(target.size() - 16, 16,
                       "\x56\x3d\xc5\x7b\x19\x66\x75\x9b\x35\x7e\x2a\x03\x6a\xa9\x45\x41"s);
        if (i == 3)
            game.add("001.cd", target);
        if (i == 4)
            target.back() ^= 17;
        if (i == 5)
            target = smk();
        game.add(i == 1 ? "002.cd" : "0001.cd", target);
        game.add(i == 2 ? "003.cd" : i == 7 ? "other.cd" : "0000.CD", scene(i == 6));
        if (!i)
            game.add("0002.cd", scene());
        game.check("xuse", !i);
        if (!i) {
            game.expect("Enter", "Guide");
            game.expect("Enter", "East");
            game.expect("Enter", "Shelter");
            game.key("F5");
            game.expect("Enter", "Summit");
            game.expect("F9", "Shelter");
            game.expect("Enter", "Summit");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    for (int i = 0; i <= 17; ++i) {
        Game game(host, root / ("modules" + to_string(i)));
        game.add("Ocean.cd3", xfixture::caller(i));
        game.add("Weather.cd3", xfixture::callee(i));
        game.add("bg0007.bmp", xfixture::tile(80, 60, 0x304773));
        if (i != 16)
            game.add("bu0003.bmp", xfixture::tile(16, 32, 0xc83748));
        if (i == 17)
            game.add("bg7.png", "redundant");
        game.check("xuse", !i);
        if (!i) {
            game.expect("Enter", "Anchor");
            game.expect("Enter", "Clouds");
            game.key("F5");
            game.key("Enter");
            game.expect("F9", "Clouds");
            game.stop();
        }
    }
    for (int i = 0; i <= 4; ++i) {
        Game game(host, root / ("cd-old" + to_string(i)));
        game.add("HD/scenario/0000", xfixture::episode(false, i));
        game.add("HD/scenario/0001", xfixture::episode(true));
        game.check("xuse", i == 0);
        if (!i) {
            game.expect("Enter", "Paths");
            game.expect("Enter", "Road");
            game.key("F5");
            game.expect("Enter", "Along road");
            game.expect("F9", "Hill");
            game.key("ArrowDown");
            game.expect("Enter", "On hill");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    for (int i = 0; i < 11; ++i) {
        Game game(host, root / ("effects" + to_string(i)));
        game.add("data/HD/scenario/0000", xfixture::effectScene(i == 7 ? 312 : 311));
        game.add("data/HD/scenario/0001", xfixture::episode(true));
        game.add("data/HD/K0311", xfixture::effects(i));
        if (i == 8)
            game.add("data/CD/k0311", xfixture::effects(0));
        if (i == 9)
            game.add("data/HD/k0001.xs2", little(1) + little(32) + little(20) + string(40, 0));
        if (i == 10)
            game.add("data/HD/k0444", xfixture::effects(0));
        game.check("xuse", !i || i == 10);
        if (!i || i == 10) {
            game.expect("Enter", "Ready");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    for (int i = 0; i < 16; ++i) {
        Game game(host, root / ("masks" + to_string(i)));
        game.add("HD/scenario/0000", xfixture::maskScene(i));
        game.add("HD/scenario/0001", xfixture::episode(true));
        if (i != 14)
            game.add("HD/mask0000", xfixture::mask(i));
        game.add("HD/bg0000.003", xfixture::plates(false, i));
        game.add("HD/bg_m0000", xfixture::plates(true, 0));
        if (i == 15)
            game.add("HD/bg1.bmp", xfixture::tile(16, 16, 0xe17fb0));
        game.check("xuse", !i);
        if (!i) {
            game.key("Enter");
            game.expect("Enter", "First pass");
            game.key("F5");
            game.key("Enter");
            game.expect("Enter", "Second pass");
            game.expect("F9", "First pass");
            game.stop();
        }
    }
    for (int i = 0; i <= 4; ++i) {
        Game game(host, root / ("intro" + to_string(i)));
        game.add("HD/scenario/0000", xfixture::intro(i));
        game.add("HD/scenario/0001", xfixture::episode(true));
        game.add("HD/mask0000", xfixture::mask(0));
        game.add("HD/bg0000.003", xfixture::plates(false, 0));
        game.check("xuse", i == 0);
        if (!i) {
            game.key("Enter");
            game.expect("Enter", "Sailing");
            game.expect("Enter", "Trail");
            game.key("ArrowDown");
            game.expect("Enter", "Water");
            game.expect("Enter", "Canal");
            game.stop();
        }
    }
    for (int i = 0; i <= 19; ++i) {
        Game game(host, root / ("archive" + to_string(i)));
        game.add(i == 1 ? "Data/Rio.arc" : "HD/CDFiles.arc", xfixture::archive(i));
        game.check("xuse", i < 2);
        if (i < 2) {
            game.expect("Enter", "Under bridge");
            game.key("F5");
            game.expect("Enter", "Afternoon");
            game.expect("F9", "Under bridge");
            game.stop();
        }
    }
}
} // namespace native_scenarios

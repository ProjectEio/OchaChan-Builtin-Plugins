#pragma once
#include "frame_json.hpp"
#include "native_scenarios.hpp"

namespace native_scenarios {
static void playDdw(ocha::Engine &host, const fs::path &root) {
    auto addr = [](size_t n) { return string{char(n >> 16), char(n >> 8), char(n)}; };
    auto wide = [](u16string_view text) {
        string bytes = "\xff\x01\x80"s;
        for (char16_t c : text)
            bytes += string{char(c), char(c >> 8)};
        return bytes + "\0\0"s;
    };
    auto num = [](int n) { return "\xff\x02"s + char(n); };
    for (int i = 0; i < 12; ++i) {
        Game game(host, root / to_string(i));
        string s =
            "DDWuHXB\0"s + string(4, 0) + "\x05\x15\0\0\x26\x1e\xff\0\x54\xff"s + string(3, 0);
        string table;
        auto message = [&](int id, u16string_view text) {
            table += addr(s.size());
            s += "\3\x0d\x36"s + wide(text) + wide(u"") + num(id) + "\xff\x02\x0e\x01"s + char(id) +
                 num(1) + "\xff\0"s;
        };
        message(0, u"Mina\\nWelcome");
        auto menu = [](unsigned sub) { return "\3\x0d\x32\xff\x02\x0d"s + char(sub); };
        s += menu(11) + num(0) + "\xff\0"s;
        for (auto *opt : {u"East", u"West"})
            s += menu(12) + wide(opt) + num(0) + "\xff\0"s;
        s += menu(13) + "\xff\0\x2a\x10\xff\0\2"s;
        size_t choices = s.size();
        s += string(6, 0);
        s.replace(choices + 3, 3, addr(s.size()));
        message(1, u"Ocean");
        auto jump = s.size();
        s += char(0x29) + string(3, 0);
        s.replace(choices, 3, addr(s.size() + (i == 2)));
        message(i == 3 ? 1 : 2, u"Forest");
        s.replace(jump + 1, 3, addr(i == 4 ? 25 : i == 5 ? 0 : s.size()));
        message(3, u"Together");
        if (i == 6)
            s += char(0x73);
        if (i == 7)
            table.replace(3, 3, addr(50));
        s.replace(22, 3, addr(s.size()));
        s += "\x2a\x10\xff\0\4"s + table + "\x29\0\0\x19\xff"s;
        if (i == 8)
            s.pop_back();
        s.replace(8, 3, addr(s.size() + (i == 9)));
        if (i == 1 || i == 10)
            game.add("scene.dat", "DDP2"s + little(1) + string(24, 0) + little(48) +
                                      little(unsigned(s.size())) +
                                      little(i == 10 ? unsigned(s.size()) : 0) + little(0) + s);
        else
            game.add("intro.hxb", s);
        if (i == 11)
            game.add("extra.hxb", s);
        game.check("ddsystem", i < 2);
        if (i >= 2)
            continue;
        game.expect("Enter", "Welcome");
        game.expect("Enter", "East");
        game.key("F5");
        game.expect("Enter", "Forest");
        game.expect("Enter", "Together");
        game.expect("F9", "West");
        game.key("ArrowDown");
        game.expect("Enter", "Ocean");
        game.key("F5");
        game.expect("Enter", "Together");
        game.expect("F9", "Ocean");
        game.stop();
    }
    cout << "PASS DDWu indexed UTF-16, DDP2, reversed menu targets, jump, save and invalid offsets"
         << endl;
}
static void playTak(ocha::Engine &host, const fs::path &root) {
    for (int i = 0; i < 12; ++i) {
        Game game(host, root / to_string(i));
        auto field = [](unsigned tag, string text) {
            if (text.size() % 4)
                text += "\0\0"s;
            return little(tag | 0x10000) + text + little(tag + 1);
        };
        auto msg = [&](string text) { return field(0xaa, text); };
        string s = field(0xa8, "Anna") + msg("Hello!") + little(0x33a1) + msg("Road");
        auto option = [&](string label, int id) {
            s += little(0x2a1 | (id << 16));
            auto p = s.size();
            s += little(0xac) + msg(label);
            return p;
        };
        auto a = option("Left", 1), b = option("Right!", i == 4 ? 1 : 2);
        s += little(0x2aa1);
        auto point = [&](size_t p, int extra = 0) {
            s.replace(p, 4, little(0xac | ((unsigned(s.size()) + extra) << 8)));
        };
        point(b);
        s += msg("Water!");
        auto j = s.size();
        s += little(0xac);
        point(a, i == 2 ? 4 : 0);
        s += msg("Forest");
        if (i != 3)
            point(j);
        s += msg("Home") + little(0);
        if (i == 5)
            s[22] = 1;
        if (i == 6)
            s[8] = 0xab;
        if (i == 7)
            s.pop_back();
        if (i == 8)
            s += little(0);
        if (i == 1 || i >= 9) {
            game.add("data.pac", "PPAC-PAC"s + string(8, 0) + s);
            string row = "TAK.BIN"s + string(9, 0) + little(i == 10 ? 1 : 0) +
                         little(unsigned(s.size())) + little(0) + little(0);
            if (i != 9)
                game.add("data.HED", "PPAC-HED"s + string(8, 0) + row + (i == 11 ? row : ""));
        } else
            game.add("TAK.BIN", s);
        game.check("digitalworks", i < 2);
        if (i >= 2)
            continue;
        game.expect("Enter", "Anna");
        game.expect("Enter", "Left");
        game.key("F5");
        game.expect("Enter", "Forest");
        game.expect("Enter", "Home");
        game.expect("F9", "Right!");
        game.key("ArrowDown");
        game.expect("Enter", "Water!");
        game.key("F5");
        game.expect("Enter", "Home");
        game.expect("F9", "Water!");
        game.stop();
    }
}
static void playMls(ocha::Engine &host, const fs::path &root) {
    // One stored DEFLATE block for independently editable failure cases.
    auto pack = [](const string &text) {
        unsigned len = unsigned(text.size()), a = 1, b = 0;
        for (unsigned char c : text) {
            a = (a + c) % 65521;
            b = (b + a) % 65521;
        }
        return "MalieScenario\x78\x01\x01"s + little(len | ((~len) << 16)) + text +
               string{char(b >> 8), char(b), char(a >> 8), char(a)};
    };
    for (int i = 0; i < 13; ++i) {
        Game game(host, root / to_string(i));
        string source = "/* opening */\r\n#0Mina \"Dawn\"$e\r\n&goto start "
                        ";\r\nMissed$e\r\nstart:\r\nRiver\r\n&page ;\r\nNight\r\n&end ;\r\n";
        if (i == 2)
            source += "&unknown ;\r\n";
        if (i == 3)
            source += "start:\r\n";
        if (i == 4)
            source = "x:\r\nOnce$e\r\n&goto x ;\r\n";
        if (i == 5)
            source = "&goto missing ;\r\n";
        if (i == 6)
            source = "#0Mina(voice)\"Dawn\"$e\r\n";
        if (i == 7)
            source = "Hello$x\r\n";
        if (i == 8)
            source = "/* unclosed\r\nHello\r\n";
        string s = pack(source);
        // zlib level 6 with CP932 Japanese quotes, inline page breaks and the same jump.
        if (i == 1)
            s = "MalieScenario\x78\x9c\x53\x36\xf0\xcd\xcc\x4b\x54\x68\x2c\x75\x49\x2c\xcf\x6b\x2c\x53\x49\xe5\xe5\x52\x4b\xcf\x2f\xc9\x57\x28\x2e\x49\x2c\x2a\x51\xb0\xe6\xe5\xf2\xcd\x2c\x2e\x4e\x4d\x01\x49\x80\x85\xac\x78\xb9\x82\x32\xcb\x52\x8b\x54\x52\xfd\x32\xd3\x33\x4a\x78\xb9\xd4\x52\xf3\x52\x40\xea\x00\x76\x64\x16\xa4"s;
        if (i == 9)
            s.back() ^= 1;
        if (i == 10)
            s.pop_back();
        if (i == 11)
            s.insert(s.size() - 4, 1, 0);
        if (i == 12)
            game.add("extra.mls", s);
        game.add("scenario.mls", s);
        game.check("malie", i < 2);
        if (i >= 2)
            continue;
        game.expect("Enter", "Dawn");
        game.expect("Enter", "River");
        game.key("F5");
        game.expect("Enter", "Night");
        game.expect("F9", "River");
        game.stop();
    }
}
static void playRio(ocha::Engine &host, const fs::path &root) {
    auto picture = [](bool sprite) {
        unsigned w = sprite ? 48 : 160, h = sprite ? 24 : 90;
        string frame = "S25\0"s + little(1) + little(12) + little(w) + little(h) +
                       little(sprite ? 5 : 0) + little(sprite ? 3 : 0) + little(0);
        for (unsigned i = 0; i < h; i++)
            frame += little(32 + h * 4);
        // All lines share a row. BGR red background and alpha-BGR blue actor.
        if (sprite)
            frame += "\6\0\x30\xa0\xff\xff\0\0"s;
        else
            frame += "\5\0\xa0\x60\0\0\xff"s;
        return frame;
    };
    for (int i = 0; i < 16; ++i) {
        Game game(host, root / to_string(i));
        string script = "; scene\r\n$EX,10,2,710,6\r\n$L_BG,bg\\day,0,0,0,100\r\n"
                        "$L_CHR,1,st\\hero.s25,12,14,0\r\n$DRAW_EX,1,,0,0\r\n"
                        "$VOICE,voice\\intro,0,0,0\r\n";
        if (i == 1)
            script = "\xef\xbb\xbf"s + script + "【Mina】\r\n";
        else
            script += "\x81\x79Mina\x81\x7a\r\n";
        script += "Hello\r\n$CJUMP,_D710==6,21\r\nWrong\r\n$LABEL,21\r\n"
                  "$L_CHR,1,,0,0,0\r\n$DRAW_EX,1,,0,0\r\nSky\r\n";
        script += "$L_CHR,1,st\\hero,0,0,0\r\n$A_CHR,1,1,1,4,100,0\r\n$DRAW\r\nWave\r\n";
        auto actor = picture(true);
        if (i == 2)
            actor.pop_back();
        if (i == 3)
            actor[31] = char(128);
        if (i == 4)
            actor.replace(32, 4, little(99999));
        if (i == 5)
            actor[actor.size() - 6] = char(49);
        if (i == 6)
            script += "$UNKNOWN,1\n";
        if (i == 7)
            script += "$LABEL,21\n";
        if (i == 8)
            script += "$CJUMP,_D710==6,80\n";
        if (i == 9)
            script += "$CJUMP,_D710==6,21\n";
        if (i == 10)
            script += "$L_CHR,2,,0,0,0\nIncomplete\n";
        if (i == 11)
            script += "$A_CHR,3,2,1,2,500,0\n$DRAW\nAbsent\n";
        if (i == 12)
            game.add("p/scene2.txt", script);
        if (i != 13)
            game.add("st/Hero.S25", actor);
        game.add("bg/Day.S25", picture(false));
        game.add("voice/intro.wav", i == 14 ? "RIFF" : wave());
        if (i == 15)
            script += "$DRAW_EX,47,rule,400,0\n";
        game.add("p/scene.txt", script);
        game.add("Readme.txt", "Intro");
        game.check("shiinario", i < 2);
        if (i >= 2)
            continue;
#ifdef __ANDROID__
        Output output;
        host.setSurface(output.window, 640, 360);
#endif
        game.expect("Enter", "Mina");
#ifdef __ANDROID__
        assert(output.pixel(105, 100) == 0xff0000);
#endif
        game.key("F5");
        game.expect("Enter", "Sky");
#ifdef __ANDROID__
        assert(output.pixel(105, 100) == 0x0000ff);
#endif
        game.expect("Enter", "Wave");
        game.expect("F9", "Hello");
#ifdef __ANDROID__
        assert(output.pixel(105, 100) == 0xff0000);
        host.setSurface(nullptr, 0, 0);
#endif
        game.stop();
    }
}
static void playPs2a(ocha::Engine &host, const fs::path &root) {
    for (int i = 0; i < 14; ++i) {
        Game game(host, root / to_string(i));
        string code, pool;
        auto op = [&](int n) { code += string{char(n), char(n >> 8)}; };
        auto expr = [&](int tag, int arg, bool push = true) {
            op(tag >= 0x120 ? 0x201 : 0x200);
            op(tag);
            code += little(arg);
            op(0x20f);
            if (push)
                op(0x430);
        };
        auto integer = [&](int n) { expr(0x100, n); };
        auto call = [&](string text) {
            expr(0x120, int(pool.size()));
            pool += text + '\0';
            op(0x410);
            op(i == 4 ? 1 : 0);
        };
        op(0x416); // execution starts at byte two
        call("Morning\\nDew");
        expr(0x100, i == 1 ? 1 : 0, false);
        op(0x401);
        auto branch = code.size();
        code += little(0);
        call("Summer");
        op(0x400);
        auto next = code.size();
        code += little(0);
        code.replace(branch, 4, little(i == 3 ? 2 : unsigned(code.size()) + (i == 2 ? 1 : 0)));
        call("Winter");
        code.replace(next, 4, little(unsigned(code.size())));
        call("Evening");
        op(i == 5 ? 0x999 : 0x414);
        op(0);
        auto label = unsigned(code.size());
        expr(0x122, i == 6 ? 4 : 8);
        integer(37);
        integer(0);
        op(0x2152);
        integer(0);
        integer(37);
        integer(i == 7 ? 1 : 0);
        op(0x2153);
        op(0x411);
        op(i == 8 ? 8 : 4);
        string s = "PS2A"s + little(48) + little(0) + little(0) + little(1) +
                   little(unsigned(code.size())) + little(0) + little(unsigned(pool.size())) +
                   little(i == 9 ? 5 : 2) + string(12, 0) + little(label + (i == 10 ? 1 : 0)) +
                   code + pool;
        if (i == 11)
            s.back() = 'X';
        if (i == 12)
            s.pop_back();
        if (i == 13)
            game.add("other.ps3", s);
        game.add("story.ps3", s);
        game.check("cmvs", i < 2);
        if (i >= 2)
            continue;
        game.expect("Enter", "Dew");
        game.expect("Enter", i == 1 ? "Summer" : "Winter");
        game.key("F5");
        game.expect("Enter", "Evening");
        game.expect("F9", i == 1 ? "Summer" : "Winter");
        game.stop();
    }
}
static void playAdvTxt(ocha::Engine &host, const fs::path &root) {
    for (int i = 0; i < 12; ++i) {
        Game game(host, root / to_string(i));
        string data = "#ADV_TXT"s + little(2) + little(0xffff) + "\n\r";
        auto rec = [&](int op, string arg = "") { data += char(op) + arg + "\n\r"; };
        auto wordText = [&](string s, int op = 0) {
            assert(!(s.size() % 2));
            for (size_t j = 0; j < s.size(); j += 2)
                swap(s[j], s[j + 1]);
            rec(op, s + '\0');
        };
        auto label = [&](int n) { rec(1, "#ADR"s + little(n)); };
        auto flag = [&](int n) { rec(n, little(i == 2 ? 13 : 1) + little(5)); };
        auto say = [&](string s) {
            wordText(s);
            rec(4);
        };
        wordText("Nina", 26);
        say("Go!!");
        rec(76);
        wordText("Choose");
        rec(78, little(i == 3 ? 99 : 2));
        wordText("East");
        rec(78, little(1));
        wordText("West");
        rec(80);
        label(1);
        flag(104);
        rec(23, little(3));
        label(2);
        flag(105);
        label(3);
        rec(106, little(1) + little(5) + little(i == 4 ? 1 : 4));
        say("Day!");
        rec(23, little(5));
        label(i == 5 ? 1 : 4);
        say("Moon");
        label(5);
        say("Done");
        if (i == 6)
            rec(127);
        if (i != 7)
            rec(115);
        if (i == 8)
            data[16] = '\r';
        if (i == 9)
            data.pop_back();
        if (i == 1 || i == 10) {
            string name = "sinario/A"s;
            name.resize(56, 0);
            auto at = little(76), length = little(unsigned(data.size()));
            game.add("data.pck", "index");
            game.add("mes.pck", little(1) + at + length + name + at + length +
                                    (i == 10 ? data.substr(1) : data));
        } else
            game.add("scene.mes", data);
        if (i == 11)
            game.add("second.adv", data);
        game.check("circus", i < 2);
        if (i >= 2)
            continue;
        game.expect("Enter", "Nina");
        game.expect("Enter", "East");
        game.key("F5");
        game.expect("Enter", "Day!");
        game.expect("Enter", "Done");
        game.expect("F9", "West");
        game.key("ArrowDown");
        game.expect("Enter", "Moon");
        game.key("F5");
        game.expect("Enter", "Done");
        game.expect("F9", "Moon");
        game.stop();
    }
}
// A closed room authored directly in BSP30. The front wall and side walls have
// different palettes, so the device test observes projection and camera rotation.
static string makeRoom(int variant) {
    auto f = [](float v) {
        unsigned raw;
        memcpy(&raw, &v, 4);
        return little(raw);
    };
    auto v = [&](float x, float y, float z) { return f(x) + f(y) + f(z); };
    auto word = [](int x) { return string{char(x), char(x >> 8)}; };
    string lump[15];
    lump[0] = R"({"classname" "worldspawn" "message" "Hall"}
{"classname" "info_player_start" "origin" "0 0 36" "angle" "0"}
{"classname" "trigger_endsection" "model" "*1" "section" "North gate"})";
    if (variant == 1)
        lump[0] += "{";
    if (variant == 2)
        lump[0] += R"({"classname" "monster_generic"})";
    lump[0] += '\0';
    for (int axis = 0; axis < 3; ++axis) {
        for (int end = 0; end < 2; ++end) {
            int i = axis * 2 + end;
            float d = axis == 2 ? (end ? 124 : 36) : (end ? 112 : -112);
            lump[1] += v(axis == 0, axis == 1, axis == 2) + f(d) + little(axis);
            int next = i == 5 ? -1 : i + 1;
            if (variant == 3 && !i)
                next = 0;
            lump[9] += little(i) + word(end ? -2 : next) + word(end ? next : -2);
        }
    }
    auto tex = [&](char name, string color) {
        string head(16, 0);
        head[0] = name;
        return head + little(16) + little(16) + little(40) + little(296) + little(360) +
               little(376) + string(340, 0) + word(256) + color + string(765, 0);
    };
    auto a = tex('a', "\xff\0\0"s), b = tex('b', "\0\0\xff"s);
    lump[2] =
        little(2) + little(12) + little(variant == 4 ? 999999 : 12 + unsigned(a.size())) + a + b;
    lump[12] = little(0);
    for (int side = 0; side < 6; ++side) {
        int axis = side / 2;
        auto unit = [&](int k) { return v(k == 0, k == 1, k == 2); };
        lump[6] += unit((axis + 1) % 3) + f(0) + unit((axis + 2) % 3) + f(0) +
                   little(side == 1 ? 0 : 1) + little(0);
        for (int j = 0; j < 4; ++j) {
            int bits[3]{};
            bits[axis] = side % 2;
            bits[(axis + 1) % 3] = j == 1 || j == 2;
            bits[(axis + 2) % 3] = j >= 2;
            lump[3] += v(bits[0] ? 128 : -128, bits[1] ? 128 : -128, bits[2] ? 160 : 0);
            lump[12] += word(side * 4 + j) + word(side * 4 + (j + 1) % 4);
            lump[13] += little(side * 4 + j + 1);
        }
        lump[7] += word(side) + word(side % 2) + little(side * 4) + word(4) + word(side) +
                   string(8, char(255));
    }
    lump[14] =
        v(-128, -128, 0) + v(128, 128, 160) + v(0, 0, 0) + string(20, 0) + little(0) + little(6);
    lump[14] += v(75, -30, 0) + v(112, 30, 100) + string(40, 0);
    if (variant == 5)
        lump[13].replace(0, 4, little(0x80000000));
    if (variant == 6)
        lump[14].replace(40, 4, little(6000));
    if (variant == 7)
        lump[1].replace(0, 4, little(0x7fc00000));
    if (variant == 8)
        lump[0].replace(lump[0].find("0 0 36"), 6, "0 0 35");
    if (variant == 9)
        lump[0].replace(lump[0].find("*1"), 2, "*3");
    string data, header = little(30);
    for (auto &s : lump) {
        header += little(124 + unsigned(data.size())) + little(unsigned(s.size()));
        data += s;
        while (data.size() % 4)
            data += '\0';
    }
    return header + data;
}
static void playGold(ocha::Engine &host, const fs::path &root) {
    for (int i = 0; i < 11; ++i) {
        Game game(host, root / to_string(i));
        game.add("maps/hall.bsp", makeRoom(i));
        if (i == 10)
            game.add("maps/other.bsp", makeRoom(0));
        // Construct and GB Studio both precede GoldSrc in the import pipeline.
        // Use an actual later game to test terminal rejection, then verify that
        // an earlier entry still takes priority when it is also present.
        game.check("goldsrc", i == 0, [](Game &mixed) {
            mixed.add("extras/nscr_sec.dat", "*start\nHello\\\nSecond\\\nend\n");
        });
        if (i == 1) {
            game.add("extras/other.gb", gameBoyTestRom());
            put(game.root / "index.tsv", game.files);
            auto info = host.analyze(game.root.string(), false);
            assert(info.find("engine_id\tgbstudio\n") != string::npos);
            assert(info.find("playable\tyes\n") != string::npos);
        }
        if (i)
            continue;
#ifdef __ANDROID__
        Output output;
        host.setSurface(output.window, 640, 360);
        assert(output.pixel(320, 180) == 0xff);
#endif
        game.key("F5");
        for (int k = 0; k < 6; ++k)
            game.key("ArrowLeft");
#ifdef __ANDROID__
        assert(output.pixel(320, 180) == 0xff0000);
#endif
        for (int k = 0; k < 8; ++k)
            assert(game.key("ArrowUp").find("North gate") == string::npos);
        for (int k = 0; k < 6; ++k)
            game.key("ArrowRight");
        for (int k = 0; k < 5; ++k)
            assert(game.key("ArrowUp").find("North gate") == string::npos);
        game.key("F9");
        // Back into the wall for ten taps. Without the hull the player would
        // be 240 units behind spawn and could not reach the exit in eight.
        for (int k = 0; k < 10; ++k)
            game.key("ArrowDown");
        for (int k = 0; k < 7; ++k)
            assert(game.key("KeyW").find("North gate") == string::npos);
        game.expect("KeyW", "North gate");
        game.key("F9");
        assert(game.key("KeyW").find("North gate") == string::npos);
        game.key("F5");
        game.key("KeyW");
        game.expect("KeyW", "North gate");
        game.key("F9");
        game.key("ArrowUp");
        game.expect("ArrowUp", "North gate");
#ifdef __ANDROID__
        host.setSurface(nullptr, 0, 0);
#endif
        game.stop();
    }
}
static string sourceRoom(int test) {
    string part[64];
    auto scalar = [](float x) {
        unsigned n;
        memcpy(&n, &x, 4);
        return little(n);
    };
    auto point = [&](float a, float b, float c) { return scalar(a) + scalar(b) + scalar(c); };
    part[0] = R"({"classname" "worldspawn"}
{"classname" "info_player_start" "origin" "0 0 0" "angles" "0 0 0"}
{"classname" "game_text" "targetname" "lamp" "message" "Light on"}
{"classname" "trigger_once" "spawnflags" "1" "model" "*1" "origin" "72 0 0" "OnStartTouch" "lamp,Display,,0,1"})";
    if (test == 2)
        part[0].replace(part[0].find("lamp,"), 4, "door");
    if (test == 3)
        part[0] += R"({"classname" "func_train"})";
    if (test == 4)
        part[0].replace(part[0].find("0 0 0"), 5, "0 0 -5");
    part[0] += '\0';
    part[14] = point(-128, -128, 0) + point(128, 128, 160) + string(24, 0) + point(-8, -25, 0) +
               point(8, 25, 96) + string(24, 0);
    part[2] = point(0, 1, 0) + string(20, 0) + point(0, 0, 1) + string(20, 0);
    part[6] = string(140, 0) + little(1);
    // 6 solid brushes delimit an empty room. Normals point out of each brush.
    for (int k = 0; k < 6; ++k) {
        part[18] += little(k * 6) + little(6) + little(1);
        for (int j = 0; j < 6; ++j) {
            int axis = j / 2;
            float sign = j % 2 ? 1.f : -1.f;
            float d = 256;
            if ((j ^ 1) == k)
                d = k == 4 ? 0 : k == 5 ? -160 : -128;
            part[1] += point(axis == 0 ? sign : 0, axis == 1 ? sign : 0, axis == 2 ? sign : 0) +
                       scalar(d) + little(axis);
            part[19] += little((k * 6 + j) | ((k == 1 ? 0 : 1) << 16)) + little(0xffff);
        }
    }
    if (test == 5)
        part[19].replace(0, 4, little(1000));
    if (test == 6)
        part[6].replace(68, 4, little(2));
    if (test == 7)
        part[18].replace(0, 4, little(65535));
    if (test == 8)
        part[26] = "disp";
    if (test == 9)
        part[2].replace(0, 4, little(0x7fc00000));
    string header = "VBSP"s + little(test == 10 ? 21 : 20), data;
    for (auto &p : part) {
        header += little(1036 + unsigned(data.size())) + little(unsigned(p.size())) + string(8, 0);
        data += p;
        while (data.size() % 4)
            data += '\0';
    }
    return header + little(1) + data;
}
static void playVbsp(ocha::Engine &host, const fs::path &root) {
    for (int i = 0; i < 18; ++i) {
        Game game(host, root / to_string(i));
        string map = sourceRoom(i);
        if (i == 1 || i >= 11) {
            string tree = "bsp\0maps\0"s;
            auto record = "room\0"s + little(0) + little(i == 11 ? 0 : 0x7fff0000) +
                          little(i == 12 ? 1 : 0) + little(unsigned(map.size())) + "\xff\xff"s;
            if (i == 13)
                record.replace(9, 2, "\1\0"s);
            tree += record;
            if (i == 14)
                tree += record;
            tree += string(i == 15 ? 2 : 3, 0);
            string header =
                little(0x55aa1234) + little(i >= 16 ? 2 : 1) + little(unsigned(tree.size()));
            if (i >= 16)
                header += little(unsigned(map.size()) - (i == 17)) + string(12, 0);
            game.add("level.vpk", header + tree + map);
        } else
            game.add("maps/room.bsp", map);
        game.check("source", i < 2 || i == 16);
        if (i >= 2 && i != 16)
            continue;
#ifdef __ANDROID__
        Output output;
        host.setSurface(output.window, 640, 360);
        assert(output.pixel(320, 180) == 0x00ff00);
#endif
        game.key("F5");
        for (int k = 0; k < 6; ++k)
            game.key("ArrowRight");
#ifdef __ANDROID__
        assert(output.pixel(320, 180) == 0xff0000);
#endif
        for (int k = 0; k < 9; ++k)
            assert(game.key("KeyW").find("Light on") == string::npos);
        game.key("F9");
        game.key("ArrowUp");
        game.key("F5");
        assert(game.key("ArrowUp").find("Light on") == string::npos);
        game.expect("ArrowUp", "Light on");
        game.key("F9");
        game.key("ArrowUp");
        game.expect("ArrowUp", "Light on");
#ifdef __ANDROID__
        host.setSurface(nullptr, 0, 0);
#endif
        game.stop();
    }
}
static void playMission(ocha::Engine &host, const fs::path &root) {
    for (int i = 0; i < 13; ++i) {
        Game game(host, root / to_string(i));
        string scene = R"xml(<?xml version="1.0" encoding="utf-8"?>
<Mission Name="Mission0" Script="">
<Objects>
<Entity EntityClass="FlowgraphEntity" EntityId="5">
<FlowGraph enabled="1">
<Nodes>
<Node Id="1" Class="Game:Start"><Inputs InGame="1"/></Node>
<Node Id="2" Class="Debug:InputKey"><Inputs NonDevMode="1" Key="left"/></Node>
<Node Id="3" Class="Debug:InputKey"><Inputs NonDevMode="1" Key="right"/></Node>
<Node Id="4" Class="Logic:Gate"><Inputs Closed="1"/></Node>
<Node Id="5" Class="Logic:Once"><Inputs/></Node>
<Node Id="6" Class="Debug:DisplayMessage"><Inputs message="Turn left &amp; right" posX="0.2" posY="0.5"/></Node>
<Node Id="7" Class="Debug:DisplayMessage"><Inputs message="Unlocked" DisplayTime="0.4"/></Node>
<Node Id="8" Class="Debug:DisplayMessage"><Inputs message="Across" clr_Color="0,1,0"/></Node>
</Nodes>
<Edges>
<Edge nodeOut="1" portOut="output" nodeIn="6" portIn="Show" />
<Edge nodeOut="2" portOut="Released" nodeIn="4" portIn="Open" />
<Edge nodeOut="3" portOut="Released" nodeIn="4" portIn="In" />
<Edge nodeOut="4" portOut="Out" nodeIn="5" portIn="Input1" />
<Edge nodeOut="5" portOut="Out" nodeIn="6" portIn="Hide" />
<Edge nodeOut="5" portOut="Out" nodeIn="7" portIn="Show" />
<Edge nodeOut="7" portOut="Hide" nodeIn="8" portIn="Show" />
</Edges></FlowGraph></Entity></Objects></Mission>)xml";
        auto sub = [&](string a, string b) { scene.replace(scene.find(a), a.size(), b); };
        if (i == 1)
            sub("Logic:Gate", "Logic:Any");
        if (i == 2)
            sub("nodeIn=\"4\"", "nodeIn=\"88\"");
        if (i == 3)
            sub("Id=\"8\"", "Id=\"7\"");
        if (i == 4)
            sub("Input1", "Input8");
        if (i == 5)
            sub("nodeIn=\"8\"", "nodeIn=\"7\"");
        if (i == 6)
            sub("InGame=\"1\"", "InGame=\"0\"");
        if (i == 7)
            sub("0.4", "nan");
        if (i == 8)
            sub("0,1,0", "1,2,1");
        if (i == 9)
            sub("FlowgraphEntity", "BasicEntity");
        if (i == 10)
            sub("NonDevMode=\"1\"", "NonDevMode=\"0\"");
        if (i == 11)
            sub("</Nodes>", "</Edges>");
        if (i == 12)
            game.add("mission_other.xml", scene);
        game.add("mission_mission0.xml", scene);
        game.add("game.cfg", "sys_game_folder=Game");
        game.check("cryengine", !i);
        if (i)
            continue;
        game.expect("ArrowRight", "Turn left");
        game.key("ArrowLeft");
        game.key("F5");
        game.expect("ArrowRight", "Unlocked");
        for (int k = 0; k < 5; ++k)
            game.frame(.15f);
        game.expect("ArrowRight", "Across");
        game.expect("F9", "Turn left");
        game.expect("ArrowRight", "Unlocked");
        game.stop();
    }
}
static void playOrs(ocha::Engine &host, const fs::path &root) {
    for (int i = 0; i < 16; ++i) {
        Game game(host, root / to_string(i));
        string s = "# clip\r\n[SkipFRAME]=00:04:00;\r\n"
                   "[PrintText]=00:00:00\tNina\tFirst; line\\nDawn\t00:01:00;\r\n"
                   "[CreateBG]=00:00:00\tBGS\tbg/a.bmp\t00:02:00;\r\n"
                   "[PrintText]=00:01:00\t\tSecond\t00:02:00;\r\n"
                   "[BlackFade]=00:01:12\tOUT\t00:02:00;\r\n"
                   "[PlayVoice]=00:00:00\tvoice/test.wav\t0\ttag\t00:01:00;\r\n"
                   "[CreateBG]=00:02:00\tBGS\tbg/b.bmp\t00:04:00;\r\n"
                   "[PrintText]=00:02:00\t\tThird\t00:04:00;\r\n"
                   "[WhiteFade]=00:03:00\tIN\t00:03:18;\r\n"
                   "[Next]=00:04:00;\r\n";
        auto change = [&](string a, string b) { s.replace(s.find(a), a.size(), b); };
        if (i == 2)
            change("00:01:12", "00:01:24");
        if (i == 3)
            change("[Next]", "[Bad]");
        if (i == 4)
            change("00:04:00", "00:02:00");
        if (i == 5)
            change("00:01:00\t\tSecond", "00:00:23\t\tSecond");
        if (i == 6)
            s += "[SetSELECT]=00:01:00\tLeft\tRight\t00:02:00;\n";
        if (i == 7)
            s += "[PlayMovie]=00:00:00\tintro\t0\t00:02:00;\n";
        if (i == 8)
            change("bg/b.bmp", "../bg/b.bmp");
        if (i == 9)
            s += "[Next]=00:04:00;\n";
        if (i == 10)
            s += char(0xff);
        if (i == 1 || i == 11) {
            string wide = "\xff\xfe"s;
            for (char c : s)
                wide += string{c, 0};
            if (i == 11)
                wide.pop_back();
            s = wide;
        }
        if (i == 12)
            game.add("Script/extra.ORS", s);
        if (i != 13)
            game.add("bg/a.bmp", bitmap(true));
        game.add("bg/b.bmp", i == 14 ? "BM" : bitmap(false));
        game.add("voice/test.wav", i == 15 ? "RIFF" : wave());
        game.add("Script/ENGLISH/scene.ORS", s);
        game.check("stack", i < 2);
        if (i >= 2)
            continue;
#ifdef __ANDROID__
        Output output;
        host.setSurface(output.window, 640, 360);
#endif
        game.expect("Enter", "First; line");
#ifdef __ANDROID__
        assert(output.pixel(115, 100) == 0xff);
#endif
        game.expect("ArrowRight", "Second");
        game.key("F5");
        game.expect("ArrowRight", "Third");
#ifdef __ANDROID__
        assert(output.pixel(115, 100) == 0xff0000);
#endif
        game.expect("F9", "Second");
        game.expect("ArrowLeft", "Dawn");
        game.expect("Enter", "First; line");
        for (int k = 0; k < 8; ++k)
            game.frame(.1f);
        assert(game.frame(.12f).find("Second") != string::npos);
#ifdef __ANDROID__
        host.setSurface(nullptr, 0, 0);
#endif
        game.stop();
    }
}
} // namespace native_scenarios

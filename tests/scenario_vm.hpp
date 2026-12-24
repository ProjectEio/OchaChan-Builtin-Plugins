#pragma once
#include "native_scenarios.hpp"

namespace native_scenarios {
static void playEscr(ocha::Engine &host, const fs::path &root) {
    for (int t = 0; t < 22; ++t) {
        Game game(host, root / to_string(t));
        string pool, offsets;
        for (const auto &line : {""s, "Hello<r>World"s, "Left"s, "Right"s, "Branch A"s, "Branch B"s,
                                 "Finish"s, "\xca\xdf\xdd!"s}) {
            offsets += little(unsigned(pool.size()));
            pool += line + char(0);
        }
        auto op = [](int o, unsigned v) { return char(o) + little(v); };
        auto number = [&](unsigned v) { return op(5, v); };
        auto say = [&](unsigned v) { return op(7, v) + char(0x2a); };
        auto item = [&](unsigned id, unsigned label) {
            return number(id) + op(7, label) + number(1) + char(0x2c);
        };
        string code = number(3) + number(41) + number(1) + char(13) + char(8) + char(6);
        if (t == 0) {
            // Set a flag, branch past an unreachable POP and return to the menu path.
            code += number(5) + number(1) + char(10) + char(6) + number(5) + char(11) + char(30);
            code += op(2, unsigned(code.size() + 6)) + char(6);
        }
        code += number(1) + op(0x2b, 1) + op(0x21, 41) + say(1);
        code += item(0, 2) + item(t == 4 ? 7 : 1, 3) + number(0) + number(0) + char(0x2d);
        code += number(131) + char(9) + number(0) + char(24);
        auto jz = code.size();
        code += op(2, 0) + say(4);
        auto jmp = code.size();
        code += op(1, 0);
        code.replace(jz + 1, 4, little(unsigned(code.size()) + (t == 2)));
        if (t == 5)
            code += char(6);
        code += say(t == 6 ? 8 : 5);
        code.replace(jmp + 1, 4, little(t == 7 ? 0 : unsigned(code.size())));
        auto call = code.size();
        code += op(3, 0) + say(6) + char(0);
        code.replace(call + 1, 4, little(unsigned(t == 8 ? call : code.size())));
        code += number(3) + char(9) + number(42) + char(24);
        auto verify = code.size();
        code += op(2, 0) + say(7) + char(4);
        code.replace(verify + 1, 4, little(unsigned(code.size())));
        code += char(6) + string(1, 0);
        if (t == 9)
            code += char(0xff);
        if (t == 10)
            code += char(5);
        if (t == 11)
            code[0] = 7;
        if (t == 12)
            code = number(1) + number(0) + char(16) + say(1) + char(0);
        if (t == 13)
            code = number(1) + number(33) + char(23) + say(1) + char(0);
        if (t == 14)
            code = op(1, 0);
        if (t == 15)
            offsets.replace(4, 4, little(3));
        auto script = "ESCR1_00"s + little(8) + offsets + little(unsigned(code.size())) + code +
                      little(unsigned(pool.size())) + pool;
        if (t == 3)
            script.pop_back();
        auto cast = "LIST"s + little(208) + little(1) + little(200) + string(100, 0) + "Mina" +
                    string(96, 0);
        if (t == 16)
            cast.pop_back();
        if (t == 19)
            cast.clear();
        if (t == 20)
            game.add("future.bin", "ESCR1_01");
        if (t == 21)
            game.add("split.bin", "@code:__");

        game.add("intro.bin", script);
        if (t != 17)
            game.add("enum_scr.bin", cast);
        if (t == 18)
            game.add("other.bin", script);
        game.check("escude", t <= 1,
                   [](Game &mix) { mix.add("extras/nscr_sec.dat", "*start\nOther\\\nend\n"); });
        if (t > 1)
            continue;
        game.expect("Enter", "Mina");
        game.expect("Enter", "Left");
        game.key("F5");
        game.expect("Enter", "Branch A");
        game.expect("Enter", "ぱん！");
        game.expect("Enter", "Finish");
        game.expect("F9", "Right");
        game.key("ArrowDown");
        game.expect("Enter", "Branch B");
        game.key("F5");
        game.expect("Enter", "ぱん！");
        game.expect("F9", "Branch B");
        game.expect("Enter", "ぱん！");
        game.expect("Enter", "Finish");
        game.expect("Enter", "剧本已结束");
        game.stop();
    }
}
static void playAdb(ocha::Engine &host, const fs::path &root) {
    auto word = [](unsigned x) { return string{char(x), char(x >> 8)}; };
    auto str = [&](unsigned o, const string &text) { return word(o) + text + char(0); };
    auto say = [&](unsigned n, const string &text) {
        return str(0, "KDKF000" + to_string(n) + "\\I7\x81\x79Mina\x81\x7a" + text);
    };
    for (int i = 0; i < 18; ++i) {
        Game game(host, root / to_string(i));
        string script = str(0x46, i == 12 ? "../red.bmp" : "red.bmp") + str(0x26, "theme") +
                        str(0xc9, "actor.bmp") + str(0x35, "voice") + say(1, "Welcome") + word(6);
        auto first = script.size() + 2;
        script += str(1, little(0) + "Sea");
        auto second = script.size() + 2;
        script += str(1, little(0) + "Hill") + word(i == 4 ? 6 : 7);
        script.replace(first, 4, little(i == 2 ? 0 : unsigned(script.size())));
        script += str(0x46, "blue.bmp") + say(2, "Ocean");
        auto jump = script.size() + 2;
        script += word(2) + little(0);
        script.replace(second, 4, little(unsigned(script.size()) + (i == 3)));
        script += str(0x2b, "voice") + say(3, "Mountain");
        script.replace(jump, 4, little(i == 5 ? 0 : unsigned(script.size())));
        script += say(4, "Together");
        if (i == 6)
            script.pop_back();
        if (i == 7)
            script += word(0xff);
        if (i == 8)
            script += word(2) + char(0);
        if (i == 9)
            script += str(0, "broken");
        if (i == 10)
            script += word(6) + word(7);
        if (i == 11)
            script += str(0, "KDKFA\\I7\x81");
        if (i == 1 || i == 16) {
            auto data = "MIK01\x1a\0\0"s + word(1) + little(unsigned(script.size() + 14)) + script +
                        "SCENE.ADB" + string(3, 0) + little(unsigned(script.size()) + (i == 16));
            game.add("data.dat", data);
        } else
            game.add("scene.adb", script);
        if (i == 13)
            game.add("intro.adb", script);
        game.add("red.bmp", bitmap(true));
        game.add("actor.bmp", bitmap(false));
        if (i != 14)
            game.add("blue.bmp", i == 15 ? "BM" : bitmap(false));
        game.add("theme.wav", wave());
        game.add("voice.wav", i == 17 ? "RIFF" : wave());
        game.check("maika", i < 2,
                   [](Game &mix) { mix.add("extras/nscr_sec.dat", "*start\nOther\\\nend\n"); });
        if (i >= 2)
            continue;
#ifdef __ANDROID__
        Output output;
        host.setSurface(output.window, 640, 360);
#endif
        game.expect("Enter", "Welcome");
#ifdef __ANDROID__
        assert(output.pixel(115, 100) == 0xff);
#endif
        game.expect("Enter", "Sea");
#ifdef __ANDROID__
        // The choice overlay darkens the underlying frame.
        auto menuPixel = output.pixel(115, 100);
        assert((menuPixel & 255) > 100 && (menuPixel >> 16) < 32);
#endif
        game.key("F5");
        game.expect("Enter", "Ocean");
#ifdef __ANDROID__
        assert(output.pixel(115, 100) == 0xff0000);
#endif
        game.expect("Enter", "Together");
        game.expect("F9", "Hill");
#ifdef __ANDROID__
        assert(output.pixel(115, 100) == menuPixel);
#endif
        game.key("ArrowDown");
        game.expect("Enter", "Mountain");
#ifdef __ANDROID__
        assert(output.pixel(115, 100) == 0xff);
#endif
        game.key("F5");
        game.expect("Enter", "Together");
        game.expect("F9", "Mountain");
#ifdef __ANDROID__
        host.setSurface(nullptr, 0, 0);
#endif
        game.stop();
    }
}
static void playEmon(ocha::Engine &host, const fs::path &root) {
    for (int i = 0; i < 30; ++i) {
        Game game(host, root / to_string(i));
        string script = "#Start\r\n#SceneName(intro)\r\n#ClearSprite(Main,255)\r\n"
                        "#SetSprite(pic,Main,BACK,10,10,DISPON,\"dot.bmp\")\n#Music(theme.wav)\n"
                        "#SetNumber(points=3)\nOpening#Hit\n#Return\nMore#Page\n"
                        "#Jump(room.txt)\n#IfJump(earned,points>=5)\nMissed#Page\n"
                        "#Jump(exit)\n#SceneName(earned)\n#Text(Won)#Page\n"
                        "#SceneName(exit)\n#Music(0)\nBye#Page#ScriptEnd\n";
        string room = "#SetSprPos(pic,50,10)\n#ClearSprite(Main,16711680)\n#Sound(voice.wav)\n"
                      "#Number(points+=2)\nScore #String(points)#Page\n#End\n";
        auto change = [&](string before, string after) {
            script.replace(script.find(before), before.size(), after);
        };
        if (i == 1)
            script = "\xef\xbb\xbf" + script;
        if (i == 2)
            change("points>=5", "points>5");
        if (i == 3)
            change("room.txt", "missing.txt");
        if (i == 4)
            change("room.txt", "../outside.txt");
        if (i == 5)
            change("earned,points", "unknown,points");
        if (i == 6)
            change("points>=5", "unknown==0");
        if (i == 7)
            change("#SetNumber", "#Undefined");
        if (i == 8)
            change("points=3", "points=999999999999");
        if (i == 9)
            change("exit)\n#Music", "intro)\n#Music");
        if (i == 10)
            change("#Jump(room.txt)", "#Jump(intro)");
        if (i == 11)
            room = "#Jump(room.txt)\n#End\n";
        if (i == 12)
            room = "broken";
        if (i == 13)
            change("#ScriptEnd", "#Jump(");
        if (i == 14)
            change("#Start", "#Start(23)");
        if (i == 15)
            change("255", "-1");
        if (i == 16)
            change("Opening", string(1, '\0'));
        if (i == 17)
            change("Bye#Page", "Bye");
        if (i == 18)
            change("#Music(0)", "#Music(missing.wav)");
        if (i == 19)
            change("dot.bmp", "../dot.bmp");
        if (i == 1 || i >= 22) {
            string files = "RREDATA ", records;
            auto pack = [](string_view text) {
                string out;
                while (!text.empty()) {
                    auto n = min(size_t(8), text.size());
                    out += char((1 << n) - 1);
                    out += text.substr(0, n);
                    text.remove_prefix(n);
                }
                return out;
            };
            auto member = [&](string name, string data) {
                string item(96, 0);
                item.replace(0, name.size(), name);
                item.replace(0x54, 4, little(unsigned(files.size())));
                item.replace(0x50, 4, little(unsigned(data.size()) + (i == 26)));
                if (name.ends_with(".txt")) {
                    item.replace(0x48, 4, little(i == 24 ? 0 : 3));
                    string prefix;
                    unsigned split = 0;
                    if (i >= 22) {
                        item.replace(0x40, 4, little((18u << 16) | (i == 25 ? 5000 : 4096)));
                        if (i == 23 || i == 27) {
                            split = 11;
                            prefix = pack(string_view(data).substr(data.size() - split));
                            data.resize(data.size() - split);
                        }
                        data = pack(data);
                        if (i == 28)
                            data.pop_back();
                    }
                    files += little(i == 27 ? 0xffffffffu : unsigned(prefix.size())) +
                             little(split) + little(0) + prefix;
                }
                item.replace(0x4c, 4, little(unsigned(data.size())));
                files += data;
                records += item;
            };
            member("ASMainScript.txt", script);
            member("room.txt", room);
            member("dot.bmp", bitmap(true));
            member("theme.wav", wave());
            member("voice.wav", wave());
            if (i == 29)
                records.replace(96 + 0x54, 4, little(8));
            game.add("scripts.eme", files + string(40, 0) + records + little(5));
        } else {
            game.add(i == 2 ? "opening.txt" : "ASMainScript.txt", script);
            game.add("room.txt", room);
            game.add("theme.wav", wave());
            game.add("voice.wav", i == 20 ? "RIFF" : wave());
            game.add("dot.bmp", i == 21 ? "BM" : bitmap(false));
        }
        const bool ready = i <= 2 || i == 22 || i == 23;
        game.check("emon", ready,
                   [](Game &mix) { mix.add("extras/nscr_sec.dat", "*start\nOther\\\nend\n"); });
        if (!ready)
            continue;
#ifdef __ANDROID__
        Output output;
        host.setSurface(output.window, 640, 360);
#endif
        game.expect("Enter", "Opening");
#ifdef __ANDROID__
        assert(output.pixel(115, 100) == 0xff);
#endif
        game.expect("Enter", "More");
        game.key("F5");
        game.expect("Enter", "Score 5");
#ifdef __ANDROID__
        assert(output.pixel(115, 100) == 0xff0000);
#endif
        game.expect("F9", "Opening");
        game.expect("Enter", "Score 5");
        game.key("F5");
        game.expect("Enter", i == 2 ? "Missed" : "Won");
        game.expect("F9", "Score 5");
        game.expect("Enter", i == 2 ? "Missed" : "Won");
        game.expect("Enter", "Bye");
        game.expect("Enter", "剧本已结束");
#ifdef __ANDROID__
        host.setSurface(nullptr, 0, 0);
#endif
        game.stop();
    }
}
static void playBcs(ocha::Engine &host, const fs::path &root) {
    // Exercise both LZSS windows. The second fixture starts its GMS pool with
    // a literal 'A' and an overlapping 3-byte match at dictionary slot FEE.
    auto literals = [](string_view s) {
        string out;
        while (!s.empty()) {
            auto part = s.substr(0, 8);
            out += char((1 << part.size()) - 1);
            out += part;
            s.remove_prefix(part.size());
        }
        return out;
    };
    for (int i = 0; i < 19; i++) {
        Game game(host, root / to_string(i));
        string rows, cells, pool = i == 1 ? "AAAA\0"s : "";
        auto value = [&](string s) {
            cells += little(3) + little(unsigned(pool.size()));
            pool += s + char(0);
        };
        auto row = [&]() { rows += little(4) + little(unsigned(cells.size() / 8)); };
        row();
        value("%seq%");
        value(i == 5 ? "%choice%" : "%name%");
        value(i == 1 ? "%text" : "%text%");
        value(i == 6 ? "%text%" : "%voice%");
        row();
        cells += little(1) + little(1);
        value("Author");
        value("\x81\xa1"s + "Comment");
        value("");
        row();
        cells += little(1) + little(2);
        value("Mina");
        value("One\\nTwo");
        value("v.wav");
        row();
        cells += little(1) + little(i == 7 ? 1 : 3);
        value("");
        value(i == 8 ? "Bad\\x" : "Sky");
        value("");
        row();
        cells += little(1) + little(5);
        value("Rain");
        value("Done");
        value("");
        if (i == 2)
            rows.replace(12, 4, little(3));
        if (i == 3)
            cells.replace(4, 4, little(999999));
        if (i == 4)
            cells.replace(32, 4, little(2));
        if (i == 9)
            pool.pop_back();
        if (i == 10)
            cells.replace(4, 4, little(1));
        for (char &b : pool)
            b = char(~b);
        string compressed = literals(pool);
        if (i == 1)
            compressed =
                "\xfd\xbe\xee\xff"s + pool.substr(4, 6) + literals(string_view(pool).substr(10));
        if (i == 11)
            compressed += char(0);
        string group =
            "GMS"s + string(7, 0) + little(unsigned(pool.size())) + string(2, 0) + compressed;
        if (i == 12)
            group[0] = 'X';
        string table = rows + cells + group;
        string scene = "BCS\0"s + little(i == 13 ? 0xffffffff : unsigned(table.size())) +
                       little(5) + little(0) + little(20) + little(unsigned(group.size())) +
                       literals(table);
        if (i == 14)
            scene.pop_back();
        if (i == 15)
            scene += char(0);
        if (i == 16)
            game.add("two.bcs", scene);
        if (i != 17)
            game.add("v.wav", i == 18 ? "RIFF" : wave());
        game.add("one.bcs", scene);
        game.check("glib", i < 2,
                   [](Game &mix) { mix.add("extras/nscr_sec.dat", "*start\nOther\\\nend\n"); });
        if (i >= 2)
            continue;
        game.expect("Enter", "Mina");
        game.key("F5");
        auto second = game.key("Enter");
        assert(second.find("Sky") != string::npos && second.find("Mina") == string::npos);
        game.expect("Enter", "Done");
        game.expect("F9", "One");
        game.expect("Enter", "Sky");
        game.expect("Enter", "Rain");
        game.expect("Enter", "剧本已结束");
        game.stop();
    }
}
static void playTanuki(ocha::Engine &host, const fs::path &root) {
    for (int i = 0; i < 17; ++i) {
        Game game(host, root / to_string(i));
        string body = "%seq%,%voice%,%name%,%text%\r\n"
                      "1,,,\x81\xa1"
                      "Opening\r\n"
                      "2,voice/v.wav,Mina,\"Rain, wind\\nGo\"\r\n"
                      "3,,,Clouds\r\n4,,Jun,\"A \"\"quiet\"\" night\"\r\n";
        auto change = [&](string before, string after) {
            body.replace(body.find(before), before.size(), after);
        };
        if (i == 1)
            body = "%name%,%text%\nMina,\"Rain, wind\nGo\"\n,Clouds\nJun,Night\n";
        if (i == 2)
            change("Clouds", "\"Unclosed");
        if (i == 3)
            change("Jun,", "Jun,extra,");
        if (i == 4)
            change("%name%", "%voice%");
        if (i == 5)
            change("%name%", "%jump%");
        if (i == 6)
            change("3,,,", "1,,,");
        if (i == 7)
            change("2,voice", "-1,voice");
        if (i == 8)
            change("voice/v.wav", "../v.wav");
        if (i == 9)
            change("Clouds", "Bad\\command");
        if (i == 10)
            body = "%text%\n\x81\xa1\n";
        if (i == 11)
            change("Clouds", "\"Clouds\"test");
        if (i == 12)
            change("Clouds", string(1, '\0'));
        if (i == 13)
            game.add("datascn.tac/another.csv", body);
        if (i == 16) {
            game.add("datascn.tac", "Unsupported original archive");
            game.add("datapic.tac", "Original resource pack");
        }
        if (i != 14)
            game.add("voice/v.wav", i == 15 ? "RIFF" : wave());
        game.add(i == 16 ? "optional/datascn.tac/intro.csv" : "datascn.tac/intro.csv", body);
        game.check("tanuki", i < 2,
                   [](Game &mix) { mix.add("extras/nscr_sec.dat", "*start\nOther\\\nend\n"); });
        if (i == 2) {
            // Twine is earlier in this registration order, NScripter is later.
            game.add("extras/index.html", "<tw-storydata startnode=\"1\"><tw-passagedata "
                                          "pid=\"1\">Another</tw-passagedata></tw-storydata>");
            put(game.root / "index.tsv", game.files);
            auto info = host.analyze(game.root.string(), false);
            assert(info.find("engine_id\ttwine\n") != string::npos);
            assert(info.find("playable\tyes\n") != string::npos);
        }
        if (i >= 2)
            continue;
        game.expect("Enter", "Rain, wind");
        game.key("F5");
        game.expect("Enter", "Clouds");
        game.expect("Enter", "Jun");
        game.expect("F9", "Mina");
        game.expect("Enter", "Clouds");
        game.expect("Enter", i ? "Night" : "quiet");
        game.expect("Enter", "剧本已结束");
        game.stop();
    }
}
} // namespace native_scenarios

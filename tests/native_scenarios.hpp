#pragma once
#include "frame_json.hpp"
#include <map>

// Exercise the real import -> open -> controller -> save path on both hosts.
namespace native_scenarios {
struct Cases {
    unsigned opened = 0, rejected = 0;
};
static map<string, Cases> results;
static vector<pair<string, fs::path>> playable;
static void report(const fs::path &root) {
    unsigned opened = 0, rejected = 0;
    for (const auto &[id, cases] : results) {
        assert(cases.opened && cases.rejected);
        cout << "PASS scenarios " << id << " opened=" << cases.opened
             << " rejected=" << cases.rejected << endl;
        opened += cases.opened;
        rejected += cases.rejected;
    }
    string manifest;
    for (const auto &[id, folder] : playable)
        manifest += id + "\t" + folder.lexically_relative(root).generic_string() + "\n";
    put(root / "playable.tsv", manifest);
    cout << results.size() << " native scenario suites, " << opened << " playable inputs and "
         << rejected << " unsupported or malformed inputs verified" << endl;
}
struct Game : ocha::test::FrameSession {
    fs::path root;
    string files;
    Game(ocha::Engine &host, const fs::path &root) : FrameSession(host), root(root) {}
    void start() { open(root.string()); }
    void add(const string &name, const string &data) {
        put(root / "data" / "Game" / name, data);
        files += to_string(data.size()) + "\tGame/" + name + "\n";
    }
    void check(const string &id, bool ready, void (*addLaterGame)(Game &) = nullptr) {
        put(root / "title.txt", "Script test");
        put(root / "index.tsv", files);
        auto info = host.analyze(root.string(), false);
        if (info.find("engine_id\t" + id + "\n") == string::npos ||
            info.find(ready ? "playable\tyes\n" : "playable\tno\n") == string::npos) {
            cerr << root << '\n' << info << endl;
            abort();
        }
        if (ready) {
            start();
            playable.emplace_back(id, root);
            ++results[id].opened;
        } else {
            // A confirmed but unsupported original owns the result even when
            // another installed engine could run a different file in the folder.
            if (addLaterGame) {
                addLaterGame(*this);
            } else {
                add("extras/other.gb", gameBoyTestRom());
                add("extras/index.html", "<script src=\"c2runtime.js\"></script>");
                add("extras/c2runtime.js", "function cr_createRuntime(){}");
            }
            put(root / "index.tsv", files);
            auto mixed = host.analyze(root.string(), false);
            auto field = [](const string &result, const string &name) {
                auto pos = result.find(name + "\t");
                if (pos == string::npos)
                    return string();
                return result.substr(pos, result.find('\n', pos) - pos);
            };
            if (mixed.find("playable\tno\n") == string::npos ||
                mixed.find("engine_id\t" + id + "\n") == string::npos ||
                mixed.find("local-web/1") != string::npos ||
                field(mixed, "entry") != field(info, "entry") ||
                field(mixed, "reason") != field(info, "reason")) {
                cerr << root << "\nOriginal:\n" << info << "\nWith other entries:\n" << mixed << endl;
                abort();
            }
            ++results[id].rejected;
        }
    }
    string key(const char *code) {
        host.dispatchInput(code, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
        return frame(.1f);
    }
    void expect(const char *code, const string &part) {
        string result = key(code);
        if (result.find(part) == string::npos) {
            cerr << root << " expected " << part << " received " << result << endl;
            abort();
        }
    }
    void stop() {
        OchaEvent stop{};
        stop.type = OCHA_STOP;
        host.dispatch(stop);
    }
};
#include "fixture_bytes.hpp"
static void playAI6(ocha::Engine &host, const fs::path &root) {
    auto imm = [](unsigned n) {
        return string{char(0x32), char(n >> 24), char(n >> 16), char(n >> 8), char(n)};
    };
    auto wait = imm(256) + imm(1) + imm(27) + "\x18\xff"s;
    auto say = [](const string &s) { return char(11) + s + char(0); };
    auto number = imm(0) + imm(11) + char(0x18);
    string main = little(0) + imm(8) + imm(3) + char(0x36) + imm(7) + char(0x0e);
    main += say("First ") + imm(7) + char(4) + number + wait;
    main += imm(7) + char(4) + imm(24) + char(0x42) + char(0x14);
    size_t at = main.size();
    main += little(0) + "\x33NEXT.MES\0"s + imm(1) + imm(22) + char(0x18);
    main += say("Back") + wait + char(0);
    main.replace(at, 4, imm(unsigned(main.size() - 4)).substr(1));
    main += say("Wrong") + wait + char(0);
    for (int i = 0; i < 9; i++) {
        Game game(host, root / to_string(i));
        auto voice = imm(0) + "\x33voice.wav\0"s + imm(1) + imm(17) + char(0x18);
        string nested = little(0) + voice + say("Nested") + wait;
        if (i != 7)
            game.add("voice.wav", wave());
        if (i == 8)
            game.add("voice.ogg", "ambiguous");
        if (i == 2)
            nested += char(0x1a);
        if (i == 3)
            nested += char(0x32);
        if (i == 4)
            nested += "\x15\0\0\0\x02"s;
        if (i == 5)
            nested += "\x15\0\0\0\0"s;
        game.add("AI6Win.ini", i == 6 ? "[Script]\nStart=missing.mes"
                                      : "[Script]\nStartScript=\"Story\\intro.mes\"\n");
        game.add("Story/intro.mes", main);
        if (i != 1)
            game.add("next.mes", nested + char(0));
        game.check("ai6win", !i);
        if (i)
            continue;
        game.expect("Enter", "First 24");
        game.expect("Enter", "Nested");
        game.key("F5");
        game.expect("Enter", "Back");
        game.expect("F9", "Nested");
        game.stop();
    }
    cout << "PASS AI6WIN stack, JZ, module return, save, audio paths, malformed operands and runaway loop"
         << endl;
}
static void playPal(ocha::Engine &host, const fs::path &root) {
    string text = "_";
    auto record = [&](const string &msg) {
        unsigned offset = unsigned(text.size());
        text += little(0) + msg + char(0);
        return offset;
    };
    auto who = record("Teacher"), prompt = record("Your turn"), left = record("West"),
         right = record("East");
    string code = "Sv20" + little(0) + little(16);
    auto op = [&](unsigned ins) { code += little(65536 + ins); };
    auto push = [&](unsigned v) {
        op(31);
        code += little(v);
    };
    auto ext = [&](unsigned fn) {
        op(23);
        code += little(fn) + little(5);
    };
    auto message = [&](unsigned id) {
        push(0);
        push(id);
        push(who);
        push(0);
        ext(0x20002);
    };
    op(21);
    message(prompt);
    push(1);
    ext(0x60001);
    for (unsigned i = 0; i < 3; i++) {
        push(i);
        push(i == 2 ? 0 : 1);
        push(80 * i);
        push(100);
        push(i + 1);
        push(i == 0 ? left : i == 1 ? right : record("Hidden"));
        ext(0x60002);
    }
    ext(0x60003);
    op(21);
    auto label = [&]() { return little(unsigned(code.size()) - 12); };
    string first = label();
    op(11);
    code += little(3);
    message(record("Sunset"));
    op(21);
    string second = label();
    message(record("Sunrise"));
    auto broken = code.size();
    op(21);
    string third = label();
    message(record("Dusk"));
    op(24);
    for (int i = 0; i < 6; ++i) {
        Game game(host, root / to_string(i));
        string program = code;
        if (i == 1)
            program.replace(broken, 4, little(65536 + 2047));
        if (i == 2)
            program.replace(8, 4, little(9));
        game.add("Script.src", program);
        game.add("Point.dat", i == 3 ? third + little(100000) + first : third + second + first);
        if (i != 4)
            game.add("Text.dat", i == 5 ? text.substr(0, 5) : text);
        game.add("voice.055", "VAFSH");
        game.check("softpal", !i);
        if (i)
            continue;
        game.expect("Enter", "Your turn");
        auto options = game.key("Enter");
        assert(options.find("East") != string::npos && options.find("West") != string::npos &&
               options.find("Hidden") == string::npos);
        game.key("F5");
        game.expect("Enter", "Dusk");
        game.expect("Enter", "Sunset");
        game.expect("F9", "West");
        game.key("ArrowDown");
        game.expect("Enter", "Sunrise");
        game.key("F5");
        game.expect("F9", "Sunrise");
        game.stop();
    }
    cout << "PASS Softpal Sv20 entry, reversed labels, calls, hidden choice, both routes and bad "
            "branch rejection"
         << endl;
}
static void playSS(ocha::Engine &host, const fs::path &root) {
    string menu = "#z00\na[3] = sel(\"Start\", \"Exit\")\nswitch (a[3]) {\n"
                  "case (0) jump(\"opening\")\ncase (1) owari\n}\n";
    for (int i = 0; i < 5; ++i) {
        Game game(host, root / to_string(i));
        game.add("Gameexe.ini", "#WINDOW_WIDTH = 1280\n#WINDOW_HEIGHT = 720\n");
        game.add("_menu.ss", i == 4 ? "#z00\njump(\"../outside\")\n" : menu);
        if (i != 1)
            game.add("opening.ss", i == 2   ? "#z00\njump(\"opening\")\n"
                                   : i == 3 ? "#z00\n$unsupported()\n"
                                            : "#z00\na[6] = 1\na[6] += 1\nswitch(a[6]) {\ncase(2) "
                                              "jump(\"route\")\n}\nowari\n");
        game.add("route.ss", "#z00\n\"Crossed\"r\n\"River\"r\nowari\n");
        game.check("siglus", !i);
        if (i)
            continue;
        game.expect("Enter", "Start");
        game.expect("Enter", "Crossed");
        game.key("F5");
        game.expect("Enter", "River");
        game.expect("F9", "Crossed");
        game.stop();
    }
    cout << "PASS Siglus SS selection, variables, scene jumps, save, invalid scenes and bounded "
            "loops"
         << endl;
}
static void playAdvHD(ocha::Engine &host, const fs::path &root) {
    auto message = [](const string &line) {
        return char(0x14) + little(7) + "char\0"s + line + "%K%P\0"s;
    };
    auto item = [](const string &label) { return "\1\0"s + label + string(4, 0); };
    string script =
        "\x33"s + "bg\0room.bmp\0\0\0"s + "\x15%LCCaptain\0"s + message("Destination\\nport");
    script += "\x0f\2"s + item("Sail") + char(6);
    auto jump = script.size();
    script += little(0) + item("Dock") + "\7PORT\0"s;
    script.replace(jump, 4, little(unsigned(script.size())));
    script += message("Sea") + char(255);
    for (int i = 0; i < 12; ++i) {
        Game game(host, root / to_string(i));
        string main = script;
        if (i == 1)
            main.replace(jump, 4, little(2));
        if (i == 2)
            main.replace(jump, 4, little(0));
        auto port = message("Pier") + char(i == 3 ? 0xc1 : 255);
        if (i == 4)
            port.pop_back();
        auto bg = bitmap(true);
        if (i == 6)
            bg.resize(32);
        string arc =
            little(2) + "WS2\0"s + little(2) + little(28) + "BMP\0"s + little(1) + little(62);
        auto add = [&](string name, const string &bytes, unsigned offset) {
            name.resize(9);
            arc += name + little(unsigned(bytes.size())) + little(offset);
        };
        add("start", main, 79);
        add("port", port, unsigned(79 + main.size()));
        add(i == 5 || i == 7 || i == 8 ? "hall" : "room", bg,
            unsigned(79 + main.size() + port.size()));
        auto imagePack = [&](string name) {
            name.resize(9);
            return little(1) + "BMP\0"s + little(1) + little(16) + name + little(unsigned(bg.size())) +
                   little(33) + bg;
        };
        game.add(i == 7 ? "Script.arc" : "Rio.arc", arc + main + port + bg);
        game.add("Chip.arc", i == 10 ? "broken" : imagePack(i == 7 || i == 9 ? "ROOM" : "chip"));
        if (i == 8)
            game.add("BG.arc", imagePack("room"));
        if (i == 11)
            game.add("Script.arc", arc + main + port + bg);
        bool valid = i == 0 || i == 7 || i == 8;
        game.check("advhd", valid);
        if (!valid)
            continue;
#ifdef __ANDROID__
        Output output;
        host.setSurface(output.window, 640, 360);
#endif
        game.expect("Enter", "Captain");
#ifdef __ANDROID__
        assert(output.pixel(100, 100) == 0x0000ff);
        host.setSurface(nullptr, 0, 0);
#endif
        game.expect("Enter", "Sail");
        game.key("F5");
        game.expect("Enter", "Sea");
        game.expect("F9", "Dock");
        game.key("ArrowDown");
        game.expect("Enter", "Pier");
        game.key("F5");
        game.expect("F9", "Pier");
        game.stop();
    }
    cout << "PASS AdvHD original ARC, WS2 file jump, choices, replay, split backgrounds, invalid "
            "graph, duplicate and missing resources"
         << endl;
}
static void playShSystem(ocha::Engine &host, const fs::path &root) {
    auto address = [](size_t n) { return string{char(n >> 16), char(n >> 8), char(n)}; };
    auto message = [](string line) {
        string args;
        for (int i = 0; i < 4; ++i)
            args += "\x02\x0d\0\xff"s;
        return "\x03\x0d\x33\xff"s + args + char(1) + line + "\0\0"s;
    };
    string scene = "SHSysSC\0"s + string(8, 0) + message("Ann\\nFirst");
    scene += "\x2a\x0d\1\xff\0\2"s;
    auto first = scene.size();
    scene += string(6, 0);
    scene.replace(first, 3, address(scene.size()));
    scene += message("Unselected") + char(0xff);
    scene.replace(first + 3, 3, address(scene.size()));
    scene += message("Last") + char(0xff);
    scene.replace(8, 3, address(scene.size()));
    for (int i = 0; i < 7; i++) {
        Game game(host, root / to_string(i));
        auto data = scene;
        if (i == 2)
            data.pop_back();
        if (i == 3)
            data.replace(first + 3, 3, address(first));
        if (i == 4)
            data.replace(first + 3, 3, address(16));
        if (i == 5)
            data[18] = 0x43;
        if (!i)
            game.add("prologue.hst", data);
        else
            game.add("main.hxp", "SHS6" + little(2) + little(16) +
                                     little(16 + unsigned(data.size())) + data +
                                     (i == 6 ? data : "image"));
        game.check("shsystem", i < 2);
        if (i >= 2)
            continue;
        game.expect("Enter", "First");
        game.key("F5");
        game.expect("Enter", "Last");
        game.expect("F9", "First");
        game.stop();
    }
    cout << "PASS SH System standalone and HXP, script call, literal switch, offset validation and "
            "replay"
         << endl;
}
static void playQlie(ocha::Engine &host, const fs::path &root) {
    string source = R"(@@top
\var,int,route\cal,route=2
Morning

^select,Travel,Stay^selectlabel,@@road,@@home
\if,route>=2
\sub,avg_selectcurlabel,"branch.s"
\else
Invalid

\end
Evening

\scp,sys\r
)";
    for (int i = 0; i < 5; ++i) {
        Game game(host, root / to_string(i));
        game.add("scenario/root.s", i == 4 ? source + "\\else\n" : source);
        if (i != 1) {
            string chapter = "@@road\nMountains\n\n\\ret\n@@home\nGarden\n\n";
            chapter += i == 2 ? "\\go,@@missing,self\n" : i == 3 ? "\\unknown\n" : "\\ret\n";
            game.add("scenario/branch.s", chapter);
        }
        game.check("qlie", !i);
        if (i)
            continue;
        game.expect("Enter", "Morning");
        game.expect("Enter", "Travel");
        game.key("F5");
        game.expect("Enter", "Mountains");
        game.expect("Enter", "Evening");
        game.expect("F9", "Stay");
        game.key("ArrowDown");
        game.expect("Enter", "Garden");
        game.key("F5");
        game.expect("Enter", "Evening");
        game.expect("F9", "Garden");
        game.stop();
    }
    cout << "PASS QLIE AVG paragraph, labels, conditional choice, subscript, return, replay and "
            "bad route"
         << endl;
}
static void playSLG(ocha::Engine &host, const fs::path &root) {
    auto cmd = [](int op) { return char(op) + little(3 << 16); };
    auto line = [&](const string &text) {
        return cmd(15) + little(0) + little(1) + "Hero\0\1"s + text + string(12, 0) + cmd(17);
    };
    string code = line("Before") + cmd(19);
    size_t address = code.size();
    code += little(0) + line("Not reached") + cmd(45);
    code.replace(address, 4, little(unsigned(code.size())));
    code += line("After") + cmd(45);
    for (int i = 0; i < 7; ++i) {
        Game game(host, root / to_string(i));
        string src = code, sfn = "map";
        sfn.resize(64);
        if (i == 2)
            src.pop_back();
        if (i == 3)
            src.replace(address, 4, little(0));
        if (i == 4)
            src.replace(address, 4, little(2));
        if (i == 5)
            sfn.pop_back();
        if (i == 6)
            src[src.size() - 5] = char(0x7e);
        if (i == 0) {
            game.add("main.sd", src);
            game.add("MAIN.SFN", sfn);
        } else {
            auto member = [](string name, unsigned offset, unsigned len) {
                name.resize(256);
                return name + little(offset) + little(0) + little(len) + little(0);
            };
            string archive = "SZS100__" + little(0) + little(2);
            archive += member("main.sd", 560, unsigned(src.size()));
            archive += member("main.sfn", 560 + unsigned(src.size()), unsigned(sfn.size()));
            game.add("script.szs", archive + src + sfn);
        }
        game.check("slg", i < 2);
        if (i >= 2)
            continue;
        game.expect("Enter", "Before");
        game.key("F5");
        game.expect("Enter", "After");
        game.expect("F9", "Before");
        game.stop();
    }
    cout << "PASS SLG 3.x SD and SZS, message records, click waits, jump, END and invalid SFN"
         << endl;
}
static void playMSC(ocha::Engine &host, const fs::path &root) {
    auto field = [](const string &s) { return little(unsigned(s.size())) + s; };
    auto msg = [&](const string &s) { return "\5\0\0"s + little(0) + field(s); };
    auto intro = "\1\0"s + field("Harbor") + "\1\x0d\0"s + little(0) + field("Chapter") + field("");
    auto program = "\0\0"s + little(23) + little(9) + char(0) + little(2) +
                   little(unsigned(intro.size())) + little(0) + intro;
    program += msg("Early_rMorning") + msg("Night");
    for (int i = 0; i < 5; ++i) {
        Game game(host, root / to_string(i));
        string src = program;
        if (i == 1)
            src.pop_back();
        if (i == 2)
            src.replace(15, 4, little(2));
        if (i == 3)
            src += "\2\x12"s;
        if (i == 4)
            src.replace(6, 4, little(0xfffffff0));
        game.add("chapter.msc", src);
        game.check("propeller", !i);
        if (i)
            continue;
        game.expect("Enter", "Morning");
        game.key("F5");
        game.expect("Enter", "Night");
        game.expect("F9", "Early");
        game.stop();
    }
    cout << "PASS Propeller MSC title, chapter, messages, label boundaries, replay and strict "
            "opcode rejection"
         << endl;
}
static void playHcb(ocha::Engine &host, const fs::path &root) {
    auto str = [](const string &s) { return char(s.size() + 1) + s + char(0); };
    auto num = [](int v) { return string{char(12), char(v)}; };
    auto sys = [](int id) { return string{char(3), char(id), char(0)}; };
    auto print = [&](string message) { return num(0) + char(14) + str(message) + sys(0) + sys(1); };
    string function = "\1\1\0\x10\xfe"s + num(3) + char(28) + char(5);
    unsigned entry = 4 + unsigned(function.size());
    auto check = num(2) + char(2) + little(4) + char(20) + num(6) + char(34);
    string code = function + "\1\0\1"s + check + char(7);
    auto patch = code.size();
    code += little(0) + print("Collect") + char(20) + num(7) + char(31) + char(7);
    auto input = code.size();
    code += little(0) + print("Confirmed") + char(4);
    auto finish = little(4 + unsigned(code.size()));
    code.replace(input, 4, finish);
    code.replace(patch, 4, finish);
    code += char(4);
    string header = little(entry) + little(2) + "\x08\0"s + str("Book") + "\2\0\2"s +
                    str("TextPrint") + char(0) + str("InputGetDown") + "\0\0"s;
    for (int i = 0; i < 6; ++i) {
        Game game(host, root / to_string(i));
        string data = little(4 + unsigned(code.size())) + code + header;
        if (i == 1)
            data.pop_back();
        if (i == 2)
            data.replace(input + 4, 4, little(6));
        if (i == 3)
            data.replace(data.size() - header.size(), 4, little(1));
        if (i == 4)
            data[data.find("InputGetDown")] = 'X';
        if (i == 5)
            data[entry + 1] = 4;
        game.add("story.hcb", data);
        game.check("fvp", !i);
        if (i)
            continue;
        game.expect("Enter", "Collect");
        game.key("F5");
        game.expect("Enter", "Confirmed");
        game.expect("F9", "Collect");
        game.stop();
    }
    cout << "PASS Favorite HCB entry, argument, integer return, declared syscalls, key bit test "
            "and replay"
         << endl;
}
static void playYbn(ocha::Engine &host, const fs::path &root) {
    auto decl = [](string cmd) { return cmd + "\0\1value\0\0\0"s; };
    string dictionary =
        "YSCM" + little(480) + little(3) + little(0) + decl("_") + decl("WORD") + decl("unknown");
    string commands, attrs, values;
    auto word = [&](int id, int type, string value) {
        commands += string{char(id), 1, 0, 0};
        attrs +=
            little(type << 16) + little(unsigned(value.size())) + little(unsigned(values.size()));
        values += value;
    };
    word(1, 0, "North\xef\xf3"s);
    word(1, 0, "ward\xef\xf2"s);
    string quoted = "\"South\\p\"";
    word(0, 3, char(0x4d) + string{char(quoted.size()), 0} + quoted);
    string table = "YSTB" + little(480) + little(3) + little(12) + little(36) +
                   little(unsigned(values.size())) + little(0) + little(0) + commands + attrs +
                   values;
    for (int i = 0; i < 6; ++i) {
        Game game(host, root / to_string(i));
        auto data = table;
        if (i == 1)
            data[40] = 2;
        if (i == 2)
            data.pop_back();
        if (i == 3)
            data.replace(52, 4, little(0xffffffff));
        if (i == 4)
            data[4] = 0;
        game.add("ysc.ybn", dictionary);
        game.add("ys00001.ybn", data);
        if (i == 5)
            game.add("ys00002.ybn", data);
        game.check("yuris", !i);
        if (i)
            continue;
        game.expect("Enter", "North");
        game.expect("Enter", "Northward");
        game.key("F5");
        game.expect("Enter", "South");
        game.expect("F9", "Northward");
        game.stop();
    }
    cout << "PASS YU-RIS YSCM dispatch, raw and expression attributes, wait, clear, save, invalid "
            "offsets and ambiguous entry"
         << endl;
}
static void playGLS(ocha::Engine &host, const fs::path &root) {
    string xml = R"(<?xml version="1.0"?>
<xscript><code>
<!-- <msg text="ignored"/> -->
<msg name="Lee" text="Rose &amp; Lily"/>
<msg text='Blue&#32;sky' name='Ann'></msg>
</code></xscript>)";
    for (int i = 0; i < 7; ++i) {
        Game game(host, root / to_string(i));
        auto doc = xml;
        if (i == 2)
            doc.insert(doc.find("</code>"), "<jump to='scene2'/>");
        if (i == 3)
            doc.replace(doc.find("&amp;"), 5, "&external;");
        if (i == 4)
            doc.pop_back();
        if (i == 5)
            doc = "<xscript><code></code></xscript>";
        if (i == 6)
            doc.insert(doc.find("text='Blue"), "name='duplicate' ");
        if (i == 1) {
            string utf16 = "\xff\xfe"s;
            for (char c : doc)
                utf16 += string{c, 0};
            string name = "book.srcxml";
            string header(84, 0), record(36, 0);
            header.replace(0, 6, "Entis\032");
            header.replace(8, 4, little(0x02000400));
            header.replace(64, 8, "DirEntry");
            header.replace(72, 4, little(44 + unsigned(name.size())));
            header.replace(80, 4, little(1));
            record.replace(0, 4, little(unsigned(utf16.size())));
            record.replace(16, 4, little(60 + unsigned(name.size())));
            game.add("Book.noa", header + record + little(unsigned(name.size())) + name + utf16);
        } else
            game.add("Book.srcxml", doc);
        game.check("entis_gls", i < 2);
        if (i >= 2)
            continue;
        game.expect("Enter", "Rose & Lily");
        game.key("F5");
        game.expect("Enter", "Blue sky");
        game.expect("F9", "Rose & Lily");
        game.stop();
    }
    for (int i = 0; i < 5; ++i) {
        Game game(host, root / ("project" + to_string(i)));
        game.add("main.srcxml", R"(<xscript><debug editor="edit" src="demo.txt"/><code>
            <call l="1" target="route@begin"/><msg name="" text="After return"/>
            <return value=""/></code></xscript>)");
        string route = R"(<xscript><code><msg text="Skip"/><label id="begin"/>
          <goto label="chapter"/><msg text="Wrong"/><label id="chapter"/>
          <bg src="sea.bmp" time="250"/>
          <msg l="20" name="Captain" char_id="-1" frame_id="-1" voices="" text="Board"/>
          <return value=""/></code></xscript>)";
        if (i == 1)
            route.replace(route.find("chapter"), 7, "absent");
        if (i == 2)
            route.replace(route.find("chapter"), 7, "begin");
        if (i != 3)
            game.add("route.srcxml", route);
        if (i != 4)
            game.add("sea.bmp", bitmap(false));
        game.check("entis_gls", !i);
        if (i)
            continue;
        game.expect("Enter", "Board");
        game.key("F5");
        game.expect("Enter", "After return");
        game.expect("F9", "Board");
        game.stop();
    }
    cout << "PASS Entis GLS direct UTF-8 and NOA UTF-16, entities, save, invalid nodes and "
            "unsupported commands"
         << endl;
}
static void playLeaf(ocha::Engine &host, const fs::path &root) {
    auto word = [](size_t n) { return string{char(n), char(n >> 8)}; };
    auto pack = [&](const vector<string> &entries) {
        string table = word(entries.size()), body;
        for (auto &item : entries) {
            table += word(2 + entries.size() * 2 + body.size());
            body += item;
        }
        return table + body;
    };
    auto scene = [&](const vector<string> &events, const vector<string> &messages) {
        auto code = pack(events), text = pack(messages);
        return word(8) + word(8 + code.size()) + word(code.size()) + word(text.size()) + code +
               text;
    };
    string program = "\x47\x01\x02\x48\x01\x01\x3d\x01\x03\x01\x00\x54\x00"s;
    program += "\x05\x01\x02\x02\x00\x03\x03\x04\x01\x00\x04\x01\x01"s;
    auto first =
        scene({"\0"s, program}, {"\x82\xa0k\x82\xa2p$"s, "\x82\xa4$"s, "\x82\xa6$"s, "\x82\xa8$"s});
    auto second = scene({"\x54\x00\0"s, "\x54\x01\0"s}, {"\x82\xa9p$"s, "\x82\xabp$"s});
    for (int i = 0; i < 6; ++i) {
        Game game(host, root / to_string(i));
        auto data = first;
        if (i == 2)
            data.replace(2, 2, word(9));
        if (i == 3)
            data.replace(12, 2, word(0xffff));
        if (i == 4)
            data[data.find(program) + 19] = char(200);
        if (i == 1) {
            auto member = [&](string name, unsigned off, unsigned size) {
                name.resize(24);
                return name + little(off) + little(size);
            };
            game.add("script.pak", "KCAP" + little(2) +
                                       member("SCN000.dat", 72, unsigned(first.size())) +
                                       member("SCN001.dat", 72 + unsigned(first.size()),
                                              unsigned(second.size())) +
                                       first + second);
        } else {
            game.add("SCN000.dat", data);
            if (i != 5)
                game.add("SCN001.dat", second);
        }
        game.check("leaf", i < 2);
        if (i >= 2)
            continue;
        game.expect("Enter", "あ");
        game.expect("Enter", "あい");
        game.expect("Enter", "え");
        game.key("F5");
        game.expect("Enter", "か");
        game.expect("F9", "お");
        game.key("ArrowDown");
        game.expect("Enter", "き");
        game.stop();
    }
    cout << "PASS Leaf SCN and KCAP flags, two waits, choice offsets, scene switch and broken "
            "section rejection"
         << endl;
}
static void playNss(ocha::Engine &host, const fs::path &root) {
    const string boot = R"(#include "nss/level.nss"
chapter main {
  level();
  Exit();
}
)";
    const string level = R"(function level(){
 CreateName("board");
 CreateColor("board/bg",1,center,middle,1280,720,"blue");
 WaitKey();
 CreateColor("board/front",2,0,0,256,256,"red");
 Move("board/front",200,@256,@0,null,true);
 WaitKey();
 Delete("board");
}
)";
    for (int i = 0; i < 5; ++i) {
        Game game(host, root / to_string(i));
        game.add("nss/boot.nss", boot);
        if (i != 1)
            game.add("nss/level.nss", i == 2   ? "function level(){WaitKey();Bad();}"
                                      : i == 3 ? "function level(){level();}"
                                      : i == 4 ? boot
                                               : level);
        game.check("nitroplus", !i);
        if (i)
            continue;
#ifdef __ANDROID__
        Output out;
        host.setSurface(out.window, 640, 360);
        assert(out.pixel(40, 40) == 0xff0000);
#endif
        game.key("Enter");
#ifdef __ANDROID__
        assert((out.pixel(100, 40) & 255) == 255);
#endif
        for (int frame = 0; frame < 4; frame++)
            game.frame(.1f);
#ifdef __ANDROID__
        assert(out.pixel(165, 40) == 0xff);
        host.setSurface(nullptr, 0, 0);
#endif
        game.expect("Enter", "章节已结束");
        game.stop();
    }
    cout << "PASS Nitroplus NSS include, key wait, relative motion, exit, missing script and "
            "recursion rejection"
         << endl;
}
static void playRld(ocha::Engine &host, const fs::path &root) {
    string header = "\0DLR"s + little(1) + little(276) + little(3);
    header.resize(276);
    auto line = [](string message) {
        return little(0x0207001c) + string(28, 0) + "Kai\0"s + message + char(0);
    };
    string scene = header + little(0x0100000c) + "One\0"s + line("Dawn") + line("Day");
    for (int i = 0; i < 7; ++i) {
        Game game(host, root / to_string(i));
        auto doc = scene;
        if (i == 1)
            doc.pop_back();
        if (i == 2)
            doc.replace(12, 4, little(2));
        if (i == 3)
            doc.replace(8, 4, little(0xffffffff));
        if (i == 4)
            doc.replace(284, 4, little(0x0206001c));
        if (i == 5)
            doc.replace(284, 4, little(0x0a000015));
        if (i == 6)
            game.add("other.rld", doc);
        game.add("story.rld", doc);
        game.check("exhibit", !i);
        if (i)
            continue;
        game.expect("Enter", "Dawn");
        game.key("F5");
        game.expect("Enter", "Day");
        game.expect("F9", "Dawn");
        game.stop();
    }
    cout << "PASS ExHIBIT RLD title, dialogue, save, invalid fields, unsupported menu and "
            "competing scene"
         << endl;
}
static void playSilkys(ocha::Engine &host, const fs::path &root) {
    auto be = [](unsigned v) {
        return string{char(v >> 24), char(v >> 16), char(v >> 8), char(v)};
    };
    auto push = [&](unsigned n) { return char(0x32) + be(n); };
    auto msg = [&](unsigned n) { return char(0x19) + be(n); };
    auto say = [](const string &line) { return char(11) + line + char(0); };
    for (int i = 0; i < 11; ++i) {
        Game game(host, root / to_string(i));
        string code = msg(0) + "3Eve\0"s + push(11) + push(29) + char(0x18);
        code += say("Begin") + "\x1c\0"s + say("Second line");
        code += push(8) + push(1) + char(0x35) + push(i == 1 ? 7 : 5) + char(0x42);
        auto test = code.size();
        code += char(0x14) + be(0);
        auto a = code.size();
        code += msg(1) + say("North");
        auto skip = code.size();
        code += char(0x15) + be(0);
        auto b = code.size();
        code += msg(2) + say("South");
        auto end = code.size();
        code += msg(3) + say("Final");
        if (i == 4)
            code += push(123) + char(0x18);
        if (i == 5)
            code += char(0x1b) + be(a);
        if (i == 6)
            code += char(0x15) + be(code.size());
        if (i == 7)
            code += char(0x0b);
        if (i == 8)
            code += char(0x34);
        code += char(0);
        code.replace(test + 1, 4, be(b + (i == 2)));
        code.replace(skip + 1, 4, be(end + (i == 9)));
        string mes = little(4) + little(0) + little(0) + little(a) + little(b) +
                     little(end + (i == 3)) + code;
        game.add("story.mes", mes);
        if (i == 10)
            game.add("other.mes", mes);
        game.check("silkys", i < 2);
        if (i >= 2)
            continue;
        auto first = game.key("Enter");
        assert(first.find("Eve") != string::npos && first.find("Begin") != string::npos &&
               first.find("Second line") != string::npos);
        game.expect("Enter", i ? "North" : "South");
        game.key("F5");
        game.expect("Enter", "Final");
        game.expect("F9", i ? "North" : "South");
        game.stop();
    }
    cout << "PASS Silky's Plus MES message table, name, both jumps, save, malformed targets, "
            "unsupported calls and multiple scenes"
         << endl;
}
static void playNekoSdk(ocha::Engine &host, const fs::path &root) {
    auto node = [](unsigned id, unsigned op, unsigned next, vector<string> fields) {
        string bytes = little(id) + little(0) + little(0) + little(op) + string(128, 0) +
                       little(next) + string(64, 0);
        fields.resize(33);
        for (auto &s : fields) {
            if (!s.empty())
                s += '\0';
            bytes += little(unsigned(s.size())) + s;
        }
        return bytes;
    };
    const string place = "\x5b\x97\xa7\x82\xbf\x8a\x47\x83\x8d\x81\x5b\x83\x68\x5d\x20"
                         "\x88\xca\x92\x75\x3a\x30";
    const string remove = "\x5b\x97\xa7\x82\xbf\x8a\x47\x8d\xed\x8f\x9c\x5d\x20"
                          "\x88\xca\x92\x75\x3a\x30";
    auto pak = [](initializer_list<pair<string,string>> source) {
        vector<pair<string,string>> items(source);
        string index;
        for (auto &[name, data] : items)
            index += little(unsigned(name.size())) + name + string(8, 0);
        index += string(4, 0);
        const unsigned start = 14 + unsigned(index.size());
        unsigned offset = start;
        size_t cursor = 0;
        for (auto &[name, data] : items) {
            unsigned key = 0;
            for (unsigned char c : name) key += c;
            auto at = cursor + 4 + name.size();
            index.replace(at, 4, little(offset ^ key));
            index.replace(at + 4, 4, little(unsigned(data.size()) ^ key));
            offset += unsigned(data.size());
            cursor += 4 + name.size() + 8;
        }
        string result = "NEKOPACK4A" + string(4, 0) + index;
        result.replace(10, 4, little(unsigned(index.size())));
        for (auto &[name, data] : items) result += data;
        return result;
    };
    for (int i = 0; i < 14; ++i) {
        Game game(host, root / to_string(i));
        auto pos = place;
        if (i == 7)
            pos.back() = '9';
        string book = "NEKOSDK_ADVSCRIPT2\0"s + little(7);
        book += node(20, 10, 90, {"", "bg\\horizon.bmp"});
        book += node(50, 5, i == 1 ? 20 : i == 2 ? 11 : 0, {"", "", "Last"});
        book += node(60, 5, 40, {"", "Rin", "First", "voice\\first.wav"});
        book += node(40, 14, 70, {remove});
        book += node(i == 3 ? 20 : 70, i == 4 ? 400 : 5, 80, {"", "", "Second"});
        book += node(90, 13, 60, {pos, "sc\\actor.bmp"});
        book += node(80, 21, 50, {});
        if (i == 5)
            book.pop_back();
        if (i == 6)
            book.replace(23 + 212, 4, little(0xffffffff));
        if (i == 13) {
            game.add("game.pak", pak({{"scr/scene.txt", book}, {"bg/Horizon.bmp", bitmap(true)},
                                      {"sc/actor.bmp", bitmap(false)}, {"voice/first.wav", wave()}}));
        } else {
            game.add("scr/scene.txt", book);
            game.add("readme.txt", "ordinary text");
            if (i == 8)
                game.add("scr/other.txt", book);
            if (i != 9)
                game.add("bg/Horizon.bmp", bitmap(true));
            game.add("sc/actor.bmp", i == 10 ? "BM" : bitmap(false));
            if (i != 11)
                game.add("voice/first.wav", i == 12 ? "RIFF" : wave());
        }
        game.check("nekosdk", !i || i == 13);
        if (i != 0 && i != 13)
            continue;
#ifdef __ANDROID__
        Output output;
        host.setSurface(output.window, 640, 360);
#endif
        game.expect("Enter", "First");
#ifdef __ANDROID__
        assert(output.pixel(105, 100) == 0xff0000);
#endif
        game.key("F5");
        game.expect("Enter", "Second");
#ifdef __ANDROID__
        assert(output.pixel(105, 100) == 0x0000ff);
#endif
        game.expect("Enter", "Last");
        game.expect("F9", "Rin");
#ifdef __ANDROID__
        assert(output.pixel(105, 100) == 0xff0000);
        host.setSurface(nullptr, 0, 0);
#endif
        game.stop();
    }
    cout << "PASS NekoSDK linked ADVSCRIPT2 nodes, NEKOPACK4A archive, sprites, background, WAV, replay, cycles and invalid dependencies"
         << endl;
}
static void playIgs(ocha::Engine &host, const fs::path &root) {
    auto op = [](unsigned n, unsigned sz = 4, unsigned param = 0) {
        return little(n | sz << 8 | param << 16);
    };
    auto literal = [&](unsigned n, const string &s) {
        return op(n, 4, unsigned(s.size()) << 8) + s;
    };
    auto page = [&](const string &s) { return literal(0, s) + op(0x54, 4, 1); };
    for (int i = 0; i < 10; ++i) {
        Game game(host, root / to_string(i));
        auto main = op(4, 8, 3) + little(18) + op(5, 8, 3) + little(4);
        main += op(6, 16) + little(3) + little(22) + little(36) + op(1);
        main += page("Start") + op(0x1c);
        main += op(0x1d, 8, 4);
        auto a = main.size();
        main += little(0) + "Hill" + op(0x1d, 8, 4);
        auto b = main.size();
        main += little(0) + "Road" + op(i == 1 ? 0x1c : 0x1b);
        main.replace(a, 4, little(unsigned(main.size()) + (i == 2)));
        main += page("High") + op(0x0d, 8);
        auto jump = main.size();
        main += little(0);
        main.replace(b, 4, little(i == 3 ? unsigned(a) : unsigned(main.size())));
        main += literal(2, "town.s");
        main.replace(jump, 4, little(unsigned(main.size())));
        main += op(1);
        auto town = page("Low") + op(i == 4 ? 0xab : 1);
        if (i == 5)
            town = page("Low") + op(0x0d, 8) + little(0);
        if (i == 6)
            town = literal(2, "start.s");
        if (i == 7)
            town = literal(0, "No wait") + op(1);
        if (i == 8)
            town.resize(3);
        game.add("start.s", main);
        if (i != 9)
            game.add("town.s", town);
        game.check("noesis", !i);
        if (i)
            continue;
        game.expect("Enter", "Start");
        game.expect("Enter", "Hill");
        game.key("F5");
        game.expect("Enter", "High");
        game.expect("F9", "Road");
        game.key("ArrowDown");
        game.expect("Enter", "Low");
        game.key("F5");
        game.expect("F9", "Low");
        game.stop();
    }
    cout << "PASS Noesis IGScript integer, jumps, click, both answers, file switch and replay" << endl;
}
static void playGsc(ocha::Engine &host, const fs::path &root) {
    auto word = [](unsigned n) { return little(n).substr(0, 2); };
    auto say = [&](unsigned index) {
        return word(0x51) + string(16, 0) + little(1) + little(index) + little(0);
    };
    string strings, table;
    for (string s : {"", "Guide", "Choose", " now", "Which?", "East", "West", "Sun", "Moon"}) {
        table += little(unsigned(strings.size()));
        strings += s + char(0);
    }
    for (int i = 0; i < 12; ++i) {
        Game game(host, root / to_string(i));
        string code = say(2) + word(0x52) + string(16, 0) + little(3) + little(0);
        code += word(0x53) + little(0);
        auto menu = code.size();
        code += word(14) + word(i == 2 ? 6 : 2) + little(4);
        code += little(unsigned(menu + 60)) + little(unsigned(menu + 96 + (i == 3))) + string(12, 0);
        code += little(5) + little(i == 4 ? 15 : 6) + string(24, 0);
        code += say(7) + word(5) + little(i == 5 ? 0 : unsigned(menu + 126));
        code += say(8) + word(i == 6 ? 0xd2 : 8);
        if (i == 7)
            code.replace(2, 4, little(37));
        string gsc = little(unsigned(36 + code.size() + table.size() + strings.size() + 9)) +
                     little(36) + little(unsigned(code.size())) + little(unsigned(table.size())) +
                     little(unsigned(strings.size())) + string(8, 0) + little(4) + little(1) +
                     code + table + strings + string(9, 0);
        if (i == 8)
            gsc.pop_back();
        if (i == 9)
            gsc.replace(36 + code.size() + 4, 4, little(0x7fffffff));
        if (i == 1 || i == 10) {
            string name = "story.gsc";
            name.resize(32);
            string xfl = "LB\1\0"s + little(40) + little(1) + name + little(0) +
                         little(unsigned(gsc.size())) + gsc;
            game.add("book.xfl", xfl);
            if (i == 10)
                game.add("second.xfl", xfl);
        } else {
            game.add("story.gsc", gsc);
            if (i == 11)
                game.add("other.gsc", gsc);
        }
        game.check("liarsoft", i < 2);
        if (i >= 2)
            continue;
        game.expect("Enter", "Choose now");
        game.expect("Enter", "East");
        game.key("F5");
        game.expect("Enter", "Sun");
        game.expect("F9", "West");
        game.key("ArrowDown");
        game.expect("Enter", "Moon");
        game.key("F5");
        game.expect("F9", "Moon");
        game.stop();
    }
    cout << "PASS Liar-soft GSC and XFL, append, clear, static menu, goto, both routes and replay"
         << endl;
}
} // namespace native_scenarios

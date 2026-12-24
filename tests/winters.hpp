#pragma once
#include "frame_json.hpp"
namespace native_scenarios {
namespace ifp_test {
struct File {
    unsigned type = 0;
    string data, mask;
};
static string archive(const vector<File> &files) {
    auto size = unsigned(files.size() * 16);
    string out = "IAGS_IFP_01     "s + little(1) + little(16) + little(16 + size) + little(0);
    out.resize(size + 32, 0);
    unsigned at = 32;
    for (auto &f : files) {
        out.replace(at, 16,
                    little(f.type + (f.mask.empty() ? 0 : 11u << 16)) +
                        little(unsigned(out.size())) + little(unsigned(f.data.size())) +
                        little(unsigned(f.mask.size())));
        out += f.data + f.mask;
        at += 16;
    }
    return out;
}
static string bitmap(unsigned color) {
    string data(58, 0);
    data.replace(0, 2, "BM");
    data.replace(2, 4, little(58));
    data.replace(10, 4, little(54));
    data.replace(14, 4, little(40));
    data.replace(18, 8, little(1) + little(1));
    data.replace(26, 4, little(0x180001));
    data.replace(34, 4, little(4));
    data.replace(54, 4, little(color));
    return data;
}
static string cap(const vector<pair<string, string>> &items, bool cfp = false) {
    unsigned head = cfp ? 32 : 24, stride = cfp ? 12 : 8;
    unsigned offset = head + stride * unsigned(items.size());
    string names;
    for (auto &[name, source] : items)
        names += name + "\r\n";
    if (!cfp)
        names += ":END\r\n";
    string out = cfp ? "CAPYBARA DAT 002" : "CAPYBARA DAT 001";
    if (cfp)
        out += little(0);
    out += little(offset) + little(unsigned(names.size()));
    out.resize(offset, 0);
    out += names;
    for (auto &[name, source] : items) {
        if (!name.empty()) {
            out.replace(head, 8, little(unsigned(out.size())) + little(unsigned(source.size())));
            out += source;
        }
        head += stride;
    }
    return out;
}
static string wide(unsigned id, unsigned a = 0, unsigned b = 0, unsigned c = 0, unsigned num = 0) {
    return little((id & 255) + ((id >> 8) << 16)) + little(a + (b << 16)) + little(c) + little(num);
}
static string named(unsigned id, unsigned num, unsigned a = 0, unsigned b = 0) {
    return wide(id + 0x800000u, a, b, 0, num);
}
static string script(const string &code, string labels, string refs, string files, string text) {
    auto out = "CAPYBARA ISD 001"s + little(unsigned(code.size()) + 16) + code +
               little(0x00ff00ff) + string(12, char(255));
    for (auto &s : {labels, refs, files, text})
        out += little(unsigned(s.size())) + s;
    return out;
}
} // namespace ifp_test
static void playWinters(ocha::Engine &host, const fs::path &root) {
    auto op = [](unsigned id, unsigned a, unsigned b = 0, unsigned c = 0) {
        return little(id | (a << 16)) + little(b | (c << 16));
    };
    auto block = [](const string &s) { return little(unsigned(s.size())) + s; };
    auto isd = [&](string code, string labels, string refs, string voices, string messages) {
        return "IAGS_ISD_02 "s + little(unsigned(code.size() + 8)) + code + string(8, char(255)) +
               block(labels) + block(refs) + block(voices) + block(messages);
    };
    auto pack = [](string data, unsigned type = 0x15) {
        return "IAGS_IFP_01     "s + little(1) + little(16) + little(32) + little(0) +
               little(type) + little(48) + little(unsigned(data.size())) + little(0) + data;
    };
    auto say = [&](int i) { return op(0x60, i, 0xffff); };
    auto script = [&](unsigned n, unsigned rotation = 0) {
        const string items[] = {"Red", "Blue", "Gold", "Grey"};
        const string outcomes[] = {"Apple", "Ocean", "Sun", "Mist"};
        string labels, refs, menu, lines;
        string code = say(0) + op(0x68, 1, 0xffff);
        for (unsigned i = 0; i < n; ++i) {
            menu += (i ? "," : "") + items[i];
            labels += "place" + to_string(i) + "\r\n";
            refs += "place" + to_string((n - 1 - i + rotation) % n) + "\r\n";
            lines += outcomes[i] + "\r\n";
            if (i + 1 < n)
                code += op(0xc70, 27 + i, 1, i + 1) + op(0x40, (n - 1 - i + rotation) % n) +
                        op(0x7e, 27 + i);
        }
        code += op(0x40, rotation);
        for (unsigned i = n - 1; i > 0; --i)
            code += op(0x7f, 26 + i);
        for (unsigned i = 0; i < n; ++i)
            code += op(0x4e, i) + say(i + 2) + op(0x40, n);
        code += op(0x4e, n) + say(n + 2);
        return isd(code, labels + "done\r\n", refs + "done\r\n", "",
                   "\x82\xa0\r\n" + menu + "\r\n" + lines + "Finish\r\n");
    };
    for (unsigned n = 2; n <= 4; ++n) {
        for (unsigned pick = 0; pick < n; ++pick) {
            Game game(host, root / (to_string(n) + "-" + to_string(pick)));
            if (pick == 1)
                game.add("CG.IFP", pack("asset", 11));
            game.add(pick == 0 ? "scr.ifp" : "SCR.IFP", pack(script(n, pick)));
            game.check("winters", true);
            game.expect("Enter", "あ");
            game.expect("Enter", "Red");
            game.key("F5");
            for (unsigned j = 0; j < pick; ++j)
                game.key("ArrowDown");
            const char *result[] = {"Apple", "Ocean", "Sun", "Mist"};
            game.expect("Enter", result[pick]);
            game.expect("Enter", "Finish");
            game.expect("F9", "Blue");
            for (unsigned j = 0; j < (pick + 1) % n; ++j)
                game.key("ArrowDown");
            game.expect("Enter", result[(pick + 1) % n]);
            game.key("F5");
            game.expect("Enter", "Finish");
            game.expect("F9", result[(pick + 1) % n]);
            game.expect("Enter", "Finish");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    string valid = script(3);
    auto change = [&](size_t pos, string replacement) {
        auto copy = valid;
        return copy.replace(pos, replacement.size(), replacement);
    };
    auto word = [&](size_t i, string bytes) { return change(16 + i * 8, bytes); };
    string loop = op(0x4e, 0) + say(0) + op(0x40, 0);
    size_t after = 16 + 22 * 8;
    const vector<string> invalid = {"IAGS_ISD_02 ",
                                    change(0, "IAGS_ISD_01 "),
                                    change(12, little(8)),
                                    change(12, little(17)),
                                    change(12, little(0xfffffff8)),
                                    valid.substr(0, valid.size() - 1),
                                    valid + "X",
                                    word(0, op(0x88, 1, 2)),
                                    word(0, op(0x60, 0, 0)),
                                    word(0, say(22)),
                                    word(1, op(0x68, 1, 0)),
                                    word(2, op(0xc70, 27, 2, 1)),
                                    word(2, op(0xc70, 27, 1, 2)),
                                    word(3, op(0x40, 10)),
                                    word(4, op(0x7e, 28)),
                                    word(5, op(0xc70, 27, 1, 2)),
                                    word(7, op(0x7e, 27)),
                                    word(8, op(0x40, 1, 1)),
                                    word(9, op(0x7f, 27)),
                                    word(10, op(0x7f, 99)),
                                    word(11, op(0x4e, 1)),
                                    word(12, op(0x88, 100)),
                                    word(17, op(0x4e, 3)),
                                    word(19, op(0x40, 0)),
                                    word(21, say(65535)),
                                    change(after + 8, little(0)),
                                    change(after + 16, little(0xffffffff)),
                                    change(valid.find("place0"), "absent"),
                                    change(valid.find("place1"), "place0"),
                                    change(valid.find("Red"), ",ed"),
                                    change(valid.find("Blue"), "Bl,e"),
                                    change(valid.find("Gold"), "Go\0d"s),
                                    isd(loop, "here\r\n", "here\r\n", "", "Forever\r\n"),
                                    isd(say(0), "", "", "", "Bad\n"),
                                    isd(say(0), "", "", "", "\x81\r\n"),
                                    isd(say(0), "", "", "", "No newline"),
                                    isd(op(0x60, 0, 0), "", "", "voice\r\n", "No voice\r\n"),
                                    isd(op(0x60, 0, 0), "", "", "../voice\r\n", "Unsafe\r\n"),
                                    isd(op(0x4e, 0), "empty\r\n", "", "", "")};
    for (size_t i = 0; i < invalid.size(); ++i) {
        Game game(host, root / ("bad" + to_string(i)));
        game.add("SCR.IFP", pack(invalid[i]));
        game.check("winters", false);
    }
    Game corrupt(host, root / "voice");
    corrupt.add("SCR.IFP", pack(isd(op(0x60, 0, 0), "", "", "clip\r\n", "Speech\r\n")));
    corrupt.add("voice/clip.ogg", "OggS" + string(128, 0));
    corrupt.check("winters", false);
    for (int i = 0; i < 5; ++i) {
        Game game(host, root / ("other" + to_string(i)));
        string data = pack(valid, i == 0 ? 12 : 21);
        if (i == 1)
            data.pop_back();
        if (i == 2)
            data.replace(36, 4, little(32));
        if (i == 3)
            data.replace(16, 4, little(0));
        game.add(i == 4 ? "CG.IFP" : "SCR.IFP", data);
        game.check("winters", false);
    }

    for (int i = 0; i < 13; ++i) {
        Game game(host, root / ("replay" + to_string(i)));
        if (i == 0)
            fs::remove(game.root / "winters.save");
        auto main = op(0x4e, 0) + op(0x88, 101) + op(0x88, 1, 1) + op(0x870, 8, 401, 1) + say(1) +
                    op(0x7f, 8) + op(0x4e, 1) + say(0) + op(0x470, 1, 100, 1) + op(0x4f, 0) +
                    op(0x7f, 1) + op(0x250, 401, 1) + op(0x551, 104, 104, 5) +
                    op(0x552, 104, 104, 12) + op(0x474, 2, 104, 65529) + say(2) + op(0x7e, 2) +
                    say(3) + op(0x7f, 2) + op(0x40, 0);
        auto sub = op(0x150, 100, 1) + op(0x41, 0, 1) + op(0x150, 100);
        if (i == 1)
            sub.replace(8, 8, op(0x41, 1, 1));
        if (i == 2)
            sub.replace(8, 8, op(0x41, 0, 0));
        if (i == 3)
            sub.replace(0, 8, op(0x150, 100));
        if (i == 4)
            main.replace(8 * 9, 8, op(0x4f, 1));
        if (i == 5)
            main.replace(8 * 18, 8, op(0x7f, 1));
        if (i == 6)
            main.replace(8 * 16, 8, op(0x7e, 9));
        if (i == 7)
            main.replace(8 * 2, 8, op(0x88, 101));
        if (i == 8)
            main.replace(8 * 3, 8, op(0x877, 8, 401, 1));
        if (i == 9)
            main.replace(8 * 1, 8, op(0x8f, 0));
        if (i == 10)
            main.replace(8 * 8, 8, op(0x470, 1, 100, 0));
        if (i == 11)
            main.replace(8 * 18, 8, op(0x7e, 2));
        auto data = isd(main, "Title\r\nReplay\r\n", "Title\r\n", "",
                        "Start\r\nUnlocked\r\nClear\r\nWrong\r\n");
        auto extra = isd(sub, "", i == 12 ? "Missing\r\n" : "Replay\r\n", "", "");
        game.add("SCR.IFP", ifp_test::archive({{21, data, {}}, {0, {}, {}}, {21, extra, {}}}));
        game.check("winters", i == 0);
        if (i)
            continue;
        game.expect("Enter", "Start");
        game.key("F5");
        game.expect("Enter", "Clear");
        game.expect("Enter", "场景回看");
        game.expect("Enter", "Unlocked");
        game.expect("F9", "Start");
        game.expect("Enter", "Clear");
        game.expect("Enter", "场景回看");
        game.key("ArrowUp");
        game.expect("Enter", "场景 2");
        game.expect("Enter", "Start");
        game.expect("Enter", "场景回看");
        game.stop();
        game.start();
        game.expect("Enter", "Unlocked");
        game.expect("F9", "Start");
        game.stop();
    }

    for (int i = 0; i < 17; ++i) {
        using namespace ifp_test;
        Game game(host, root / ("media" + to_string(i)));
        auto code = op(0x10, 1) + op(0x11, 3, 2) + op(0x20, 1, 1) + op(0x30, 1, 3, 1) +
                    op(0x31, 2, 1, 1) + op(0x60, 0, 0) + op(0x80, 200, 1) + op(0x11, 0, 2) +
                    op(0x20, 1, 1) + op(0x31, 0, 1) + op(0x30, 0, 3, 1) + say(1);
        if (i == 1)
            code.replace(0, 8, op(0x10, 2));
        if (i == 2)
            code.replace(8, 8, op(0x11, 3, 7));
        if (i == 3)
            code.replace(16, 8, op(0x20, 1, 9));
        if (i == 4)
            code.replace(24, 8, op(0x30, 1, 0, 1));
        if (i == 5)
            code.replace(32, 8, op(0x31, 2, 9, 1));
        if (i == 6)
            code.replace(48, 8, op(0x80, 0, 1));
        auto bg = bitmap(0x113579), top = bitmap(0x46f02b), mask = bitmap(0x5e5e5e);
        if (i == 7)
            bg.pop_back();
        if (i == 8)
            mask.replace(18, 4, little(2));
        if (i == 9)
            top[0] = 'X';
        if (i == 10)
            mask[1] = '?';
        if (i == 11)
            bg.replace(18, 4, little(0x7fffffff));
        auto graphics = archive({{11, bg, {}}, {0, {}, {}}, {11, top, mask}});
        game.add("CG.IFP", graphics);
        game.add("SCR.IFP", pack(isd(code, "", "", "vv\r\n", "Opening\r\nAfter\r\n")));
        game.add("voice/vv.wav", i == 12 ? "bad" : wave());
        if (i != 13)
            game.add("Music/m01.wav", wave());
        if (i != 14)
            game.add("Se/S02.wav", wave());
        if (i == 15)
            game.add("more/m01.wav", wave());
        if (i == 16)
            game.add("another.ifp", graphics);
        game.check("winters", i == 0);
        if (i)
            continue;
        game.expect("Enter", "Opening");
        game.key("F5");
        game.key("Enter");
        auto result = game.frame(.22f);
        assert(result.find("After") != string::npos);
        game.expect("F9", "Opening");
        game.key("Enter");
        game.expect("Enter", "After");
        game.stop();
    }

    for (int i = 0; i < 28; ++i) {
        using namespace ifp_test;
        Game game(host, root / ("wide" + to_string(i)));
        auto speak = [](unsigned idx) { return wide(0x60, idx, 0, 0, 0xffffffff); };
        auto code = wide(0x10, 0, 0, 0, 2) + named(0x11, 0, 2) + wide(0x20, 1, 1) +
                    named(0x30, 1, 1, 3) + named(0x31, 2) + wide(0x60, 0, 7, 0, 3) +
                    wide(0x68, 1, 0, 0, 0xffffffff) + wide(0xc70, 4, 1, 1) + wide(0x40, 0) +
                    wide(0x7f, 4) + wide(0x4e, 0) + named(0x10, 4) + wide(0x11, 2) +
                    wide(0x20, 1, 1) + named(0x30, 5, 1, 3) + wide(0x80, 65535, 1) + speak(2);
        if (i == 1)
            code.replace(12, 4, little(1));
        if (i == 2)
            code.replace(28, 4, little(6));
        if (i == 3)
            code.replace(76, 4, little(4));
        if (i == 4)
            code.replace(80 + 4, 4, little(8u << 16));
        if (i == 5)
            code.replace(80 + 12, 4, little(0x10000));
        if (i == 6)
            code.replace(96 + 12, 4, little(2));
        if (i == 7)
            code.replace(112, 16, wide(0xc70, 4, 1, 2));
        if (i == 8)
            code.replace(128, 16, wide(0x40, 1));
        if (i == 9)
            code.replace(144, 16, wide(0x7f, 3));
        if (i == 10)
            code.replace(240, 16, wide(0x80, 65530, 1));
        if (i == 11)
            code.replace(32, 16, named(0x20, 0, 1, 1));
        if (i == 12)
            code.replace(16, 16, wide(0x11, 2, 0, 0, 3));
        if (i == 13)
            code.replace(176, 16, named(0x10, 1));
        auto body = ifp_test::script(code, "end\r\n", "end\r\n",
                                     "Actor\r\nTune\r\nStep\r\nVoice\r\nSky\r\nSTOP\r\n",
                                     "Morning\tview\r\nContinue\r\nEvening\r\n");
        if (i == 14)
            body[15] = '2';
        if (i == 15)
            body.replace(16, 4, little(17));
        if (i == 16)
            body[20 + code.size() + 3] = 1;
        if (i == 17)
            body.pop_back();
        auto source = cap({{"Main.ISD", body}});
        if (i == 18)
            source.replace(16, 4, little(17));
        if (i == 19)
            source.replace(20, 4, little(0x400fffff));
        if (i == 20)
            source.replace(24, 4, little(33));
        if (i == 21)
            source.replace(28, 4, little(0xffffffff));
        if (i == 22)
            source[source.find(":END")] = '!';
        if (i == 23)
            source = cap({{"", ""}, {"Main.ISD", body}});
        auto artpack = cap({{"", ""}, {"Sky.BMP", bitmap(0x336699)}});
        auto media = cap({{"Actor.bmp", bitmap(0xff3344)},
                          {"Tune.wav", wave()},
                          {"Step.wav", wave()},
                          {"Voice.wav", wave()}},
                         true);
        if (i == 24)
            media.replace(32, 4, little(36));
        if (i == 25)
            media.replace(44, 4, media.substr(32, 4));
        if (i == 26)
            media.replace(20, 4, little(0xffffffff));
        if (i == 27)
            media = cap({{"../Actor.bmp", bitmap(0xff3344)},
                         {"Tune.wav", wave()},
                         {"Step.wav", wave()},
                         {"Voice.wav", wave()}},
                        true);
        game.add("GRAPHIC.DAT", artpack);
        game.add("data/data01.cfp", media);
        game.add("SCRIPT.DAT", source);
        game.check("winters", i == 0);
        if (i)
            continue;
        game.expect("Enter", "Morning view");
        game.expect("Enter", "Continue");
        game.key("F5");
        game.key("Enter");
        game.expect("Enter", "Evening");
        game.expect("F9", "Continue");
        game.key("Enter");
        game.expect("Enter", "Evening");
        game.stop();
    }

    // A real CAPYBARA menu can revisit its own label or contain only one
    // selectable item. Exercise the last of seven options across a reload.
    for (int i = 0; i < 13; ++i) {
        using namespace ifp_test;
        Game game(host, root / ("repeat" + to_string(i)));
        auto message = [](unsigned n) { return wide(0x60, n, 0, 0, 0xffffffff); };
        string code = wide(0x4e, 0) + wide(0x68, 0, 0, 0, 0xffffffff);
        string names = "again\r\n", refs = "again\r\n",
               messages = "One,Two,Three,Four,Five,Six,Seven\r\n";
        for (unsigned j = 1; j <= 6; ++j) {
            code += wide(0xc70, j, 1, j) + wide(0x40, j - 1) + wide(0x7e, j);
            names += "spot" + to_string(j) + "\r\n";
            refs += "spot" + to_string(j) + "\r\n";
            messages += "Line" + to_string(j) + "\r\n";
        }
        code += wide(0x40, 6);
        for (unsigned j = 6; j; --j)
            code += wide(0x7f, j);
        for (unsigned j = 1; j <= 6; ++j) {
            code += wide(0x4e, j) + message(j);
            if (j < 6)
                code += wide(0x40, 0);
        }
        if (i == 1)
            code.replace(20 * 16, 16, wide(0x40, 0)); // no exit
        if (i == 2)
            code.replace(2 * 16, 16, wide(0xc70, 1, 1, 2));
        if (i == 3)
            code.replace(18 * 16, 16, wide(0x40, 7));
        if (i == 4)
            code.replace(22 * 16, 16, wide(0x7f, 4));
        if (i == 5)
            messages.replace(0, 3, "");
        if (i == 6)
            code = wide(0x19, 1, 1) + wide(0x80, 65530, 1) + code;
        auto body = ifp_test::script(code, names, refs, "", messages);
        auto data = cap({{"MAIN.ISD", body}});
        if (i == 6)
            game.add("01.mpg", "invalid");
        if (i == 7)
            data.replace(16, 4, little(33));
        if (i == 8) {
            data = cap({{"MAIN.ISD", body}, {"", ""}});
            data.replace(20, 4, little(15));
            data.replace(40, 15, "MAIN.ISD\r\n:END\n");
            data.replace(36, 4, little(8));
        }
        if (i >= 9) {
            string art = archive({{11, bitmap(0), {}}, {11, bitmap(0), bitmap(1)}});
            if (i == 9)
                art.replace(52, 4, art.substr(36, 4));
            if (i == 10)
                art.replace(48, 4, little(11));
            if (i == 11)
                art.replace(60, 4, little(0));
            if (i == 12)
                art.replace(40, 4, little(0));
            game.add("CG.IFP", art);
            game.add("SCR.IFP", pack(valid));
        } else
            game.add("script.dat", data);
        game.check("winters", i == 0);
        if (i)
            continue;
        game.expect("Enter", "Seven");
        game.expect("Enter", "One");
        game.key("ArrowDown");
        game.expect("Enter", "Line1");
        game.expect("Enter", "Seven");
        game.key("F5");
        game.key("ArrowUp");
        game.expect("Enter", "Line6");
        game.expect("F9", "Seven");
        game.key("ArrowDown");
        game.key("ArrowDown");
        game.expect("Enter", "Line2");
        game.expect("Enter", "Seven");
        game.key("ArrowUp");
        game.expect("Enter", "Line6");
        game.expect("Enter", "剧本已结束");
        game.stop();
    }
}
} // namespace native_scenarios

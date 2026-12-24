#pragma once
namespace native_scenarios {
namespace cherry_fixture {
static string lzss(const string &data) {
    // The initial window starts with zeros. The data here never reaches window position 0x400.
    string out;
    for (size_t i = 0; i < data.size();) {
        size_t flag = out.size();
        out.push_back(0);
        for (unsigned bit = 0; bit < 8 && i < data.size(); ++bit) {
            unsigned count = 0;
            while (count < 18 && i + count < data.size() && !data[i + count])
                ++count;
            if (count >= 3) {
                out.push_back(0);
                out.push_back(char(0x40 + count - 3));
                i += count;
            } else {
                out[flag] |= char(1u << bit);
                out += data[i++];
            }
        }
    }
    return out;
}
static string scene(int bad, bool compress, bool media = false, bool choose = false) {
    string text, strIndex, code, opIndex;
    for (string word :
         {"UnusedImage", "Harbour", "Day ", "one", "Night", "face.bmp", "voice.wav"}) {
        strIndex += little(unsigned(text.size())) + little(unsigned(word.size() + 1));
        text += word + char(0);
    }
    auto show = [&](unsigned op, string args) {
        auto len = unsigned(args.size() + 24);
        opIndex += little(unsigned(code.size())) + little(len);
        code += little(op + (len << 16)) + string(20, 0) + args;
    };
    show(bad == 1 ? 0x1ce : 0x1b8,
         little(0x2ff00) + little(16) + little(2) + little(0x100) + little(bad == 2 ? 7 : 3));
    if (choose) {
        string terms;
        for (unsigned id : {1u, 1u, 4u, 4u})
            terms += little(0x1ff00) + little(16) + little(id);
        show(0x1ce, terms);
    }
    if (media) {
        auto param = [](unsigned type, unsigned value) {
            return little(0x1ff00) + little(type) + little(value);
        };
        auto zero = param(1, 0);
        show(0x1b4, param(16, 5));
        show(0x1a9, zero + param(16, 1) + param(16, 6) + zero + zero + zero + param(1, bad == 11));
    } else
        show(0x1a8, little(0x1ff00) + little(bad == 3 ? 1 : 16) + little(1) + little(0xfff0));
    show(0x1aa, little(0x1ff00) + little(0x100) + little(4) + little(0xfff0));
    if (bad == 4)
        opIndex[8]++;
    if (bad == 5)
        strIndex[4] = char(254);
    if (bad == 6)
        code[2]--;
    if (bad == 7)
        code[24] = 1;
    auto raw = opIndex + strIndex + code + text;
    auto body = compress ? lzss(raw) : raw;
    if (bad == 8)
        body.pop_back();
    if (bad == 9)
        body += "junk";
    for (size_t j = 0; j < body.size(); ++j)
        body[j] ^= char(j);
    string h = "Scw5.x";
    h.resize(16);
    h += little(bad == 10 ? 4 << 16 : 5 << 16) + little(compress ? ~0u : 0) +
         little(unsigned(raw.size())) + little(unsigned(body.size())) + little(1) +
         little(unsigned(opIndex.size() / 8)) + little(unsigned(strIndex.size() / 8)) + little(0) +
         little(unsigned(code.size())) + little(unsigned(text.size())) + little(0);
    h.resize(0x1c8);
    return h + body;
}
static string pack(string scw, bool compress, bool bad) {
    string dir = "story";
    dir.resize(64);
    dir += little(0) + little(unsigned(scw.size()));
    dir.resize(104);
    if (compress)
        dir = lzss(dir);
    string h = "DataPack5";
    h.resize(48);
    h += little(5 << 16) + little(compress ? unsigned(dir.size()) : 0) + little(0) + little(1) +
         little(bad ? 73 : 72 + unsigned(dir.size())) + little(72);
    return h + dir + scw;
}
static string cherry(string scw) {
    string h = "CHERRY PACK 3.0";
    h.resize(20);
    h += little(1) + little(52) + "scene.scw";
    h.resize(48);
    return h + little(unsigned(scw.size())) + scw;
}
#include "cherry_fixture.hpp"
} // namespace cherry_fixture
static void playCherry(ocha::Engine &host, const fs::path &root) {
    using namespace cherry_fixture;
    for (int i = 0; i < 14; ++i) {
        Game game(host, root / ("gs3-" + to_string(i)));
        game.add("START.SCW", Gs3::start(i));
        if (i != 9)
            game.add("PRE.SCW", Gs3::prepare(i));
        Gs3 end;
        end.say("Last");
        end.end();
        if (i != 11)
            game.add("next.scw", end.build());
        if (i != 12)
            game.add("voice.wav", wave());
        if (i == 13)
            game.add("old.scw", scene(0, false));
        game.check("cherry", i == 0 || i == 10);
        if (i == 0 || i == 10) {
            game.expect("Enter", i ? "Closed" : "Open");
            game.expect("Enter", "Climb");
            game.key("F5");
            game.expect("Enter", "Summit");
            game.expect("Enter", "Last");
            game.expect("F9", "Swim");
            game.key("ArrowDown");
            game.expect("Enter", "Pier");
            game.key("F5");
            game.expect("Enter", "Last");
            game.expect("F9", "Pier");
            game.expect("Enter", "Last");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    for (int i = 0; i < 3; ++i) {
        Game game(host, root / ("grid" + to_string(i)));
        game.add("START.scw", Gs3::grid(i == 1));
        if (i != 2)
            game.add("button.bmp", bitmap(true));
        game.check("cherry", !i);
        if (!i) {
            game.key("Enter");
            game.key("F5");
            game.key("ArrowRight");
            game.expect("Enter", "Blue");
            game.key("F9");
            game.expect("Enter", "Red");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    for (int i = 0; i < 5; ++i) {
        Game game(host, root / ("links5-" + to_string(i)));
        game.add("START.SCW", scene(0, i == 1, false, true));
        game.add("Harbour.SCW", scene(0, true));
        if (i != 2)
            game.add("Night.scw", scene(i == 3 ? 2 : 0, false));
        if (i == 4)
            game.add("other.pak", cherry(scene(0, true)).replace(28, 9, "NIGHT.SCW"));
        game.check("cherry", i < 2);
        if (i < 2) {
            game.expect("Enter", "Day one");
            game.expect("Enter", "Harbour");
            game.key("F5");
            game.key("ArrowDown");
            game.expect("Enter", "Day one");
            game.expect("F9", "Night");
            game.expect("Enter", "Day one");
            game.expect("Enter", "Harbour");
            game.expect("Enter", "Night");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }

    for (int flags = 1; flags <= 2; ++flags) {
        Game game(host, root / ("protected-" + to_string(flags)));
        auto bytes = pack(scene(0, false), true, false);
        bytes[56] = char(flags);
        game.add("scr.pak", bytes);
        game.check("cherry", false);
    }
    for (int i = 0; i < 19; ++i) {
        Game game(host, root / to_string(i));
        auto scw = scene(i >= 5 && i < 15 ? i - 4 : 0, i == 1 || i == 3 || i == 12 || i == 13);
        if (i == 2 || i == 3 || i == 15)
            game.add("scr.pak", pack(scw, i == 3, i == 15));
        else if (i == 4 || i == 16) {
            game.add("scr.pak", cherry(scw));
            if (i == 16)
                game.add("story.pak", pack(scw, true, false));
        } else {
            if (i == 17)
                game.add("other.scw", scw);
            if (i == 18)
                scw.resize(0x1c9);
            game.add("intro.scw", scw);
        }
        game.check("cherry", i < 5);
        if (i < 5) {
            game.expect("Enter", "Day one");
            game.key("F5");
            game.expect("Enter", "Harbour");
            game.expect("F9", "Day one");
            game.expect("Enter", "Harbour");
            game.expect("Enter", "Night");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    for (int i = 0; i < 8; i++) {
        Game game(host, root / ("media" + to_string(i)));
        string script = scene(i == 6 ? 11 : 0, true, true);
        if (i == 1)
            game.add("scr.pak", pack(script, true, false));
        else
            game.add("story.scw", script);
        if (i != 2)
            game.add("face.bmp", i == 4 ? "BM" : bitmap(true));
        if (i != 3)
            game.add("voice.wav", i == 5 ? "RIFF" : wave());
        if (i == 7)
            game.add("VOICE.wav", wave());
        game.check("cherry", i < 2);
        if (i < 2) {
            game.expect("Enter", "Day one");
            game.expect("Enter", "Harbour");
            game.key("F5");
            game.expect("Enter", "Night");
            game.expect("F9", "Harbour");
            game.expect("Enter", "Night");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
}
} // namespace native_scenarios

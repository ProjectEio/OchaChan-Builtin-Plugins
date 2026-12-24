#pragma once
#include "frame_json.hpp"
namespace native_scenarios {
static string djSpt(string_view script) {
    string out = "DJCODE NLINE-NO-ENCODE\n";
    for (unsigned char c : script) {
        if (c == '\n')
            out += "\r\n";
        else
            out += char(255 - c);
    }
    return out;
}
static string djDat(const vector<pair<string, string>> &files) {
    string header = "FILECMB-DATA-LIST-IN\n", data;
    unsigned at = unsigned(header.size()) + 9;
    for (auto &[name, contents] : files)
        at += unsigned(name.size()) + 23;
    auto field = [](unsigned v) {
        auto s = to_string(v);
        s.resize(10, ' ');
        return s;
    };
    for (auto &[name, contents] : files) {
        header += name + "\t" + field(at) + "\t" + field(at + unsigned(contents.size())) + "\n";
        at += unsigned(contents.size());
        data += contents;
    }
    return header + "LIST-END\n" + data;
}
static string djIndexed() {
    string bmp(62 + 320 * 240, 0);
    bmp.replace(0, 2, "BM");
    bmp.replace(2, 4, little(unsigned(bmp.size())));
    bmp.replace(10, 4, little(62));
    bmp.replace(14, 4, little(40));
    bmp.replace(18, 4, little(320));
    bmp.replace(22, 4, little(240));
    bmp[26] = 1;
    bmp[28] = 8;
    bmp[46] = 2;
    bmp[54] = char(210);
    bmp[57] = char(255);
    return bmp;
}
static void playDjSystem(ocha::Engine &host, const fs::path &root) {
    const string declarations =
        "#CREATE_DATA GRAPHIC SKY\n#CREATE_DATA OBJECT Kite\n#CREATE_DATA VAR flag\n"
        "#CREATE_DATA SOUND bell\n#CREATE_DATA TEXTAREA caption\n";
    const string first = "#FIRST_EXE_SCR first.spt\n";
    const string intro =
        "#ChangeEpisode 1\n#ChangeScene 3\n#SetData VAR flag 0\n"
        "#SetData GRAPHIC sky Sky.bmp TRUE\n#GraphicDisp SKY 0.0 0.0 0\n"
        "#SetData SOUND Bell ding.wav FALSE\n#PlayWave bell TRUE TRUE\n"
        "#PlayBGM train.wav DSHOW FALSE\n#MsgWndOpen 0\n"
        "#MsgDisp\tAya\t\"First train\"\tvoice.wav\n#StopWave Bell TRUE\n#StopBGM DSHOW\n"
        "#SetData OBJECT kite Kite.bmp 0 LOOP 0 0 FALSE\n#LoadData OBJECT kite\n"
        "#AddObjectBuf Kite 0 FADE_MOVE_IN REL 10 12 3 40 -10 80\n#StartObjectProc_Wait kite 0\n"
        "#FileChange Next.spt\n";
    const string menu = "#ChangeScene 4\n#SelectStart 2 9 East West\n"
                        "#SelectBranch 1 9 // first\n#MsgDisp null Sunrise\n#SelectBranch 2 9\n"
                        "  #AddVar flag 1\n#MsgDisp null Sunset\n#SelectEnd 9\n";
    const string outro =
        "#ObjectAllFadeOut 0 TRUE\n#FlgONVar CG 12\n#MsgDisp null Arrival\n#EndScript\n";
    for (int i = 0; i < 34; ++i) {
        Game game(host, root / to_string(i));
        auto init = djSpt(declarations + first), start = intro, body = menu, end = outro;
        string image = djIndexed();
        auto change = [](string &s, string_view from, string_view to) {
            auto pos = s.find(from);
            assert(pos != s.npos);
            s.replace(pos, from.size(), to);
        };
        switch (i) {
        case 1:
        case 2:
            break;
        case 3:
            init = djSpt(declarations);
            break;
        case 4:
            init = djSpt(declarations + first + first);
            break;
        case 5:
            change(start, "Next.spt", "absent.spt");
            break;
        case 6:
            change(start, "Next.spt", "first.spt");
            break;
        case 7:
            change(start, "Next.spt", "../Next.spt");
            break;
        case 8:
            change(start, "Kite.bmp", "missing.bmp");
            break;
        case 9:
            image.resize(62);
            break;
        case 10:
            image.back() = char(2);
            break;
        case 11:
            change(start, "ding.wav", "missing.wav");
            break;
        case 12:
            change(start, "voice.wav", "void.mp3");
            break;
        case 13:
            change(start, "TRUE TRUE", "x TRUE");
            break;
        case 14:
            change(body, "SelectEnd 9", "SelectEnd 8");
            break;
        case 15:
            change(body, "SelectBranch 2 9", "SelectBranch 1 9");
            break;
        case 16:
            change(body, "2 9 East West", "3 9 East West");
            break;
        case 17:
            change(body, "#AddVar flag 1", "#FutureOpcode");
            break;
        case 18:
            change(body, "#AddVar flag 1", "#AddVar absent 1");
            break;
        case 19:
            change(body, "#AddVar flag 1", "#AddVar flag 2147483647\n#AddVar flag 1");
            break;
        case 20:
            change(body, "#AddVar flag 1", "#StartObjectProc_Wait kite 5");
            break;
        case 21:
            change(start, "FADE_MOVE_IN REL", "FADE_MOVE_IN OTHER");
            break;
        case 22:
            init[0] = '!';
            break;
        case 23:
            end = "#EndScript\n#MsgDisp null extra\n";
            break;
        case 24:
            end = "#MsgDisp null noend\n";
            break;
        case 25:
            change(start, "#LoadData OBJECT kite", "// missing load");
            break;
        case 26:
            change(start, "#PlayBGM train.wav DSHOW FALSE",
                   "#PlayBGM train.wav DSHOW TRUE\n#BGMWait DSHOW");
            break;
        case 27:
            init = djSpt(declarations + "#CREATE_DATA OBJECT kite\n" + first);
            break;
        case 28:
            change(start, "#ChangeScene 3", "Some random text");
            break;
        case 29:
            change(body, "SelectEnd 9", "SeleCtEnd x");
            break;
        case 30:
            change(body, "#AddVar flag 1", "#TimeWait -1");
            break;
        case 31:
            init = djSpt("#FIRST_EXE_SCR first.spt\n");
            start = "#EndScript\n";
            break;
        case 32:
            change(start, "Sky.bmp", "Sky.dds");
            break;
        case 33:
            change(start, "ding.wav", "Broken.wav");
            break;
        }
        vector<pair<string, string>> scripts = {
            {"NEXT.SPT", djSpt(body + end)}, {"First.spt", djSpt(start)}, {"Init.spt", init}};
        vector<pair<string, string>> resources = {
            {"sky.bmp", image},    {"KITE.bmp", bitmap(true)},  {"ding.wav", wave()},
            {"train.wav", wave()}, {"Voice.wav", wave()},       {"Broken.wav", "RIFF"},
            {"Sky.dds", "DDS "},   {"void.mp3", string(300, 0)}};
        if (i == 1) {
            scripts.insert(scripts.end(), resources.begin(), resources.end());
        } else
            game.add("dat/Img.dat", djDat(resources));
        if (i == 2)
            game.add("misc/dat/Other.dat", djDat({{"Init.spt", "outside"}}));
        game.add("dat/Scenario.dat", djDat(scripts));
        game.check("djsystem", i < 3);
        if (i >= 3)
            continue;
        auto firstFrame = game.frame();
        assert(firstFrame.find("First train") != string::npos);
        game.expect("Enter", "East");
        game.key("F5");
        game.key("ArrowDown");
        game.expect("Enter", "Sunset");
        game.expect("Enter", "Arrival");
        game.expect("F9", "West");
        game.expect("Enter", "Sunrise");
        game.expect("Enter", "Arrival");
        game.expect("PageUp", "Sunrise");
        game.expect("Escape", "Arrival");
        game.expect("Enter", "剧本已结束");
        game.expect("F9", "West");
        game.stop();
    }
    cout << "PASS DJSYSTEM FILECMB, DJCODE, timed object, branch and restore" << endl;
}
} // namespace native_scenarios

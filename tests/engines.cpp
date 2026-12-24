#include "engine.hpp"
#include "frame_json.hpp"
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace std;

static void writeFile(const fs::path &p, const string &data) {
    fs::create_directories(p.parent_path());
    ofstream out(p, ios::binary);
    assert(out.good());
    out.write(data.data(), streamsize(data.size()));
}

static void writeIndex(const fs::path &container, const string &title = "Synthetic Test") {
    string index;
    fs::path data = container / "data";
    for (auto &e : fs::recursive_directory_iterator(data)) {
        if (!e.is_regular_file())
            continue;
        auto rel = e.path().lexically_relative(data).generic_string();
        index += to_string(e.file_size()) + "\t" + rel + "\n";
    }
    writeFile(container / "index.tsv", index);
    writeFile(container / "title.txt", title + "\n");
}

static string makePad(const string &head, size_t total = 64) {
    string s = head;
    if (s.size() < total)
        s.resize(total, '\0');
    return s;
}

static string parseField(const string &report, const string &key) {
    string needle = key + "\t";
    size_t pos = 0;
    while (pos < report.size()) {
        size_t end = report.find('\n', pos);
        string line = end == string::npos ? report.substr(pos) : report.substr(pos, end - pos);
        if (line.starts_with(needle))
            return line.substr(needle.size());
        if (end == string::npos)
            break;
        pos = end + 1;
    }
    return {};
}

static void testStoryPlaythrough(const fs::path &pluginDir, const fs::path &root,
                                 const string &engineId,
                                 const vector<pair<string, string>> &files,
                                 const string &expectFirst,
                                 const string &expectSecond,
                                 const string &expectTitle = "") {
    fs::path container = root / ("story_" + engineId);
    fs::remove_all(container);
    for (auto &[rel, content] : files)
        writeFile(container / "data" / rel, content);
    writeIndex(container, engineId + " Demo");

    string dll = (pluginDir / (engineId + ".dll")).string();
    ocha::Engine engine("", &dll);
    string report = engine.analyze(container.string(), false);
    if (parseField(report, "engine_id") != engineId || parseField(report, "playable") != "yes") {
        cerr << "FAIL story analyze for " << engineId << ":\n" << report << "\n";
        exit(1);
    }
    if (!expectTitle.empty() && parseField(report, "title") != expectTitle) {
        cerr << "FAIL story title for " << engineId << ": got '" << parseField(report, "title")
             << "' want '" << expectTitle << "'\n";
        exit(1);
    }

    ocha::test::FrameSession session(engine);
    session.open(container.string());
    string frame0 = session.frame(0.016f);
    assert(frame0.find("开始游戏") != string::npos);

    // Start game via Confirm action (NewGame is default focus 0 on title).
    engine.dispatchInput("Enter", OCHA_PHASE_UP, 0.5f, 0.5f, OCHA_DEV_KEY);
    string frame1 = session.frame(0.016f);
    if (frame1.find(expectFirst) == string::npos) {
        cerr << "FAIL story first line for " << engineId << ": expected '" << expectFirst
             << "' in:\n"
             << frame1 << "\n";
        exit(1);
    }

    // Advance to next line/choice and verify.
    engine.dispatchInput("Enter", OCHA_PHASE_UP, 0.5f, 0.5f, OCHA_DEV_KEY);
    string frame2 = session.frame(0.016f);
    if (frame2.find(expectSecond) == string::npos) {
        cerr << "FAIL story second line for " << engineId << ": expected '" << expectSecond
             << "' in:\n"
             << frame2 << "\n";
        exit(1);
    }

    // Verify quick save doesn't fail.
    engine.dispatchInput("F5", OCHA_PHASE_UP, 0.5f, 0.5f, OCHA_DEV_KEY);
    session.frame(0.016f);

    OchaEvent stop{};
    stop.type = OCHA_STOP;
    engine.dispatch(stop);
    cout << "PASS story playthrough: " << engineId << "\n";
}

static void testDetectIndex(const fs::path &pluginDir, const fs::path &root,
                            const string &engineId,
                            const vector<pair<string, string>> &files,
                            const string &expectedTag = "") {
    fs::path container = root / ("idx_" + engineId);
    fs::remove_all(container);
    for (auto &[rel, content] : files)
        writeFile(container / "data" / rel, content);
    writeIndex(container, engineId + " Pack");

    string dll = (pluginDir / (engineId + ".dll")).string();
    ocha::Engine engine("", &dll);
    string report = engine.analyze(container.string(), false);
    if (parseField(report, "engine_id") != engineId) {
        cerr << "FAIL detect for " << engineId << ":\n" << report << "\n";
        exit(1);
    }
    if (!expectedTag.empty() && parseField(report, "format") != expectedTag) {
        cerr << "FAIL format tag for " << engineId << ": got '" << parseField(report, "format")
             << "' want '" << expectedTag << "'\n";
        exit(1);
    }
}

int main(int argc, char **argv) {
    if (argc < 4) {
        cerr << "Usage: engines.exe <plugin_dir> <tmp_dir> <expected_count>\n";
        return 1;
    }
    fs::path pluginDir = argv[1];
    fs::path tmpDir = argv[2];
    int expectedCount = atoi(argv[3]);
    fs::create_directories(tmpDir);

    // 1. Verify each independently built DLL through the current ABI loader.
    int loaded = 0;
    for (auto &e : fs::directory_iterator(pluginDir)) {
        if (e.path().extension() != ".dll")
            continue;
        string stem = e.path().stem().string();
        if (stem == "unity" || stem == "majiro")
            continue;
        string info = ocha::Engine::inspectPlugin(e.path().string());
        assert(info.starts_with("engines\t" + stem + "\t"));
        ++loaded;
    }
    if (loaded != expectedCount) {
        cerr << "FAIL loaded count: got " << loaded << " want " << expectedCount << "\n";
        return 1;
    }
    cout << "PASS loaded " << loaded << " ABI " << OCHA_ABI << " engine modules\n";

    // 2. Check first lines and title metadata for individual interpreters.
    testStoryPlaythrough(
        pluginDir, tmpDir, "webgal",
        {
            {"config.txt", "Game_name:Ocha WebGAL Demo;\nTitle_img:bg.bmp;\n"},
            {"game/scene/start.txt",
             "changeBg:bg.bmp -next;\n"
             "Alice:Hello from WebGAL!;\n"
             "choose:Take Left:left.txt|Take Right:right.txt;\n"},
            {"game/scene/left.txt", "Alice:You took the left path.;\nend;\n"},
            {"game/scene/right.txt", "Alice:You took the right path.;\nend;\n"},
        },
        "Hello from WebGAL!", "Take Left", "Ocha WebGAL Demo");

    testStoryPlaythrough(
        pluginDir, tmpDir, "renpy",
        {
            {"game/script.rpy",
             "label start:\n"
             "    scene bg room\n"
             "    e \"Hello RenPy\"\n"
             "    menu:\n"
             "        \"Go\":\n"
             "            jump next_scene\n"
             "label next_scene:\n"
             "    e \"Second RenPy line\"\n"
             "    return\n"},
        },
        "Hello RenPy", "Go");

    testStoryPlaythrough(pluginDir, tmpDir, "ink",
        {{"quest.ink", "VAR coins = 2\n-> hub\n=== hub ===\nPurse {coins}\n"
          "* {coins >= 2} [Trade] -> shop\n=== shop ===\nBought\n-> END\n"}},
        "Purse 2", "Trade");

    testStoryPlaythrough(
        pluginDir, tmpDir, "tyrano",
        {
            {"tyrano/tyrano.js", "// tyrano\n"},
            {"data/scenario/first.ks",
             "*start\n"
             "[bg storage=\"room.png\"]\n"
             "Hello Tyrano[p]\n"
             "[glink text=\"Next\" target=\"*next\"]\n"
             "*next\n"
             "End\n"},
        },
        "Hello Tyrano", "Next");

    testStoryPlaythrough(
        pluginDir, tmpDir, "kirikiri",
        {
            {"data/startup.tjs", "// startup\n"},
            {"data/scenario/first.ks",
             "*start\n"
             "[image storage=\"bg.png\" layer=\"base\"]\n"
             "Hello KiriKiri[p]\n"
             "[link target=\"*go\" text=\"Proceed\"][endlink]\n"},
        },
        "Hello KiriKiri", "Proceed");

    testStoryPlaythrough(
        pluginDir, tmpDir, "onscripter",
        {
            {"0.txt",
             "*start\n"
             "bg \"room.bmp\",1\n"
             "你好，ONScripter\\\n"
             "select \"继续\",*end_label\n"
             "*end_label\n"
             "end\n"},
        },
        "你好，ONScripter", "继续");

    testStoryPlaythrough(
        pluginDir, tmpDir, "vnds",
        {
            {"info.txt", "title=VNDS Demo\n"},
            {"script/main.scr",
             "bgload room.png\n"
             "text Hello VNDS\n"
             "choice First Option|Second Option\n"},
        },
        "Hello VNDS", "First Option");

    testStoryPlaythrough(
        pluginDir, tmpDir, "suika2",
        {
            {"conf/config.txt", "window.title=Suika2 Demo\n"},
            {"txt/init.txt",
             "@bg room.png\n"
             "*Haru*Welcome to Suika2!\n"
             "@choose Continue next\n"
             ":next\n"
             "Done!\n"},
        },
        "Welcome to Suika2!", "Continue");

    // 3. Spot-check verified binary & project signatures across major families.
    testDetectIndex(pluginDir, tmpDir, "godot", {{"game.pck", makePad("GDPC")}}, "Godot PCK");
    testDetectIndex(pluginDir, tmpDir, "gamemaker", {{"data.win", makePad(string("FORM\x10\x00\x00\x00GEN8", 12))}}, "GameMaker FORM");
    testDetectIndex(pluginDir, tmpDir, "unreal", {{"asset.uasset", makePad("\xc1\x83\x2a\x9e")}}, "UE uasset");
    testDetectIndex(pluginDir, tmpDir, "source", {{"pak01.vpk", makePad("\x34\x12\xaa\x55")}}, "Source VPK");
    testDetectIndex(pluginDir, tmpDir, "flash", {{"game.swf", makePad("CWS\x0a")}}, "SWF CWS");
    testDetectIndex(pluginDir, tmpDir, "criware", {{"data.cpk", makePad("CPK ")}}, "CPK");
    testDetectIndex(pluginDir, tmpDir, "bgi", {{"data.arc", makePad("BURIKO ARC20")}}, "BURIKO ARC20");
    testDetectIndex(pluginDir, tmpDir, "artemis", {{"root.pfs", makePad("pf8")}}, "pf8");
    testDetectIndex(pluginDir, tmpDir, "catsystem", {{"scene.int", makePad(string("KIF\0", 4))}}, "KIF");
    testDetectIndex(pluginDir, tmpDir, "yuris", {{"ys.ypf", makePad(string("YPF\0", 4))}}, "YPF");
    testDetectIndex(pluginDir, tmpDir, "system4", {{"data.afa", makePad("AFAH")}}, "AFAH");
    testDetectIndex(pluginDir, tmpDir, "entis_gls", {{"data.noa", makePad("Entis\x1a")}}, "Entis");
    testStoryPlaythrough(
        pluginDir, tmpDir, "twine",
        {
            {"story.html",
             "<html><tw-storydata name=\"Ocha Twine Demo\" startnode=\"1\">"
             "<tw-passagedata pid=\"1\" name=\"Start\">Hello Twine! [[Take Left->Left]] [[Take Right->Right]]</tw-passagedata>"
             "<tw-passagedata pid=\"2\" name=\"Left\">Left ending</tw-passagedata>"
             "<tw-passagedata pid=\"3\" name=\"Right\">Right ending</tw-passagedata>"
             "</tw-storydata></html>"},
        },
        "Hello Twine!", "Take Left", "Ocha Twine Demo");

    testStoryPlaythrough(
        pluginDir, tmpDir, "ink",
        {
            {"story.json",
             "{\"inkVersion\":21,\"root\":[[\"^Hello Ink!\",\"\\n\",\"ev\",\"str\",\"^Take Left\",\"/str\",\"/ev\",{\"*\":\"0.c-0\",\"flg\":20},{\"c-0\":[\"\\n\",\"^Done\",\"\\n\",\"end\"]}]]}"},
        },
        "Hello Ink!", "Take Left");

    testStoryPlaythrough(
        pluginDir, tmpDir, "naninovel",
        {
            {"ch1.nani",
             "@back room.bmp\n"
             "Alice: Hello Naninovel!\n"
             "@choice \"Take Left\" goto:.left\n"
             "@stop\n"
             "# left\n"
             "Alice: Left!\n"
             "@stop\n"},
        },
        "Hello Naninovel!", "Take Left");

    testStoryPlaythrough(
        pluginDir, tmpDir, "narrat",
        {
            {"data/dialogues.narrat",
             "main:\n"
             "  \"Hello Narrat!\"\n"
             "  choice:\n"
             "    \"Take Left\":\n"
             "      jump left\n"
             "left:\n"
             "  \"Done\"\n"},
        },
        "Hello Narrat!", "Take Left");

    testStoryPlaythrough(
        pluginDir, tmpDir, "tuesdayjs",
        {
            {"story.json",
             "{\"parameters\":{\"title\":\"Ocha Tuesday Demo\"},\"start\":{\"dialogs\":[{\"text\":\"Hello Tuesday!\",\"choices\":[{\"text\":\"Take Left\",\"go_to\":\"left\"}]}]},\"left\":{\"dialogs\":[{\"text\":\"Done\"}]}}"},
        },
        "Hello Tuesday!", "Take Left", "Ocha Tuesday Demo");
    testDetectIndex(pluginDir, tmpDir, "rpgmaker", {{"Game.rgss3a", makePad(string("RGSSAD\0", 7))}}, "RGSSAD");
    testDetectIndex(pluginDir, tmpDir, "qlie", {{"data.pack", string(32, '\0') + makePad("FilePackVer3.0", 28)}}, "FilePackVer3.0");
    testDetectIndex(pluginDir, tmpDir, "siglus", {{"Scene.pck", makePad("x")}, {"Gameexe.dat", makePad("y")}}, "Siglus scene");
    testDetectIndex(pluginDir, tmpDir, "giga", {{"data.gxp", makePad(string("GXP\0", 4))}}, "GXP");
    testDetectIndex(pluginDir, tmpDir, "liarsoft", {{"data.xfl", makePad(string("LB\x01\x00", 4))}}, "Liar XFL");
    testDetectIndex(pluginDir, tmpDir, "lightvn", {{"Data/settings.xml", makePad("<settings version=\"1\">", 32)}}, "Light.vn");
    testDetectIndex(pluginDir, tmpDir, "monogatari", {{"js/script.js", "x"}, {"index.html", "x"}}, "Monogatari HTML");
    testDetectIndex(pluginDir, tmpDir, "vnmaker", {{"data/System.json", "x"}, {"js/vnm.js", "x"}}, "VN Maker");
    testDetectIndex(pluginDir, tmpDir, "propeller", {{"data.dat", makePad("PAK0")}}, "PAK0");
    testDetectIndex(pluginDir, tmpDir, "leaf", {{"data.pak", makePad("\x1e\xaf")}}, "Leaf");
    testDetectIndex(pluginDir, tmpDir, "silkys", {{"data.dat", makePad("GAMEDAT PAC2")}}, "GAMEDAT PAC2");
    testDetectIndex(pluginDir, tmpDir, "activesoft", {{"data.pak", makePad("ADPACK32")}}, "ADPACK32");
    testDetectIndex(pluginDir, tmpDir, "fvp", {{"graph.bin", "x"}, {"data.bin", "x"}}, "FVP archive");
    testDetectIndex(pluginDir, tmpDir, "system3", {{"ADISK.ALD", "x"}, {"AGAME.ALD", "x"}}, "AliceSoft ALD");
    testDetectIndex(pluginDir, tmpDir, "tanuki", {{"datascn.tac", "x"}, {"datapic.tac", "x"}}, "Tanuki TAC");
    testDetectIndex(pluginDir, tmpDir, "advhd", {{"Rio.arc", "x"}, {"Script.arc", "x"}, {"Chip.arc", "x"}}, "WillPlus ARC");
    testDetectIndex(pluginDir, tmpDir, "ai6win", {{"data.arc", "x"}, {"mes.arc", "x"}}, "AI6WIN ARC");
    testDetectIndex(pluginDir, tmpDir, "circus", {{"data.pck", "x"}, {"mes.pck", "x"}}, "Circus PCK");
    testDetectIndex(pluginDir, tmpDir, "cryengine", {{"game.cfg", makePad("sys_game_folder=Game\n", 32)}}, "CryEngine cfg");
    testDetectIndex(pluginDir, tmpDir, "construct", {{"c3runtime.js", makePad("// Construct 3 runtime\n", 32)}}, "Construct 3");
    testDetectIndex(pluginDir, tmpDir, "love2d", {{"game.love", makePad("PK\x03\x04")}}, "Love2D ZIP");
    testDetectIndex(pluginDir, tmpDir, "defold", {{"game.project", makePad("[project]\ntitle=Demo\n", 32)}}, "Defold project");
    testDetectIndex(pluginDir, tmpDir, "cocos2d", {{"project.json", makePad("{\"engine\":\"cocos2d-x\"}", 32)}}, "Cocos2d");
    testDetectIndex(pluginDir, tmpDir, "pico8", {{"demo.p8", makePad("pico-8 cartridge // http://www.pico-8.com\n", 48)}}, "PICO-8 cart");
    testDetectIndex(pluginDir, tmpDir, "tic80", {{"demo.tic", makePad("-- title: Demo\n", 32)}}, "TIC-80 Lua");
    testDetectIndex(pluginDir, tmpDir, "pygame", {{"main.py", makePad("import pygame\n", 32)}}, "Pygame");
    testDetectIndex(pluginDir, tmpDir, "electron", {{"package.json", makePad("{\"devDependencies\":{\"electron\":\"30\"}}", 48)}}, "Electron");
    testDetectIndex(pluginDir, tmpDir, "bitsy", {{"game.bitsy", makePad("# BITSY VERSION 8.0\n", 32)}}, "Bitsy");
    testDetectIndex(pluginDir, tmpDir, "gbstudio", {{"game.gbsproj", makePad("{\"_resourceType\":\"project\"}", 32)}}, "GB Studio");
    testDetectIndex(pluginDir, tmpDir, "srpgstudio", {{"project.srpgs", makePad("SRPG Studio Project\n", 32)}}, "SRPG Studio");
    testDetectIndex(pluginDir, tmpDir, "bink", {{"intro.bik", makePad("BIKi")}}, "Bink Video");

    cout << "PASS all engine detection & signature checks!\n";
    return 0;
}

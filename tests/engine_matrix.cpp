#include "engine.hpp"
#include "frame_json.hpp"
#include "gameboy.hpp"
#include "wolf_game.hpp"
#include "live_game.hpp"
#include "flash_game.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include "android_output.hpp"

namespace fs = std::filesystem;
using namespace std;
using namespace std::string_literals;

struct Sample {
    string id, path, data, companion = "";
    bool story = false;
};
static const Sample cases[] = {
#include "engine_samples.inc"
};

static void put(const fs::path &p, const string &s) {
    fs::create_directories(p.parent_path());
    ofstream f(p, ios::binary);
    f << s;
    assert(f.good());
}
static string bitmap(bool red) {
    string b(58, 0);
    b[0] = 'B';
    b[1] = 'M';
    b[2] = 58;
    b[10] = 54;
    b[14] = 40;
    b[18] = 1;
    b[22] = 1;
    b[26] = 1;
    b[28] = 24;
    b[red ? 56 : 54] = char(255);
    return b;
}
static void create(const fs::path &root, const Sample &sample, bool invalid) {
    string index;
    auto add = [&](string file, const string &data) {
        put(root / "data" / file, data);
        index += to_string(data.size()) + "\t" + file + "\n";
    };
    string data = sample.data;
    if (!sample.story && data.size() < 64)
        data.resize(64, 0);
    if (invalid && (sample.id == "qlie" || sample.id == "stack"))
        data.append(4, '!');
    else if (invalid && (sample.companion.empty() || sample.story))
        data.assign(data.size(), '!');
    add("nested/Book/" + sample.path, data);
    if (!sample.companion.empty())
        add((invalid ? "other/" : "nested/Book/") + sample.companion, "marker");
    if (sample.id == "vnmaker") {
        add("nested/Book/data/config.json", R"json({"uid":"config","items":{"category":"system",
          "data":{"startInfo":{"scene":{"uid":"intro"}}}}})json");
        add("nested/Book/data/intro.json", R"json({"uid":"intro","items":{"type":"vn.scene",
          "localizableStrings":{"line":{"t":"Hello"}},"commands":[
          {"id":"vn.ChangeBackground","params":{"graphic":{"name":"red"}}},
          {"id":"gs.ShowMessage","params":{"message":{"lcId":"line","defaultText":"Fallback"}}},
          {"id":"vn.ChangeBackground","params":{"graphic":{"name":"blue.bmp"},"duration":24}},
          {"id":"gs.ShowMessage","params":{"message":{"defaultText":"Second"}}},
          {"id":"vn.Choice","params":{"text":{"defaultText":"Left"},"action":{"label":"bad"}}},
          {"id":"vn.Choice","params":{"text":{"defaultText":"Right"},"action":{"label":"good"}}},
          {"id":"vn.ShowChoices","params":{}},
          {"id":"gs.Label","params":{"name":"bad"}},
          {"id":"gs.ShowMessage","params":{"message":{"defaultText":"Wrong"}}},
          {"id":"gs.Label","params":{"name":"good"}},
          {"id":"gs.ShowMessage","params":{"message":{"defaultText":"Correct"}}}
        ]}})json");
    }
    if (sample.id == "onscripter" || sample.id == "nscripter") {
        // Both backgrounds must actually reach the GPU from the NSA member ranges.
        auto be32 = [](unsigned n) {
            return string{char(n >> 24), char(n >> 16), char(n >> 8), char(n)};
        };
        string indexData, payload;
        for (string name : {"red.bmp", "blue.bmp"}) {
            string image = bitmap(name == "red.bmp");
            indexData += name + string(2, '\0') + be32(payload.size()) +
                         be32(image.size()) + be32(image.size());
            payload += image;
        }
        add("nested/Book/arc.nsa", "\0\2"s + be32(indexData.size() + 6) + indexData + payload);
    } else if (sample.story) {
        string folder = sample.id == "vnmaker" ? "resources/Graphics/Backgrounds/"
                        : sample.id == "monogatari" ? "assets/scenes/"
                        : sample.id == "renpy"                                 ? "game/"
                        : (sample.id == "kirikiri" || sample.id == "tyrano") ? "data/"
                                                                             : "";
        add("nested/Book/" + folder + "red.bmp", bitmap(true));
        add("nested/Book/" + folder + "blue.bmp", bitmap(false));
    }
    put(root / "title.txt", sample.id);
    put(root / "index.tsv", index);
}

static void playLive(ocha::Engine &host, const fs::path &dir) {
    ocha::test::FrameSession session(host);
    auto main = live_sample::entry(), intro = live_sample::intro();
    string index = to_string(main.size()) + "\tGame/GameMain.lsb\n";
    put(dir / "title.txt", "LiveMaker");
    put(dir / "data/Game/GameMain.lsb", main);
    put(dir / "index.tsv", index);
    auto missing = host.analyze(dir.string(), false);
    assert(missing.find("playable\tno\n") != string::npos &&
           missing.find("scenes/intro.lsb") != string::npos);
    put(dir / "data/Game/Scenes/Intro.lsb", intro);
    index += to_string(intro.size()) + "\tGame/Scenes/Intro.lsb\n";
    put(dir / "index.tsv", index);
    auto info = host.analyze(dir.string(), false);
    assert(info.find("runtime\tLiveMaker LSB\n") != string::npos);
    if (info.find("playable\tyes\n") == string::npos) {
        cerr << info << endl;
        abort();
    }
    session.open(dir.string());
    auto key = [&](const char *code) {
        host.dispatchInput(code, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
        return session.frame(.1f);
    };
#ifdef __ANDROID__
    Output out;
    host.setSurface(out.window, 640, 360);
#endif
    assert(key("Enter").find("Live chapter") != string::npos);
#ifdef __ANDROID__
    assert(out.pixel(100, 100) == 0x008000);
    host.setSurface(nullptr, 0, 0);
#endif
    key("F5");
    assert(key("Enter").find("Back at entry") != string::npos);
    assert(key("F9").find("Live chapter") != string::npos);
    OchaEvent stop{};
    stop.type = OCHA_STOP;
    host.dispatch(stop);
    put(dir / "data/Game/Scenes/Intro.lsb", intro.substr(0, intro.size() - 1));
    assert(host.analyze(dir.string(), false).find("playable\tno\n") != string::npos);
    cout << "PASS LiveMaker LSB, cross-chart labels, background color, save and missing chapter"
         << endl;
}

#include "native_scenarios.hpp"
#include "engine_scripts.hpp"
#include "scenario_vm.hpp"
#include "srpgstudio.hpp"
#include "giga.hpp"
#include "package_imports.hpp"
#include "caramelbox.hpp"
#include "den.hpp"
#include "kscript.hpp"
#include "e3.hpp"
#include "lambda.hpp"
#include "gem.hpp"
#include "djsystem.hpp"
#include "taskforce.hpp"
#include "supernekox.hpp"
#include "winters.hpp"
#include "flyingshine.hpp"
#include "nekopack.hpp"
#include "activesoft.hpp"
#include "cherry.hpp"
#include "xuse.hpp"
#include "ism.hpp"

static void playAI5(ocha::Engine &host, const fs::path &dir) {
    ocha::test::FrameSession session(host);
    string wait{"\x0b\x0b\xff\0", 4};
    auto text = [&](const string &line) { return char(2) + line + char(0) + wait; };
    auto call = [](const string &name) { return "\x0d\x01"s + name + "\0\0"s; };
    string init = "[CONFIG]\nSTARTMES=scenario\\start.mes\n[FILE]\nbARCMES=0\n";
    string start = "\x04\x03\x2a\xff\x00"s;
    start += text("First");
    start += "\x09\x80\x03\x2a\xef\xff"s;
    size_t branch = start.size();
    start += string(4, 0);
    start += call("SCENARIO/NEXT.MES");
    start += text("Returned") + char(0);
    for (int byte = 0; byte < 4; ++byte)
        start[branch + byte] = char(start.size() >> (8 * byte));
    start += text("Wrong") + char(0);
    for (int i = 0; i < 4; ++i) {
        string index;
        auto add = [&](string name, string data) {
            put(dir / "data" / name, data);
            index += to_string(data.size()) + "\t" + name + "\n";
        };
        add("Book/AI5WIN.INI", i == 3 ? "[CONFIG]\nSTARTMES=missing.mes" : init);
        add("Book/scenario/start.mes", start);
        if (i != 1)
            add("Book/scenario/next.mes", text("Nested") + char(i == 2 ? 0x10 : 0));
        put(dir / "index.tsv", index);
        put(dir / "title.txt", "MES test");
        auto info = host.analyze(dir.string(), false);
        assert(info.find("engine_id\tai5win\n") != string::npos);
        if (i) {
            assert(info.find("playable\tno\n") != string::npos);
            continue;
        }
        if (info.find("playable\tyes\n") == string::npos) {
            cerr << info << endl;
            abort();
        }
        session.open(dir.string());
        auto key = [&](const char *code) {
            host.dispatchInput(code, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
            return session.frame(.1f);
        };
        assert(key("Enter").find("First") != string::npos);
        assert(key("Enter").find("Nested") != string::npos);
        key("F5");
        assert(key("Enter").find("Returned") != string::npos);
        assert(key("F9").find("Nested") != string::npos);
        OchaEvent stop{};
        stop.type = OCHA_STOP;
        host.dispatch(stop);
    }
    cout << "PASS AI5WIN configured entry, bytecode branch, MES call, return, save and failures"
         << endl;
}

static void playWolf(ocha::Engine &host, const fs::path &dir) {
    ocha::test::FrameSession session(host);
    for (int test = 0; test < 4; ++test) {
        auto files = wolf_sample::files(test != 0, test == 2);
        files.emplace_back("Picture/Red.bmp", bitmap(true));
        string index;
        for (auto &[name, data] : files) {
            if (test == 3 && name.ends_with("Story.mps"))
                data.pop_back();
            auto file = "Nested/Data/" + name;
            put(dir / "data" / file, data);
            index += to_string(data.size()) + "\t" + file + "\n";
        }
        put(dir / "index.tsv", index);
        put(dir / "title.txt", "Map events");
        auto info = host.analyze(dir.string(), false);
        assert(info.find("engine_id\twolf\n") != string::npos);
        if (test >= 2) {
            assert(info.find("playable\tno\n") != string::npos);
            if (test == 2)
                assert(info.find("9999") != string::npos);
            continue;
        }
        if (info.find("playable\tyes\n") == string::npos) {
            cerr << info << endl;
            abort();
        }
        session.open(dir.string());
        auto key = [&](const char *code) {
            host.dispatchInput(code, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
            return session.frame(.1f);
        };
        assert(key("Enter").find("Opening") != string::npos);
        assert(key("Enter").find("North") != string::npos);
        key("F5");
        key("ArrowDown");
        assert(key("Enter").find("South route") != string::npos);
        assert(key("F9").find("North") != string::npos);
        assert(key("Enter").find("North route") != string::npos);
        OchaEvent stop{};
        stop.type = OCHA_STOP;
        host.dispatch(stop);
    }
    cout << "PASS WOLF system DB, map events, LZ4, branches, save/load and rejected commands"
         << endl;
}

static void playPygame(ocha::Engine &host, const fs::path &dir) {
    ocha::test::FrameSession session(host);
    const string game = R"(import pygame
pygame.init()
screen = pygame.display.set_mode((320, 180))
clock = pygame.time.Clock()
ship = pygame.Rect(150, 80, 20, 20)
wall = pygame.Rect(180, 70, 10, 40)
color = (255, 0, 0)
while True:
    keys = pygame.key.get_pressed()
    if keys[pygame.K_RIGHT]:
        ship.x += 25
    if ship.colliderect(wall):
        color = (0, 255, 0)
    screen.fill("black")
    pygame.draw.rect(screen, color, ship)
    pygame.display.flip()
    clock.tick(30)
)";
    put(dir / "title.txt", "Keys");
    put(dir / "data/Book/main.py", game);
    put(dir / "index.tsv", to_string(game.size()) + "\tBook/main.py\n");
    auto info = host.analyze(dir.string(), false);
    assert(info.find("runtime\tPygame\n") != string::npos);
    session.open(dir.string());
#ifdef __ANDROID__
    Output out;
    host.setSurface(out.window, 640, 360);
    assert(out.pixel(320, 180) == 255);
#endif
    assert(host.dispatchInput("ArrowRight", OCHA_PHASE_DOWN, 0, 0, OCHA_DEV_KEY));
    session.frame(1.f / 30);
#ifdef __ANDROID__
    assert(out.pixel(370, 180) == 0xff00);
#endif
    assert(host.dispatchInput("ArrowRight", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY));
    session.frame(1.f / 30);
#ifdef __ANDROID__
    assert(out.pixel(370, 180) == 0xff00);
    host.setSurface(nullptr, 0, 0);
#endif
    OchaEvent stop{};
    stop.type = OCHA_STOP;
    host.dispatch(stop);
    cout << "PASS Pygame loop, pressed key, collision, changed color and release" << endl;
}

static void playConstruct(ocha::Engine &host, const fs::path &dir) {
    ocha::test::FrameSession session(host);
    string rows;
    auto add = [&](string name, string content) {
        put(dir / "data/Folder" / name, content);
        rows += to_string(content.size()) + "\tFolder/" + name + "\n";
    };
    add("demo.c3proj", R"({"projectFormatVersion":1,"runtime":"c3","layouts":{"items":["Play"]}})");
    add("objectTypes/Ship.json", R"({"name":"Ship","plugin-id":"Sprite"})");
    add("images/ship-idle-000.bmp", bitmap(true));
    add("layouts/Play.json", R"({"width":1280,"height":720,"eventSheet":"Move",
        "layers":[{"backgroundColor":[0,0,1],"instances":[{"type":"Ship",
        "properties":{"initial-animation":"Idle","initial-frame":0},
        "world":{"x":640,"y":360,"width":80,"height":80,"originX":0.5,"originY":0.5}}]}]})");
    add("eventSheets/Move.json", R"({"events":[{"eventType":"block",
        "conditions":[{"id":"on-key-pressed","objectClass":"Keyboard","parameters":{"key":39}}],
        "actions":[{"id":"move-forward","objectClass":"Ship","parameters":{"distance":"100"}}]}]})");
    put(dir / "title.txt", "Ship");
    put(dir / "index.tsv", rows);
    auto info = host.analyze(dir.string(), false);
    assert(info.find("runtime\tConstruct 3\n") != string::npos);
    session.open(dir.string());
#ifdef __ANDROID__
    Output out;
    host.setSurface(out.window, 640, 360);
    assert(out.pixel(320, 180) == 255);
#endif
    assert(host.dispatchInput("ArrowRight", OCHA_PHASE_DOWN, 0, 0, OCHA_DEV_KEY));
    session.frame(.05f);
#ifdef __ANDROID__
    assert(out.pixel(320, 180) == 0xff0000);
    session.frame(.05f);
    assert(out.pixel(370, 180) == 255);
    host.setSurface(nullptr, 0, 0);
#endif
    OchaEvent stop{};
    stop.type = OCHA_STOP;
    host.dispatch(stop);
    cout << "PASS Construct layout, sprite, key event and movement" << endl;
}

static void playFlash(ocha::Engine &host, const fs::path &dir) {
    auto game = flashGame();
    put(dir / "title.txt", "Vector button");
    put(dir / "data/game.swf", game);
    put(dir / "index.tsv", to_string(game.size()) + "\tgame.swf\n");
    auto info = host.analyze(dir.string(), false);
    assert(info.find("runtime\tFlash AVM1\n") != string::npos);
    host.open(dir.string());
#ifdef __ANDROID__
    Output out;
    host.setSurface(out.window, 640, 360);
    assert(out.pixel(320,180) == 255);
#endif
    OchaEvent pointer{};
    pointer.type = OCHA_DOWN;
    assert(!host.dispatch(pointer));
    pointer.device = OCHA_DEV_POINTER;
    pointer.phase = OCHA_PHASE_DOWN;
    pointer.x = 640;
    pointer.y = 360;
    host.dispatch(pointer);
#ifdef __ANDROID__
    assert(out.pixel(320,180) == 255);
#endif
    pointer.type = OCHA_TOUCH;
    assert(!host.dispatch(pointer));
    pointer.phase = OCHA_PHASE_UP;
    pointer.y = 0; // Release just outside the stage.
    host.dispatch(pointer);
#ifdef __ANDROID__
    assert(out.pixel(320,180) == 255);
#endif
    pointer.y = 360;
    pointer.type = OCHA_DOWN;
    pointer.phase = OCHA_PHASE_DOWN;
    host.dispatch(pointer);
#ifdef __ANDROID__
    assert(out.pixel(320,180) == 255);
#endif
    pointer.type = OCHA_TOUCH;
    pointer.phase = OCHA_PHASE_UP;
    host.dispatch(pointer);
#ifdef __ANDROID__
    assert(out.pixel(320,180) == 0xff0000);
    host.setSurface(nullptr, 0, 0);
#endif
    OchaEvent stop{};
    stop.type = OCHA_STOP;
    host.dispatch(stop);
    game.pop_back();
    put(dir / "data/game.swf", game);
    assert(host.analyze(dir.string(), false).find("playable\tno\n") != string::npos);
    cout << "PASS Flash AVM1 original SWF, vector button, hit test, frame action and truncation" << endl;
}

static void playGB(ocha::Engine &host, const fs::path &dir) {
    ocha::test::FrameSession session(host);
    auto data = gameBoyTestRom();
    put(dir / "data/rom/game.gb", data);
    put(dir / "index.tsv", "32768\trom/game.gb\n");
    put(dir / "title.txt", "cartridge");
    auto info = host.analyze(dir.string(), false);
    assert(info.find("engine_id\tgbstudio\n") != string::npos);
    assert(info.find("playable\tyes\n") != string::npos);
    session.open(dir.string());
#ifdef __ANDROID__
    Output display;
    host.setSurface(display.window, 640, 360);
#endif
    auto frame = [&](float dt, unsigned value) {
        auto json = session.frame(dt);
#ifdef __ANDROID__
        unsigned pixel = display.pixel(320, 180);
        if (pixel != value) {
            cerr << "GB pixel " << pixel << " expected " << value << endl;
            exit(1);
        }
#else
        (void)value;
#endif
        return json;
    };
    constexpr unsigned light = 0xd0f8e0, dark = 0x202808;
    assert(frame(.04f, light).find("animating") != string::npos);
    host.dispatchInput("GamepadA", OCHA_PHASE_DOWN, 0, 0, OCHA_DEV_GAMEPAD);
    frame(.04f, dark);
    host.dispatchInput("F5", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
    assert(frame(0, dark).find("已快存") != string::npos);
    host.dispatchInput("GamepadA", OCHA_PHASE_UP, 0, 0, OCHA_DEV_GAMEPAD);
    frame(.04f, light);
    host.dispatchInput("F9", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
    assert(frame(0, dark).find("已恢复") != string::npos);
    OchaEvent action{};
    action.type = OCHA_PAUSE;
    host.dispatch(action);
    frame(.04f, dark);
    action.type = OCHA_RESUME;
    host.dispatch(action);
    frame(.04f, light);
#ifdef __ANDROID__
    host.setSurface(nullptr, 0, 0);
#endif
    action.type = OCHA_STOP;
    host.dispatch(action);
    bool saved = false;
    for (const auto &file : fs::directory_iterator(dir))
        if (file.path().extension() == ".save" && file.file_size() == 8192) saved = true;
    assert(saved);
    data[0x14d]++;
    put(dir / "data/rom/game.gb", data);
    assert(host.analyze(dir.string(), false).find("playable\tno\n") != string::npos);
    cout << "PASS native GB input, palette, pause, resume, SRAM and snapshot" << endl;
}

static void playBitsy(ocha::Engine &host, const fs::path &dir) {
    ocha::test::FrameSession session(host);
    string data = "Garden\n\n# BITSY VERSION 5.3\n\nPAL 0\n0,0,0\n255,0,0\n0,255,0\n\n";
    data += "PAL 1\n0,0,255\n255,0,0\n0,255,0\n\n";
    for (int room = 0; room < 2; ++room) {
        data += "ROOM " + to_string(room) + "\n";
        for (int y = 0; y < 16; ++y) {
            string row(16, '0');
            if (!room && y == 8) row[9] = 'w';
            data += row + "\n";
        }
        data += room ? "PAL 1\n\n" : "EXT 8,9 1 2,2\nITM key 8,7\nPAL 0\n\n";
    }
    string solid, blank;
    for (int i = 0; i < 8; i++) {
        solid += "11111111\n";
        blank += "00000000\n";
    }
    data += "TIL w\n" + solid + "WAL true\n\nSPR A\n" + solid + ">\n" + blank +
            "POS 0 8,8\n\nSPR cat\n" + solid + "DLG cat\nPOS 0 7,8\n\nITM key\n" + solid +
            "DLG key\n\nDLG cat\nMeow\n\nDLG key\nKey found\n";
    put(dir / "title.txt", "world");
    put(dir / "index.tsv", to_string(data.size()) + "\tworld.bitsy\n");
    auto invalid = data;
    invalid.replace(invalid.rfind("PAL 1"), 5, "PAL x");
    put(dir / "data/world.bitsy", invalid);
    assert(host.analyze(dir.string(), false).find("playable\tno\n") != string::npos);
    put(dir / "data/world.bitsy", data);
    session.open(dir.string());
#ifdef __ANDROID__
    Output out;
    host.setSurface(out.window, 640, 360);
#endif
    auto frame = [&](string key, int rgb) {
        if (key == "timer") {
            OchaEvent tick{};
            tick.type = OCHA_TIMER;
            host.dispatch(tick);
        } else if (!key.empty()) host.dispatchInput(key, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
        auto result = session.frame();
#ifdef __ANDROID__
        const auto got = out.pixel(330, 190);
        if (got != unsigned(rgb)) {
            cerr << "Bitsy pixel after " << key << ": " << got << " vs " << rgb << endl;
            exit(1);
        }
#else
        (void)rgb;
#endif
        return result;
    };
    constexpr int green = 0x00ff00, blue = 0xff0000;
    assert(frame("", green).find("Garden") != string::npos);
    frame("Enter", green);
    frame("timer", 0);
    frame("timer", green);
    frame("ArrowRight", green);
    assert(frame("ArrowLeft", green).find("Meow") != string::npos);
    frame("Enter", green);
    assert(frame("ArrowUp", 0).find("Key found") != string::npos);
    frame("Enter", 0);
    frame("ArrowDown", green);
    frame("F5", green);
    frame("ArrowDown", blue);
    frame("F9", green);
    assert(frame("ArrowUp", 0).find("Key found") == string::npos);
#ifdef __ANDROID__
    host.setSurface(nullptr, 0, 0);
#endif
    OchaEvent stop{};
    stop.type = OCHA_STOP;
    host.dispatch(stop);
    cout << "PASS native Bitsy animation, walls, items, dialogue, exit and save/load" << endl;
}

static void play(ocha::Engine &host, const string &dir, const string &id) {
    ocha::test::FrameSession session(host);
    session.open(dir);
    assert(session.frame().find("开始游戏") != string::npos);
#ifdef __ANDROID__
    Output out;
    host.setSurface(out.window, 640, 360);
    out.pixel();
#endif
    auto key = [&](const char *code) {
        if (code)
            host.dispatchInput(code, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
        return session.frame(.1f);
    };
    auto check = [](const string &frame, const string &part) {
        if (frame.find(part) == string::npos) {
            cerr << "Missing " << part << " in " << frame << endl;
            exit(1);
        }
    };
    const bool textOnly = (id == "twine" || id == "ink");
    check(key("Enter"), "Hello");
    if (textOnly) {
        check(key("F5"), "Hello");
        check(key("Enter"), "Left");
        key("ArrowDown");
        check(key("Enter"), "Correct");
        check(key("F9"), "Hello");
#ifdef __ANDROID__
        host.setSurface(nullptr, 0, 0);
#endif
        OchaEvent stop{};
        stop.type = OCHA_STOP;
        host.dispatch(stop);
        return;
    }
#ifdef __ANDROID__
    assert(out.pixel() == 255);
#endif
    auto frame = key("Enter");
    check(frame, "Second");
    check(frame, "[\"animating\",\"1\"]");
#ifdef __ANDROID__
    unsigned intermediate = out.pixel();
    assert((intermediate & 255) > 0 && (intermediate >> 16) > 0);
#endif
    // The decoder reports the transition to idle once, on the frame it occurs.
    int animationStops = 0;
    for (int i = 0; i < 5; i++) {
        frame = key(nullptr);
        if (frame.find("[\"animating\",\"0\"]") != string::npos) ++animationStops;
#ifdef __ANDROID__
        auto rgb = out.pixel();
        if (i == 4)
            assert(rgb == 0xff0000);
#endif
    }
    assert(animationStops == 1);
    assert(frame.find("[\"animating\",\"1\"]") == string::npos);
#ifdef __ANDROID__
    host.setSurface(nullptr, 0, 0);
#endif
    check(key("F5"), "Second");
    check(key("Enter"), "Left");
    key("ArrowDown");
    check(key("Enter"), "Correct");
    check(key("F9"), "Second");
    OchaEvent stop{};
    stop.type = OCHA_STOP;
    host.dispatch(stop);
}

static void playHotspots(ocha::Engine &host, const fs::path &dir) {
    ocha::test::FrameSession session(host);
    string script = R"ns(;mode640
*start
btn 10,0,0,50,50,0,0
btn 27,80,100,50,50,0,0
btnwait %0
if %0=27 goto *right
Wrong\
end
*right
Found %0\
end
)ns";
    put(dir / "data/0.txt", script);
    put(dir / "index.tsv", to_string(script.size()) + "\t0.txt\n");
    put(dir / "title.txt", "Pointer input");
    auto tap = [&](float x, float y) {
        OchaEvent e{};
        e.x = x;
        e.y = y;
        e.type = OCHA_DOWN;
        e.device = OCHA_DEV_POINTER;
        e.phase = OCHA_PHASE_DOWN;
        host.dispatch(e);
        e.type = OCHA_TOUCH;
        e.phase = OCHA_PHASE_UP;
        host.dispatch(e);
        return session.frame();
    };
    auto key = [&](const char *s) {
        host.dispatchInput(s, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
        return session.frame();
    };
    session.open(dir.string());
    session.frame();
    key("Enter");
    key("F5");
    assert(tap(260, 180).find("Found") == string::npos);
    assert(tap(160, 150).find("Found 27") != string::npos);
    key("F9");
    assert(tap(25, 25).find("Wrong") != string::npos);
    key("F9");
    key("ArrowDown");
    assert(key("Enter").find("Found 27") != string::npos);
    OchaEvent stop{};
    stop.type = OCHA_STOP;
    host.dispatch(stop);
    cout << "PASS scaled sprite hotspots, edge exclusion, route replay and keyboard selection" << endl;
}

int main(int argc, char **argv) {
    assert(argc == 4);
    const auto total = size(cases);
    assert(total >= 40 && total == size_t(atoi(argv[3])));
    set<string> ids;
    string paths;
    for (auto &test : cases) {
        assert(ids.insert(test.id).second);
#ifdef __ANDROID__
        string ext = ".so";
#else
        string ext = ".dll";
#endif
        auto path = (fs::path(argv[1]) / (test.id + ext)).string();
        assert(ocha::Engine::inspectPlugin(path).starts_with("engines\t" + test.id + "\t"));
        paths += (paths.empty() ? "" : ",") + path;
    }
    ocha::Engine host("", &paths);
    unsigned stories = 0;
    for (auto &test : cases) {
        auto root = fs::path(argv[2]) / test.id;
        create(root / "valid", test, false);
        create(root / "negative", test, true);
        auto dir = (root / "valid").string();
        auto result = host.analyze(dir, false);
        if (result.find("engine_id\t" + test.id + "\n") == string::npos ||
            result.find(test.story ? "playable\tyes\n" : "playable\tno\n") == string::npos) {
            cerr << "Expected " << test.id << ", got " << result << endl;
            return 1;
        }
        if (test.story) {
            cout << "Playing " << test.id << endl;
            play(host, dir, test.id);
            ++stories;
        } else
            assert(result.find("reason\t") != string::npos);
        auto negative = host.analyze((root / "negative").string(), false);
        if (negative.find("engine_id\t\n") == string::npos) {
            cerr << "False positive for " << test.id << ": " << negative << endl;
            return 1;
        }
        cout << "PASS " << test.id << (test.story ? " scene" : " index") << endl;
    }
    assert(stories >= 13);
    playHotspots(host, fs::path(argv[2]) / "ns-hotspots");
    playLive(host, fs::path(argv[2]) / "live-native");
    native_scenarios::playPal(host, fs::path(argv[2]) / "softpal-native");
    native_scenarios::playSS(host, fs::path(argv[2]) / "siglus-native");
    native_scenarios::playAdvHD(host, fs::path(argv[2]) / "advhd-native");
    native_scenarios::playShSystem(host, fs::path(argv[2]) / "shsystem-native");
    native_scenarios::playQlie(host, fs::path(argv[2]) / "qlie-native");
    native_scenarios::playSLG(host, fs::path(argv[2]) / "slg-native");
    native_scenarios::playMSC(host, fs::path(argv[2]) / "msc-native");
    native_scenarios::playHcb(host, fs::path(argv[2]) / "fvp-native");
    native_scenarios::playYbn(host, fs::path(argv[2]) / "yuris-native");
    native_scenarios::playGLS(host, fs::path(argv[2]) / "gls-native");
    native_scenarios::playLeaf(host, fs::path(argv[2]) / "leaf-native");
    native_scenarios::playNss(host, fs::path(argv[2]) / "nitroplus-native");
    native_scenarios::playRld(host, fs::path(argv[2]) / "exhibit-native");
    native_scenarios::playAI6(host, fs::path(argv[2]) / "ai6-native");
    native_scenarios::playSilkys(host, fs::path(argv[2]) / "silkys-native");
    native_scenarios::playNekoSdk(host, fs::path(argv[2]) / "nekosdk-native");
    native_scenarios::playIgs(host, fs::path(argv[2]) / "noesis-native");
    native_scenarios::playGsc(host, fs::path(argv[2]) / "liarsoft-native");
    native_scenarios::playDdw(host, fs::path(argv[2]) / "ddsystem-native");
    native_scenarios::playTak(host, fs::path(argv[2]) / "digitalworks-native");
    native_scenarios::playMls(host, fs::path(argv[2]) / "malie-native");
    native_scenarios::playRio(host, fs::path(argv[2]) / "shiinario-native");
    native_scenarios::playPs2a(host, fs::path(argv[2]) / "cmvs-native");
    native_scenarios::playAdvTxt(host, fs::path(argv[2]) / "circus-native");
    native_scenarios::playGold(host, fs::path(argv[2]) / "goldsrc-native");
    native_scenarios::playVbsp(host, fs::path(argv[2]) / "source-native");
    native_scenarios::playMission(host, fs::path(argv[2]) / "cryengine-native");
    native_scenarios::playOrs(host, fs::path(argv[2]) / "stack-native");
    native_scenarios::playEmon(host, fs::path(argv[2]) / "emon-native");
    native_scenarios::playEscr(host, fs::path(argv[2]) / "escude-native");
    native_scenarios::playAdb(host, fs::path(argv[2]) / "maika-native");
    native_scenarios::playBcs(host, fs::path(argv[2]) / "glib-native");
    native_scenarios::playTanuki(host, fs::path(argv[2]) / "tanuki-native");
    testPackageImports(host, fs::path(argv[2]) / "package-imports");
    native_scenarios::playSrpg(host, fs::path(argv[2]) / "srpg-native");
    native_scenarios::playIsm(host, fs::path(argv[2]) / "ism-native");
    native_scenarios::playXuse(host, fs::path(argv[2]) / "xuse-native");
    native_scenarios::playCherry(host, fs::path(argv[2]) / "cherry-native");
    native_scenarios::playGiga(host, fs::path(argv[2]) / "giga-native");
    native_scenarios::playActiveSoft(host, fs::path(argv[2]) / "activesoft-native");
    native_scenarios::playNekopack(host, fs::path(argv[2]) / "nekopack-native");
    native_scenarios::playFlyingShine(host, fs::path(argv[2]) / "flyingshine-native");
    native_scenarios::playWinters(host, fs::path(argv[2]) / "winters-native");
    native_scenarios::playSuperNekoX(host, fs::path(argv[2]) / "supernekox-native");
    native_scenarios::playTaskforce(host, fs::path(argv[2]) / "taskforce-native");
    native_scenarios::playDjSystem(host, fs::path(argv[2]) / "djsystem-native");
    native_scenarios::playGem(host, fs::path(argv[2]) / "gem-native");
    native_scenarios::playLambda(host, fs::path(argv[2]) / "lambda-native");
    native_scenarios::playE3(host, fs::path(argv[2]) / "e3-native");
    native_scenarios::playKscript(host, fs::path(argv[2]) / "kscript-native");
    native_scenarios::playDen(host, fs::path(argv[2]) / "den-native");
    native_scenarios::playCaramelBox(host, fs::path(argv[2]) / "caramelbox-native");
    native_scenarios::report(fs::path(argv[2]));
    playAI5(host, fs::path(argv[2]) / "ai5-native");
    playWolf(host, fs::path(argv[2]) / "wolf-native");
    playPygame(host, fs::path(argv[2]) / "pygame-native");
    playConstruct(host, fs::path(argv[2]) / "construct-native");
    playFlash(host, fs::path(argv[2]) / "flash-game");
    playBitsy(host, fs::path(argv[2]) / "bitsy-native");
    playGB(host, fs::path(argv[2]) / "gb-native");
    cout << total << " distinct modules, " << total << " positives, " << total << " negatives, "
         << stories << " script paths with choices, transitions and saves passed" << endl;
}

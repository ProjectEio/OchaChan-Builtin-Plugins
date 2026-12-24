// Test the plugin hand-off without requiring an Android renderer on the build host.
#include "engine.hpp"
#include "frame_json.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

#include "android_output.hpp"

namespace fs = std::filesystem;
using namespace std;

#include "native_projects.hpp"

static void checkSrpgProject(ocha::test::FrameSession &session, const fs::path &dir, const string &name,
                             string frame) {
    auto &host = session.host;
    const bool mines = name == "Minesweeper";
    auto step = [&](int frames, const char *key = nullptr) {
        if (key)
            host.dispatchInput(key, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
        for (int i = 0; i < frames; ++i) {
            frame = session.frame(.1f);
            if (frame.find("场景执行中止") != string::npos ||
                frame.find("无法读取") != string::npos || frame.find("无法写入") != string::npos ||
                frame.find("存档失败") != string::npos)
                throw runtime_error("SRPG scene failed: " + frame);
        }
    };
    auto expect = [&](const string &value) {
        if (frame.find("\"" + value + "\"") == string::npos)
            throw runtime_error("SRPG missing " + value + " in " + frame);
    };
    step(15);
    expect(mines ? "New Game" : "Single Player");
    if (mines)
        expect("Leaderboard");
    step(3, "ArrowDown");
    if (mines) {
        step(3, "ArrowDown");
        step(10, "Enter");
        expect("Leaderboards");
        expect("PIKE/Time:999");
        step(6, "Enter");
        if (frame.find("Leaderboards") != string::npos)
            throw runtime_error("Leaderboard did not close");
        step(3, "ArrowUp");
    }
    step(3, "ArrowUp");
    step(17, "Enter");
    expect("Easy");
    expect("Medium");
    expect("Hard");
    if (!mines)
        expect("Local PvP");
    step(15, "Enter");
    expect(mines ? "Bomb" : "White");
    expect(mines ? "Time" : "Black");
    // Move to an empty square or a legal opening move.
    step(2, mines ? "ArrowRight" : "ArrowUp");
    step(2, mines ? "ArrowDown" : "ArrowUp");
    step(2, mines ? "ArrowRight" : "ArrowUp");
    step(4, "Enter");
    expect(mines ? "Reveal" : "Put");
    if (mines)
        expect("Flag");
    step(1, "F5");
    expect("进度已保存");
    step(3, "Escape");
    if (frame.find(mines ? "Reveal" : "Put") != string::npos)
        throw runtime_error("Map command did not close");
    step(1, "F9");
    expect(mines ? "Reveal" : "Put");
#ifdef __ANDROID__
    auto sampleTile = [&]() {
        Output output;
        host.setSurface(output.window, 640, 360);
        // Compare the interior of the selected tile, away from the cursor.
        auto pixel = output.pixel(mines ? 134 : 302, mines ? 33 : 191);
        host.setSurface(nullptr, 0, 0);
        return pixel;
    };
    unsigned before = sampleTile();
#endif
    step(1, "Enter");
#ifdef __ANDROID__
    unsigned after = sampleTile();
    if (before == after)
        throw runtime_error("SRPG tile did not change: " + to_string(before));
#endif
    step(35);
    expect(mines ? "Bomb" : "White");
    if (!mines && !fs::exists(dir / "srpgstudio-interrupt.save"))
        throw runtime_error("missing SRPG interruption save");
}

int main(int argc, char **argv) try {
    if (argc != 3) return 2;
    fs::path root = argv[2];
    string paths;
    ifstream list(root / "plugins.txt");
    if (!list) throw runtime_error("Cannot read plugins.txt");
    for (string id; getline(list, id);) {
#ifdef __ANDROID__
        const auto dll = (fs::absolute(argv[1]) / (id + ".so")).string();
#else
        const auto dll = (fs::absolute(argv[1]) / (id + ".dll")).string();
#endif
        paths += (paths.empty() ? "" : ",") + dll;
    }
    ocha::Engine host("", &paths);
    ifstream cases(root / "cases.tsv");
    if (!cases) throw runtime_error("Cannot read cases.tsv");
    int count = 0, errors = 0;
    for (string line; getline(cases, line);) {
        const auto sep = line.find('\t');
        string name = line.substr(0, sep), id = line.substr(sep + 1);
        auto dir = root / name;
        ++count;
        try {
            auto info = host.analyze(dir.string(), false);
            bool negative = id == "-";
            if (info.find(negative ? "playable\tno\n" : "playable\tyes\n") == string::npos ||
                (!negative && info.find("engine_id\t" + id + "\n") == string::npos))
                throw runtime_error(info);
            if (name=="wolf-3724" && (info.find("engine_id\twolf\n")==string::npos ||
                info.find("图块渲染")==string::npos)) throw runtime_error(info);
            if ((name == "vbsp-complex" && info.find("engine_id\tsource\n") == string::npos) ||
                (name == "mission-complex" && info.find("engine_id\tcryengine\n") == string::npos))
                throw runtime_error("unrecognized reference scene: " + info);
            if (name.starts_with("c3-") && (info.find("entry\tBook/project.c3proj\n")==string::npos ||
                info.find("local-web/1")!=string::npos))
                throw runtime_error("native project was replaced: " + info);
            if (name.starts_with("defold-") || name.starts_with("gm-") || name.starts_with("cocos-")) {
                auto key = name.starts_with("defold-") ? "defold" : name.starts_with("gm-") ? "gamemaker" : "cocos2d";
                if (info.find(string("engine_id\t") + key + "\n") == string::npos ||
                    info.find("local-web/1") != string::npos)
                    throw runtime_error("project recognition changed " + info);
            }
            if (!negative) {
                ocha::test::FrameSession session(host);
                session.open(dir.string());
                auto frame = session.frame();
                if ((name.starts_with("magic-door") || name.starts_with("trolley-")) &&
                    (info.find("local-web/1") != string::npos || frame.find("open_player") != string::npos))
                    throw runtime_error("expected direct document execution");
                if (info.find("metadata\tlocal-web/1\n") != string::npos) {
                    if (frame.find("[\"local_web\",\"") == string::npos) throw runtime_error(frame);
                } else if (name == "advtxt-reference" || name == "ors-reference" || name == "bcs-reference" ||
                           name == "srpg-reference" || name == "srpg-chess-reference") {
                    ifstream expectedFile(dir / "expected.txt");
                    string expected;
                    getline(expectedFile, expected);
                    const char *code = id == "stack" ? "ArrowRight" : "Enter";
                    host.dispatchInput(code, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
                    auto first = session.frame(.1f);
                    if (expected.empty() || first.find(expected) == string::npos)
                        throw runtime_error("reference dialogue not reached: " + first);
                    string next;
                    if (id == "glib" && (!getline(expectedFile, next) || next.empty()))
                        throw runtime_error("missing second speaker");
                    for (auto *key : {"F5", code, "F9"}) {
                        host.dispatchInput(key, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
                        frame = session.frame(.1f);
                        if (key == code && !next.empty() && frame.find(next) == string::npos)
                            throw runtime_error("second speaker not reached: " + frame);
                    }
                    if (frame.find(expected) == string::npos)
                        throw runtime_error("reference scene not restored: " + frame);
                } else if (id == "defold" || id == "gamemaker" || id == "cocos2d") {
                    checkNativeProject(session, name, frame);
                } else if (id == "srpgstudio") {
                    if (info.find("runtime\tSRPG Studio ScriptCall\n") == string::npos ||
                        info.find("local-web/1") != string::npos)
                        throw runtime_error("expected native SRPG title: " + info);
                    checkSrpgProject(session, dir, name, frame);
                } else if (id == "nitroplus") {
                    auto enter = [&] {
                        host.dispatchInput("Enter", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
                        return session.frame(.1f);
                    };
                    auto click = [&](int x, int y) {
                        OchaEvent input{};
                        input.x = float(x);
                        input.y = float(y);
                        input.type = OCHA_DOWN;
                        input.device = OCHA_DEV_POINTER;
                        input.phase = OCHA_PHASE_DOWN;
                        host.dispatch(input);
                        input.type = OCHA_TOUCH;
                        input.phase = OCHA_PHASE_UP;
                        host.dispatch(input);
                        return session.frame(.1f);
                    };
                    enter();
                    enter();
                    auto fade = enter();
                    if (fade.find("[\"animating\",\"1\"]") == string::npos)
                        throw runtime_error("no NSS fade " + fade);
                    for (int i=0; i<31; ++i) session.frame(.1f);
                    enter();
                    enter();
                    click(48, 48);
                    if (click(250, 250).find("章节已结束") != string::npos ||
                        click(96, 96).find("章节已结束") == string::npos)
                        throw runtime_error("NSS window did not crop the choice");
                } else if (id == "siglus") {
                    auto press = [&](const char *code, const string &expected) {
                        host.dispatchInput(code, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
                        string page = session.frame(.1f);
                        if (page.find(expected) == string::npos)
                            throw runtime_error("Siglus SS " + page);
                    };
                    press("Enter", "ゲームを始める");
                    if (name == "siglus-exit") {
                        press("ArrowDown", "ゲームを終わる");
                        press("Enter", "剧本已结束");
                    } else {
                        press("Enter", "夢を見ていた");
                        press("F5", "夢を見ていた");
                        press("Enter", "真人");
                        press("Enter", "理樹");
                        press("F9", "夢を見ていた");
                    }
                } else if (id == "pygame") {
                    if (info.find("runtime\tPygame\n") == string::npos) throw runtime_error(info);
                    for(int i=0; i<270; ++i) {
                        if(i%90==0) host.dispatchInput("ArrowUp",OCHA_PHASE_DOWN,0,0, OCHA_DEV_KEY);
                        if(i%90==45) host.dispatchInput("ArrowUp",OCHA_PHASE_UP,0,0, OCHA_DEV_KEY);
                        frame=session.frame(1.f/60);
                        if (frame.find("[\"animating\",\"1\"]")==string::npos) throw runtime_error(frame);
                    }
                } else if (id == "construct") {
                    if (frame.find("Score: 0") == string::npos) throw runtime_error(frame);
                    auto advance = [&](int frames) {
                        for (int i = 0; i < frames; ++i) frame = session.frame(.1f);
                    };
                    advance(20);
                    if (frame.find("Score: 1") == string::npos) throw runtime_error(frame);
                    host.dispatchInput("ArrowUp", OCHA_PHASE_DOWN, 0, 0, OCHA_DEV_KEY);
                    host.dispatchInput("ArrowUp", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
                    advance(34);
                    if (frame.find("Score: 0") == string::npos) throw runtime_error(frame);
                } else if (id == "flash") {
                    if (info.find("runtime\tFlash AVM1\n") == string::npos)
                        throw runtime_error("expected AVM1 button execution");
                    host.dispatchInput("Enter", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
                    session.frame(.1f);
                } else if (id == "gbstudio") {
                    if (info.find("runtime\tGame Boy\n") == string::npos)
                        throw runtime_error("expected native cartridge");
                    for (int tick = 0; tick < 420; ++tick) {
                        if (tick == 130) host.dispatchInput("Enter", OCHA_PHASE_DOWN, 0, 0, OCHA_DEV_KEY);
                        if (tick == 150) host.dispatchInput("Enter", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
                        if (tick == 180) host.dispatchInput("GamepadA", OCHA_PHASE_DOWN, 0, 0, OCHA_DEV_GAMEPAD);
                        if (tick == 210) host.dispatchInput("GamepadA", OCHA_PHASE_UP, 0, 0, OCHA_DEV_GAMEPAD);
                        if (tick == 250) host.dispatchInput("ArrowRight", OCHA_PHASE_DOWN, 0, 0, OCHA_DEV_KEY);
                        if (tick == 310) host.dispatchInput("ArrowRight", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
                        if (tick == 320) host.dispatchInput("F5", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
                        if (tick == 400) host.dispatchInput("F9", OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
                        auto step = session.frame(70224.f / 4194304.f);
                        if (step.find("[\"animating\",\"1\"]") == string::npos ||
                            (tick == 320 && step.find("已快存") == string::npos) ||
                            (tick == 400 && step.find("已恢复") == string::npos))
                            throw runtime_error("GB frame " + to_string(tick) + " " + step);
                    }
                } else if (id == "bitsy") {
                    if (frame.find("texts\":[]") != string::npos) throw runtime_error("no game title");
                    auto press = [&](const char *key) {
                        host.dispatchInput(key, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
                        return session.frame();
                    };
                    press("Enter");
                    press("ArrowRight");
                    if (press("F5").find("已保存进度") == string::npos)
                        throw runtime_error("Bitsy quick save failed");
                    press("ArrowDown");
                    if (press("F9").find("已恢复进度") == string::npos)
                        throw runtime_error("Bitsy quick load failed");
                } else {
                    if (frame.find("开始游戏") == string::npos) throw runtime_error("no title");
                    auto key = [&](const char *code) {
                        host.dispatchInput(code, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
                        return session.frame(.1f);
                    };
                    auto first = key("Enter");
                    if (first.find("开始游戏") != string::npos) throw runtime_error("no start");
                    key("F5");
                    auto second = key("Enter");
                    if (second == first) throw runtime_error("stalled");
                    if (id == "renpy") {
                        auto third = key("Enter");
                        auto menu = key("Enter");
                        if (menu.find("moscow") == string::npos || menu.find("Harvard") == string::npos)
                            throw runtime_error("choice missing " + menu);
                        key("ArrowDown");
                        auto next = key("Enter");
                        if (next.find("BTEC") == string::npos) throw runtime_error("branch failed " + next);
                    }
                    if (id == "kirikiri" && (first.find("First") == string::npos || second.find("Second") == string::npos))
                        throw runtime_error("missing archived dialogue");
                    if (id == "monogatari" && name.starts_with("magic-door-") &&
                        name.back() >= '0' && name.back() <= '2') {
                        if (first.find("7:45") == string::npos) throw runtime_error("wrong opening");
                        string page = second;
                        for (int steps = 0; steps < 60 && page.find("student council room and try") == string::npos; ++steps)
                            page = key("Enter");
                        if (page.find("student council room and try") == string::npos)
                            throw runtime_error("did not reach choices");
                        const int route = name.back() - '0';
                        for (int i = 0; i < route; ++i) key("ArrowDown");
                        const char *ending[] = {"bad ending!", "end of the story!", "good ending!"};
                        bool reached = false;
                        for (int i = 0; i < 30; ++i) {
                            page = key("Enter");
                            if (page.find(ending[route]) != string::npos) reached = true;
                            if (page.find("剧本已结束") != string::npos) break;
                        }
                        if (!reached || page.find("剧本已结束") == string::npos)
                            throw runtime_error("ending not reached " + page);
                        key("Enter");
                    }
                    if (id == "vnmaker" && second.find("Who are you?") == string::npos)
                        throw runtime_error("scene or common event failed " + second);
                    auto loaded = key("F9");
                    if (loaded.find(id == "renpy" ? "walk up" : id == "webgal" ? "你好" :
                            id == "monogatari" ? "7:45" : id == "vnmaker" ? "some text" : "First") == string::npos)
                        throw runtime_error("load failed");
                    if (id == "webgal") {
                        if (key("Enter").find("欢迎使用") == string::npos ||
                            key("Enter").find("普通对话框") == string::npos ||
                            key("Enter").find("小头像") == string::npos ||
                            key("Enter").find("选项2") == string::npos)
                            throw runtime_error("WebGAL scene did not reach the two choices");
                    }
                }
                OchaEvent stop{};
                stop.type = OCHA_STOP;
                host.dispatch(stop);
            }
            cout << "PASS " << name << " " << id << endl;
        } catch (const exception &error) {
            cerr << "FAIL " << name << " " << error.what() << endl;
            ++errors;
        }
    }
    return count && !errors ? 0 : 1;
} catch (const exception &error) {
    cerr << "FAIL preparing game samples: " << error.what() << endl;
    return 1;
}

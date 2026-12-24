#include "engine.hpp"
#include "frame_json.hpp"
#include "flash_game.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;
using namespace std;

static void write(const fs::path &path, const string &data) {
    fs::create_directories(path.parent_path());
    ofstream f(path, ios::binary);
    f << data;
    assert(f);
}

int main(int argc, char **argv) {
    assert(argc == 4);
    const auto plugins = fs::absolute(argv[1]);
    const auto work = fs::absolute(argv[2]);
    const string wasm("\0asm\1\0\0\0", 8);
    const string swf = string("FWS\x08\x10", 5) + string(11, '\0');
    auto check = [&](string id, const vector<pair<string, string>> &files,
                     string entry, bool playable = true) {
        static unsigned index = 0;
        const auto dir = work / to_string(++index);
        string rows;
        for (auto &[name, bytes] : files) {
            rows += to_string(bytes.size()) + "\t" + name + "\n";
            write(dir / "data" / name, bytes);
        }
        write(dir / "index.tsv", rows);
        write(dir / "title.txt", "Launch test\n");
        auto path = id == "test_player" ? fs::absolute(argv[3]).string() :
                                         (plugins / (id + ".dll")).string();
        ocha::Engine host("", &path);
        auto info = host.analyze(dir.string(), false);
        if (info.find("playable\t"s + (playable ? "yes\n" : "no\n")) == string::npos ||
            info.find("entry\t" + entry + "\n") == string::npos)
            cerr << "Unexpected launch result for " << id << " case " << index << ": " << info << endl;
        assert(info.find("playable\t"s + (playable ? "yes\n" : "no\n")) != string::npos);
        assert(info.find("entry\t" + entry + "\n") != string::npos);
        assert(info.find("stage\t") == string::npos);
        ocha::test::FrameSession session(host);
        if (!playable) {
            try {
                session.open(dir.string());
                assert(false && "unsupported entry started");
            } catch (const runtime_error &) {}
            return;
        }
        session.open(dir.string());
        auto frame = session.frame();
        if (id == "test_player") {
            assert(frame.find(R"(["open_player","nested/start.probe","test_player"])") != string::npos);
            assert(frame.find("too-") == string::npos);
            assert(session.frame().find("open_player") == string::npos);
        } else if (id == "flash") {
            assert(info.find("runtime\tFlash AVM1\n") != string::npos);
            assert(frame.find("local_web") == string::npos);
        } else {
            assert(frame.find("[\"local_web\",\"" + entry + "\"]") != string::npos);
        }
    };

    check("test_player", {{"nested/start.probe", "ok"}}, "nested/start.probe");
    const string flash = "<script src='lib/ruffle.js'></script><embed src='movie.swf'>";
    vector<pair<string, string>> files{
        {"index.html", "<script src='lib/ruffle.js'></script><embed src='absent.swf'>"},
        {"play.htm", flash}, {"movie.swf", swf}, {"lib/ruffle.js", "x"}, {"lib/v.wasm", wasm}};
    check("flash", files, "movie.swf", false);
    files.emplace_back("lib/core.ruffle.v.js", "x");
    check("flash", files, "movie.swf", false);
    files.emplace_back("index.htm", flash);
    check("flash", files, "movie.swf", false);
    files[2].second = flashGame();
    check("flash", files, "movie.swf");

    files = {{"index.html", "<canvas></canvas><!--pygbag--><script src='pythons.js'></script>'game.apk'"},
             {"pythons.js", "x"}, {"game.apk", "PK\003\004"}, {"v.wasm", "invalid"}};
    check("pygame", files, "", false);
    files.back().second = wasm;
    check("pygame", files, "index.html");
    auto &html = files.front().second;
    html.insert(html.find("src="), "data-");
    check("pygame", files, "", false);

    files = {{"index.html", "<canvas></canvas><script src='Game.UE4.js'></script>"},
             {"Game.UE4.js", "x"}, {"Game.data", "x"}, {"Game.js", "x"}, {"Game.wasm", wasm}};
    check("unreal", files, "", false);
    files.emplace_back("Game.data.js", "x");
    check("unreal", files, "index.html");

    const string story = "<tw-storydata><tw-passagedata></tw-passagedata></tw-storydata>";
    const string data = "This is embedded data, not a startup script.</script>";
    check("twine", {{"index.html", story + "<script type='text/custom'>" + data}}, "index.html", false);
    check("twine", {{"index.html", story + "<script type='module'>document.title = 'a local export';</script>"}},
          "index.html", false);
    cout << "PASS generic player launch, web resource checks, and terminal native selection\n";
}

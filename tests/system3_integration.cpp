#include "engine.hpp"
#include "frame_json.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace std;
namespace fs = std::filesystem;

int main(int argc, char **argv) try {
    if (argc != 3) return 2;
    const string path = fs::absolute(argv[1]).string();
    ocha::Engine host("", &path);
    auto check = [&](string sample, string runtime, string entry) {
        const auto root = (fs::path(argv[2]) / sample).string();
        auto info = host.analyze(root, false);
        bool playable = !runtime.empty();
#ifndef __ANDROID__
        playable = false; // The Windows import host has no Android activity.
#endif
        if (info.find(playable ? "playable\tyes\n" : "playable\tno\n") == string::npos ||
            (!runtime.empty() && (info.find("engine_id\tsystem3\n") == string::npos ||
                    info.find("runtime\t" + runtime + "\n") == string::npos ||
                    info.find("entry\t" + entry + "\n") == string::npos)))
            throw runtime_error(sample + "\n" + info);
        if (playable) {
            ocha::test::FrameSession session(host);
            session.open(root);
            auto result = session.frame();
            if (result.find("[\"open_player\",\"" + entry + "\",\"system3\"]") == string::npos)
                throw runtime_error("Missing startup event " + result);
            ofstream(fs::path(root) / "launch.txt") << entry;
        }
        cout << "PASS " << sample << " " << (playable ? "dispatch " : "import ") << entry << endl;
    };
    for (int i = 1; i <= 3; ++i)
        check("system" + to_string(i), "system3", "nested/ADISK.DAT");
    check("gakuen_king", "system3", "nested/ADISK.DAT");
    check("system39", "xsystem35", "nested/testSA.ALD");
    check("translated", "xsystem35", "nested/testsa_CHS.ald");
    check("mixed", "xsystem35", "nested/testSA.ALD");
    for (auto name : {"broken", "link", "image", "short", "notcode", "resources"})
        check(name, "", "");
    return 0;
} catch (const exception &e) {
    cerr << e.what() << endl;
    return 1;
}

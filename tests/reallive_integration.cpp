#include "engine.hpp"
#include "frame_json.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace std;

int main(int argc, char **argv) try {
    if (argc != 3) return 2;
    const string path = fs::absolute(argv[1]).string();
    ocha::Engine host("", &path);
    int valid = 0, invalid = 0;
    for (const auto &dir : fs::directory_iterator(argv[2])) {
        if (!dir.is_directory() || !fs::exists(dir.path() / "index.tsv")) continue;
        auto info = host.analyze(dir.path().string(), false);
        const bool ready = info.find("playable\tyes\n") != string::npos;
        if (dir.path().filename().string().starts_with("bad-")) {
            if (ready) throw runtime_error("Invalid archive accepted " + info);
            ++invalid;
            continue;
        }
        if (info.find("engine_id\treallive\n") == string::npos ||
            info.find("runtime\tRLVM\n") == string::npos ||
            info.find("entry\tSample/SEEN.TXT\n") == string::npos)
            throw runtime_error(dir.path().string() + "\n" + info);
#ifdef __ANDROID__
        if (!ready) throw runtime_error(info);
        ocha::test::FrameSession session(host);
        session.open(dir.path().string());
        auto frame = session.frame();
        if (frame.find("[\"open_player\",\"Sample/SEEN.TXT\",\"reallive\"]") == string::npos)
            throw runtime_error("Missing RealLive launch " + frame);
        ofstream(dir.path() / "launch.txt") << "Sample/SEEN.TXT";
#else
        if (ready) throw runtime_error("Missing Android VM should prevent startup");
#endif
        ++valid;
    }
    cout << "RealLive " << valid << " scenarios, " << invalid << " rejected inputs\n";
    return valid == 70 && invalid == 6 ? 0 : 1;
} catch (const exception &e) {
    cerr << e.what() << endl;
    return 1;
}

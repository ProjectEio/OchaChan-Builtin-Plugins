// Startup regression over an unmodified public Xuse trial's scene directory.
// Uses the original effects, omits music to verify an exact missing-resource notice.
#include "frame_json.hpp"
#include "trial_display.hpp"
#include "runtime/inputs.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cassert>

using namespace std;
namespace fs = std::filesystem;
#include "fixture_bytes.hpp"
#include "xuse_fixture.hpp"

int main(int argc, char **argv) {
    assert(argc == 4);
    string plugin = argv[1], folder = argv[2];
    fs::path input = argv[3], root = folder;
    auto dest = root / "data/Game/HD/CDFiles";
    fs::create_directories(dest);
    ofstream index(root / "index.tsv", ios::binary | ios::trunc);
    unsigned count = 0;
    for (auto &f : fs::directory_iterator(input)) {
        auto name = f.path().filename();
        if (!f.is_regular_file() || name.extension() != ".cd")
            continue;
        fs::copy_file(f.path(), dest / name, fs::copy_options::overwrite_existing);
        index << f.file_size() << "\tGame/HD/CDFiles/" << name.string() << "\n";
        ++count;
    }
    auto effects = input.parent_path() / "k0000";
    fs::copy_file(effects, dest.parent_path() / "k0000", fs::copy_options::overwrite_existing);
    index << fs::file_size(effects) << "\tGame/HD/k0000\n";
    index.close();
    assert(index && count == 128);
    ofstream(root / "title.txt") << "Xuse CD";
    ocha::Engine host("", &plugin);
    auto info = host.analyze(folder, false);
    if (info.find("engine_id\txuse\n") == string::npos ||
        info.find("playable\tno\n") == string::npos || info.find("CD 1+16") == string::npos ||
        info.find("bm2") == string::npos) {
        cerr << "expected a missing bank at the original cross-scene target" << endl;
        abort();
    }

    // Exercise the full reader and renderer separately with authored branches.
    folder += "-controls";
    root = folder;
    fs::create_directories(root / "data/HD/scenario");
    ofstream files(root / "index.tsv", ios::binary | ios::trunc);
    auto add = [&](const string &key, const string &data) {
        ofstream out(root / "data/HD" / key, ios::binary | ios::trunc);
        out << data;
        files << data.size() << "\tHD/" << key << "\n";
    };
    add("scenario/0000", xfixture::intro());
    add("scenario/0001", xfixture::episode(true));
    add("mask0000", xfixture::mask(0));
    add("bg0000.003", xfixture::plates(false, 0));
    add("bg_m0000", xfixture::plates(true, 0));
    files.close();
    ofstream(root / "title.txt") << "Transition regression";
    info = host.analyze(folder, false);
    assert(info.find("playable\tyes\n") != string::npos);
    TrialDisplay display(host);
    display.open(folder);
    display.muteReader();
    display.attach(true);
    unsigned frames = 0;
    auto tick = [&](float dt) {
        auto out = display.frame(dt);
        ++frames;
        display.consume();
        for (auto msg : {"失败", "无法", "无效", "暂不支持", "中断"})
            if (out.find(msg) != out.npos) {
                cerr << "error at frame " << frames << endl;
                abort();
            }
        return out;
    };
    auto key = [&](const char *name) {
        host.dispatchInput(name, OCHA_PHASE_UP, 0, 0, OCHA_DEV_KEY);
        return tick(0);
    };
    auto menu = [](const string &s) {
        return s.find("\"id\":150,") != string::npos && s.find("\"id\":151,") != string::npos;
    };
    key("Enter");
    for (int i = 0; i < 11; ++i)
        tick(.1f);
    assert(tick(0).find("\"texts\":[[") != string::npos);
    auto before = key("Enter");
    assert(menu(before));
    key("F5");
    assert(!menu(key("Enter")));
    auto restore = key("F9");
    assert(menu(restore));
    key("ArrowDown");
    auto after = key("Enter");
    assert(menu(after) && before != after);
    key("F5");
    key("ArrowDown");
    assert(!menu(key("Enter")));
    assert(menu(key("F9")));
    assert(key("Enter").find("Canal") != string::npos);
    assert(menu(key("F9")));
    key("ArrowDown");
    key("Enter");
    for (int i = 0; i < 16; ++i)
        tick(.05f);
    assert(tick(.05f).find("Shore") != string::npos);
    assert(menu(key("F9")));
    display.detach();
    OchaEvent e{};
    e.type = OCHA_STOP;
    host.dispatch(e);
    cout << "PASS original scenes=" << count
         << " missing_bgm_declined=1 test_menus=2 restores=4 branches=4 frames=" << frames << endl;
}

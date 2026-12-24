#pragma once
#include "frame_json.hpp"
#include "kscript_fixture.hpp"
namespace native_scenarios {
static void playKscript(ocha::Engine &host, const fs::path &root) {
    using namespace ks_fixture;
    for (int i = 0; i < 39; i++) {
        Game game(host, root / to_string(i));
        auto sn = sample(i), picture = kgp(i != 1), map = mask();
        if (i == 27)
            picture.pop_back();
        if (i == 28)
            picture.replace(20 + 24 + 4, 4, le32(4));
        if (i == 29)
            picture.replace(28, 4, le32(5));
        if (i == 30)
            map.pop_back();
        if (i == 31)
            map.replace(12, 4, le32(0));
        if (i == 32)
            map.replace(20, map.size() - 20, string(map.size() - 20, 10));
        Files files = {{i == 33 ? "other.snr" : "script.snr", sn}};
        if (i == 34)
            files.push_back({"Script.SNR", sn});
        if (i == 35)
            files.push_back({"../b.kgp", picture});
        if (i == 36)
            files.push_back({"sound.ogg", ""});
        if (i == 2) {
            files.push_back({"room.kgp", picture});
            files.push_back({"pick.ksl", map});
        } else {
            if (i != 37)
                game.add("image.kpc", kpc({{"ROOM.KGP", picture}}));
            if (i != 38)
                game.add("data.kpc", kpc({{"pick.ksl", map}}));
        }
        game.add("SCRIPT.KPC", kpc(files));
        game.check("kscript", i < 3);
        if (i >= 3)
            continue;
        game.expect("Enter", "Welcome");
        game.key("Enter");
        game.key("F5");
        if (i == 1) {
            auto tap = [&](float x, float y) {
                OchaEvent input{};
                input.device = OCHA_DEV_POINTER;
                input.x = x;
                input.y = y;
                input.type = OCHA_DOWN;
                input.phase = OCHA_PHASE_DOWN;
                host.dispatch(input);
                input.type = OCHA_TOUCH;
                input.phase = OCHA_PHASE_UP;
                host.dispatch(input);
                return game.frame(.1f);
            };
            auto miss = tap(645, 418);
            assert(miss.find("Sea") == string::npos);
            assert(tap(500, 418).find("Sea") != string::npos);
        } else {
            game.key("ArrowDown");
            game.expect("Enter", "Sea");
        }
        game.key("Enter");
        game.expect("Enter", "Finish");
        game.key("F9");
        game.expect("Enter", "Garden");
        game.key("F5");
        game.key("Enter");
        game.expect("Enter", "Finish");
        game.expect("Enter", "剧本已结束");
        game.expect("F9", "Garden");
        game.stop();
    }
    cout << "PASS KScript bytecode, comparisons, KSLM hit testing, direct expressions and replay"
         << endl;
}
} // namespace native_scenarios

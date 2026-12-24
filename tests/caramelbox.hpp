#pragma once
#include "caramelbox_fixture.hpp"
namespace native_scenarios {
static void playCaramelBox(ocha::Engine &host, const fs::path &root) {
    for (int i = 0; i < 49; i++) {
        Game game(host, root / to_string(i));
        auto files = caramel_fixture::sample(i);
        bool old = i == 1 || i == 2 || i == 47 || i == 48;
        auto data = old ? caramel_fixture::arc3(files)
                        : caramel_fixture::arc4(files, i >= 41 && i <= 44 ? i - 40 : 0);
        if (i == 45)
            data.resize(data.size() - 33);
        if (i == 46)
            data.replace(28, 4, little(~0u));
        if (i == 47)
            data.resize(data.size() - 33);
        if (i == 48)
            data.replace(8, 4, caramel_fixture::big(~0u));
        game.add(i == 2 ? "trial.ar3" : i == 3 ? "Trial.DAT" : "story.bin", data);
        game.check("caramelbox", i < 4);
        if (i >= 4)
            continue;
        game.expect("Enter", "Arrival");
        game.expect("Enter", "Forest");
        game.key("F5");
        game.key("ArrowDown");
        game.expect("Enter", "View");
        game.expect("Enter", "Finish");
        game.expect("F9", "Hill");
        game.expect("Enter", "Trees");
        game.expect("Enter", "Signs");
        game.expect("Enter", "Finish");
        game.expect("Enter", "剧本已结束");
        game.stop();
    }
    cout
        << "PASS Caramel BOX ARC4 and arc3, SCB calls, flags, choices, replay and invalid resources"
        << endl;
}
} // namespace native_scenarios

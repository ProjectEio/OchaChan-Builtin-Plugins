#pragma once
#include "frame_json.hpp"
#include "gxp_fixture.hpp"
namespace native_scenarios {
namespace mwb_fixture {
#include "giga_fixture.hpp"
static string mwb(int bad) {
    auto token = [](int type, unsigned n) { return char(type) + be(n); };
    auto str = [&](const string &s) { return token(0x1a, unsigned(s.size())) + s + char(0); };
    auto list = [&](unsigned n) { return token(0x20, n); };
    auto def = [&](string s, unsigned id) {
        return str(s) + token(5, id) + token(5, ~0u) + token(5, 1);
    };
    auto command = [&](unsigned id, string s) {
        return token(0x15, 5) + token(6, 1) + char(7) + be(0) + be(id) + str(s);
    };
    auto arg = [&](int flags, int attr) { return token(0x15, flags) + token(6, attr); };
    auto page = [&](string s) { return list(1) + arg(4, 8) + str(s) + '!'; };
    string empty = list(0) + '!';
    string intro = list(2) + arg(0, 35) + command(910, "text") + '!';
    string end = list(2) + arg(0, 35) + command(911, "endtext") + '!';
    string raw = empty + empty + list(2) + def("text", 910) +
                 def(bad == 1 ? "go" : "endtext", 911) + '!' + list(bad == 2 ? 2 : 1) +
                 str("story.txt") + empty + empty + list(7);
    raw += bad == 3 ? page("outside") : intro;
    raw += page("River") + page(bad == 4 ? "\xed\xa0\x80" : "Breeze") + end;
    raw += list(5) + arg(0, 35) + command(bad == 5 ? 2000 : 910, bad == 6 ? "wrong" : "text") +
           arg(0, 40) + arg(4, bad == 7 ? 2 : 5) + str("Mira") + arg(0, 41) + '!';
    raw += page("Home") + (bad == 8 ? intro : end) + "!!";
    if (bad == 9)
        raw += "trailing";
    if (bad == 10)
        raw[4] = char(255);
    auto data = storedZlib(raw);
    if (bad == 11)
        data.back() ^= 1;
    string h = "ZMOA";
    h.resize(16);
    return h + little(bad == 12 ? 1 : 100) + little(unsigned(raw.size())) +
           little(unsigned(data.size()) + (bad == 13)) + data;
}
static string gxp(const string &script, bool invalid) {
    auto pack = gxp_fixture::bundle({{u"bincode\\moacode.mwb", script}});
    if (invalid) pack[48 + 24] = 1; // File starts one byte beyond its declared range.
    return pack;
}
} // namespace mwb_fixture
static void playGiga(ocha::Engine &host, const fs::path &root) {
    using namespace mwb_fixture;
    for (int i = 0; i < 5; ++i) {
        Game game(host, root / ("events-" + to_string(i)));
        game.add("moacode.mwb", Moa{}.events(i));
        game.check("giga", i == 0);
        if (!i) {
            game.expect("Enter", "New skill");
            game.expect("Enter", "Enter?");
            game.key("F5");
            game.expect("Enter", "Go in");
            game.expect("F9", "Enter?");
            game.key("ArrowDown");
            game.expect("Enter", "Leave");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    for (int i = 0; i <= 25; ++i) {
        Game game(host, root / ("flow-" + to_string(i)));
        auto input = Moa{}.flow(i);
        if (i % 2)
            game.add("bincode.gxp", gxp(input, false));
        else
            game.add("bincode/moacode.mwb", input);
        bool ok = i == 0 || i == 24 || i == 25;
        game.check("giga", ok);
        if (ok) {
            game.expect("Enter", "Harbour");
            game.key("F5");
            if (i == 24)
                game.expect("Enter", "Detour");
            game.expect("Enter", "Right");
            game.expect("F9", "Harbour");
            if (i == 24)
                game.expect("Enter", "Detour");
            game.expect("Enter", "Left");
            game.key("F5");
            game.expect("Enter", "Hill");
            game.expect("F9", "Right");
            game.key("ArrowDown");
            game.expect("Enter", "Sea");
            game.key("F5");
            game.expect("Enter", "剧本已结束");
            game.expect("F9", "Sea");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    for (int i = 0; i < 15; ++i) {
        Game game(host, root / ("packed-" + to_string(i)));
        auto script = Moa{}.flow(0, true);
        vector<pair<u16string, string>> media{
            {u"bg/朝.bmp", bitmap(true)},     {u"body/coat.bmp", bitmap(false)},
            {u"body/eyes.bmp", bitmap(true)}, {u"music/intro.wav", wave()},
            {u"voice/hello.wav", wave()},     {u"se/bell.wav", wave()}};
        if (i >= 2 && i <= 7)
            media.erase(media.begin() + i - 2);
        if (i == 8)
            media.emplace_back(u"alt/eyes.bmp", bitmap(false));
        if (i == 9)
            media[0].second = "BM";
        if (i == 10)
            media[3].second = "RIFF";
        if (i == 11)
            media[0].first[3] = 0xd800;
        if (i == 12)
            media.emplace_back(u"../file.bmp", bitmap(true));
        if (i == 1)
            game.add("bincode/moacode.mwb", script);
        else
            game.add("bincode.gxp", gxp(script, false));
        if (i == 13)
            media.emplace_back(u"moacode.mwb", script);
        game.add("data.gxp", gxp_fixture::bundle(media, i == 14));
        game.check("giga", i < 2);
        if (i < 2) {
            game.expect("Enter", "Harbour");
            game.key("F5");
            game.expect("Enter", "Lights");
            game.expect("F9", "Harbour");
            game.expect("Enter", "Lights");
            game.key("Enter");
            for (int frame = 0; frame < 6; ++frame)
                game.frame(.1f);
            game.expect("Enter", "Hill");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    for (int i = 0; i < 17; ++i) {
        Game game(host, root / to_string(i));
        auto data = mwb(i >= 2 && i <= 14 ? i - 1 : 0);
        if (i == 1 || i == 15)
            game.add("bincode.gxp", gxp(data, i == 15));
        else {
            if (i == 16)
                data.resize(29);
            game.add("bincode/moacode.mwb", data);
        }
        game.check("giga", i < 2);
        if (i < 2) {
            game.expect("Enter", "River");
            game.key("F5");
            game.expect("Enter", "Breeze");
            game.expect("F9", "River");
            game.expect("Enter", "Breeze");
            game.expect("Enter", "Mira");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
}
} // namespace native_scenarios

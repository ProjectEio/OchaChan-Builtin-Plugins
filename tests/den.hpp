#pragma once
#include "pixel_png.hpp"
namespace native_scenarios {
namespace den_fixture {
using Files = vector<pair<string, string>>;
inline string archive(const Files &files, int version, bool zip, int damage = 0) {
    unsigned fixed = version == 1 ? 24 : 52, head = version == 1 ? 24 : 48;
    unsigned count = unsigned(files.size());
    unsigned base = head;
    for (auto &[k, data] : files)
        base += fixed + unsigned(k.size() + 1);
    unsigned mask = version == 1 || !zip ? 0 : 0x9d331122;
    string table, body;
    for (auto &[name, data] : files) {
        string row(fixed, 0);
        auto put = [&](int p, unsigned n) { row.replace(p, 4, little(n ^ mask)); };
        auto member = zip ? storedZlib(data) : data;
        put(0, fixed + unsigned(name.size() + 1));
        put(4, (version == 1 ? base : 0) + (damage == 1 ? 0 : unsigned(body.size())));
        put(8, unsigned(member.size()));
        put(12, unsigned(data.size()) + (damage == 2 ? 1 : 0));
        row[fixed - 4] = damage == 3 ? 2 : zip;
        table += row + name + char(0);
        body += member;
    }
    string header = version == 1 ? "DAF1" : "DAF2";
    header.resize(head);
    if (version == 1) {
        header.replace(4, 4, little(head));
        header.replace(8, 4, little(count));
        header.replace(16, 4, little(base));
    } else {
        if (zip)
            table.resize(count * 0x124, 0);
        if (damage == 4)
            table.back() = 1;
        auto directory = zip ? storedZlib(table) : table;
        header.replace(8, 4, little(count ^ mask));
        header.replace(16, 4, little(unsigned(directory.size()) ^ mask));
        header.replace(20, 4, little(unsigned(table.size()) ^ mask));
        header.replace(24, 4, little(zip));
        header.replace(28, 4, little((head + unsigned(table.size())) ^ mask));
        for (int j = 0; j < 4; ++j)
            header[32 + 5 * j] = char(mask >> (24 - 8 * j));
        table = directory;
    }
    return header + table + body;
}
inline string story() {
    return R"(<jump boot>
<label main>
<TextSpeed 0>
<Load 50 bg0010000>
<SELoad 8 se0000001><SEPlay 8 1>
<Name Ana>
Arrival<PW>
<SnapShot 5>
<Load 50 95000001>
<Erase 5 1 60>
<Wait 20+10>
<MenuStart>
<MenuAdd 4 Forest>
<MenuAdd 9 Sea>
<MenuEnd>
<if [002]==9><Jump blue><endif>
<Name>
Trees<PW>
<Jump finish>
<label blue>
<Load 30 s01000001>
<Scroll 30 320 0><EyeBlink 30>
<Rotate 30 0 1 0 180>
<Scale 30 1000 1000 60>
<Name Ana>
Waves<PW>
<label finish>
<SEStop 8>
<LayerReset 30>
<Calc 12 7>
<if [12]!=1>
<Name>
Home<PW>
<endif>
<Exit>
<label boot>
<Jump main>
)";
}
} // namespace den_fixture
static void playDen(ocha::Engine &host, const fs::path &root) {
    using namespace den_fixture;
    auto red = pixel_fixture::solid(12, 12, 255, 0, 0);
    auto blue = pixel_fixture::solid(12, 12, 0, 0, 255);
    for (int i = 0; i < 46; ++i) {
        Game g(host, root / to_string(i));
        int version = i == 1 ? 1 : 2;
        bool zip = i != 2;
        string body = story();
        auto replace = [&](const string &a, const string &b) {
            auto where = body.find(a);
            assert(where != body.npos);
            body.replace(where, a.size(), b);
        };
        Files adv = {{"bg\\BG0010000.PNG", red}, {"event/blue.png", blue}};
        Files tables = {{"imagelist.txt", "95000001 adv/event/blue.png ; lookup\n"},
                        {"soundlist.txt", "0000001 SE/chime.wav\n"},
                        {"offsetlist.txt", "#data \"0100XXX1\" 0, 470\n"}};
        Files actors = {
            {"01/S01000001.png", red},
            {"01/S01000001.txt", "#filename S01000001.png\n#std 0,0,12,12\n#offset 6,12\n"}};
        switch (i) {
        case 4:
            body = "<Exit>";
            break;
        case 5:
            body = "A<PW>";
            break;
        case 6:
            body = "<label loop><jump loop>";
            break;
        case 7:
            replace("<Jump main>", "<Jump nowhere>");
            break;
        case 8:
            replace("<Jump main>", "<label main>");
            break;
        case 9:
            replace("<Wait 20+10>", "<Wait 10/0>");
            break;
        case 10:
            replace("20+10", "20*1000000");
            break;
        case 11:
            replace("20+10", "-1");
            break;
        case 12:
            replace("20+10", "");
            break;
        case 13:
            replace("20+10", "10 10");
            break;
        case 14:
            replace("<Wait", "<unknown");
            break;
        case 15:
            replace("<endif>", "");
            break;
        case 16:
            replace("[002]", "[4096]");
            break;
        case 17:
            replace("9 Sea", "4 Sea");
            break;
        case 18:
            replace("<MenuEnd>", "");
            break;
        case 19:
            replace("se0000001", "se0000002");
            break;
        case 20:
            replace("<SELoad 8 se0000001>", "");
            break;
        case 21:
            replace("SEPlay 8", "SEPlay 19");
            break;
        case 22:
            replace("95000001", "95000009");
            break;
        case 23:
            replace("s01000001", "s01000002");
            break;
        case 24:
            replace("Waves", "<Voice -1 01010000>Waves");
            break;
        case 25:
            actors[1].second = "#STD 0,0,90,90";
            break;
        case 26:
            actors[0].second.pop_back();
            break;
        case 27:
            adv[0].first = "../x";
            break;
        case 28:
            adv[0].first = "absolute:/a";
            break;
        case 29:
            adv.push_back(adv[1]);
            break;
        case 30:
            tables[0].second += "95000001 adv/event/blue.png";
            break;
        case 31:
            tables[0].second = "95000001 ../blue.png";
            break;
        case 32:
            replace("<EyeBlink 30>", "<BGMPlay 99>");
            break;
        case 33:
            replace("Waves", "<Effect 30 999>Waves");
            break;
        case 34:
            replace("Waves", "<ThreadWait>Waves");
            break;
        case 35:
            replace("Waves", "<LoadAnimation 50 13 0>Waves");
            break;
        case 36:
            replace("Waves", "<Erase 30 6 10>Waves");
            break;
        case 37:
            replace("Waves", "<Alpha 30 101 1>Waves");
            break;
        case 38:
            replace("Waves", "<MenuEnd>Waves");
            break;
        }
        Files scripts = {{i == 45 ? "readme.txt" : "script001.txt", body}};
        if (i == 3)
            scripts.emplace_back("SCRIPT002.txt", "<TextSpeed 0>Second<PW><Exit>");
        auto data = archive(scripts, version, zip);
        if (i == 43)
            data.back() ^= 1;
        if (i == 44)
            data.pop_back();
        g.add(i == 1 ? "Game/ScRiPt.DAT" : "Game/script.dat", data);
        g.add("Game/adv.dat", archive(adv, version, zip, i >= 39 && i <= 42 ? i - 38 : 0));
        g.add("Game/STD.dat", archive(actors, version, zip));
        g.add("Game/SYSTEM.DAT", archive(tables, version, zip));
        g.add("Game/SE.dat", archive({{"chime.wav", wave()}}, version, zip));
        g.check("den", i < 4);
        if (i >= 4)
            continue;
        if (i == 3)
            g.expect("Enter", "script002");
        g.expect("Enter", "Arrival");
        g.key("Enter");
        g.expect("Enter", "Forest");
        g.key("F5");
        g.key("ArrowDown");
        g.expect("Enter", "Waves");
        g.expect("Enter", "Home");
        g.expect("F9", "Sea");
        g.expect("Enter", "Trees");
        g.expect("Enter", "Home");
        g.expect("Enter", "剧本已结束");
        g.stop();
    }
    cout << "PASS Den DAF1/DAF2, compressed script, menu, jumps, timers, archive damage and replay"
         << endl;
}
} // namespace native_scenarios

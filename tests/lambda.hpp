#pragma once
#include "frame_json.hpp"
namespace native_scenarios {
namespace cls_fixture {
using Files = vector<pair<string, string>>;
static string pack(const Files &inputs) {
    string out(64 + 64 * inputs.size(), 0);
    out.replace(0, 12, "CLS_FILELINK");
    out.replace(16, 4, little(unsigned(inputs.size())));
    out.replace(24, 4, little(64));
    out.replace(28, 4, little(unsigned(out.size())));
    unsigned pos = 64, id = 1;
    for (auto &[key, data] : inputs) {
        assert(key.size() < 40);
        out.replace(pos, key.size(), key);
        out.replace(pos + 40, 4, little(id++));
        out.replace(pos + 44, 4, little(unsigned(out.size())));
        out.replace(pos + 48, 4, little(unsigned(data.size())));
        out += data;
        pos += 64;
    }
    return out;
}
static string audioDescriptor(const string &path, const string &symbol = "SONG") {
    string out(80, 0);
    out.replace(0, 12, "CLS_FILENAME");
    out.replace(16, 12, little(3) + little(32) + little(80));
    int i = 32;
    for (const auto &v : {path, symbol, string("%F")}) {
        out.replace(i, 8, little(unsigned(out.size())) + little(unsigned(v.size())));
        out += v;
        out.resize((out.size() + 16) & ~size_t(15));
        i += 16;
    }
    out.replace(28, 4, little(unsigned(out.size())));
    return out;
}
static string word(unsigned n) { return little(n).substr(0, 2); }
// Two initialized data sections with no code or entry point. Use unrelated
// image addresses at each build, including a non-ASCII MBT0 name.
static string nameTables(int variant) {
    string out(1536, 0);
    auto put32 = [&](size_t at, unsigned value) { out.replace(at, 4, little(value)); };
    out.replace(0, 2, "MZ");
    put32(60, 64);
    out.replace(64, 2, "PE");
    out.replace(68, 4, word(0x14c) + word(2));
    out.replace(84, 2, word(224));
    out.replace(88, 2, word(0x10b));
    unsigned base = variant == 1 ? 0x50000000u : 0x510000u;
    put32(116, base);
    auto section = [&](size_t pos, const string &name, unsigned start, unsigned raw,
                       unsigned flags) {
        out.replace(pos, name.size(), name);
        put32(pos + 8, 512);
        put32(pos + 12, start);
        put32(pos + 16, 512);
        put32(pos + 20, raw);
        put32(pos + 36, flags);
    };
    section(312, ".rdata", 0x1000, 512, 0x40000040u);
    section(352, ".data", 0x2000, 1024, 0xc0000040u);
    size_t next = 516;
    auto ref = [&](const string &name) {
        auto va = base + 0x1000 + unsigned(next - 512);
        out.replace(next, name.size(), name);
        next += name.size() + 1;
        return va;
    };
    size_t rec = 1044;
    auto pair = [&](const string &id, const string &alias) {
        put32(rec, ref(id));
        put32(rec + 4, ref(alias));
        rec += 8;
    };
    auto end = [&]() {
        put32(rec, base + 0x1000);
        put32(rec + 4, base + 0x1000);
        rec += 8;
    };
    pair("CID_RIVER", "\x82\xa0");
    end();
    pair("BGM_STREAM", "Wave");
    if (variant == 1 || variant == 10)
        pair(variant == 1 ? "BGM_STREAM" : "BGM_OCEAN", "Wave");
    end();
    pair("SEID_DROP", "Wave");
    end();
    switch (variant) {
    case 2:
        out[0] = 'N';
        break;
    case 3:
        put32(60, 0xfffffffeu);
        break;
    case 4:
        put32(352 + 36, 0xe0000040u);
        break;
    case 5:
        put32(312 + 36, 0x60000040u);
        break;
    case 6:
        put32(352 + 20, 516);
        break;
    case 7:
        put32(1048, base + 0x1200);
        break;
    case 8:
        put32(rec - 4, 0);
        break;
    case 9:
        put32(rec - 4, base + 0x1001);
        break;
    case 11:
        out.resize(rec - 8);
        break;
    case 12:
        put32(312 + 12, 0x2000);
        break;
    case 13:
        put32(116, 0xfffffff0u);
        break;
    case 14:
        out.replace(1196, rec - 1044, out.substr(1044, rec - 1044));
        break;
    case 15:
        out[516] = 'X';
        break;
    case 16:
        out[526] = char(0x80);
        break;
    }
    return out;
}
static string picture() {
    // Raw BGR image with distinct corners.
    string out(48 + 512, 0);
    out.replace(0, 11, "CLS_TEXFILE");
    out.replace(16, 24,
                little(1) + little(32) + little(48) + little(572) + little(48) + little(524));
    out.replace(48, 8, little(512) + little(1));
    out.replace(60, 8, little(524) + little(12));
    out.replace(76, 8, little(2) + little(2));
    out[97] = 4;
    out.replace(120, 4, little(512));
    out.replace(136, 4, little(12));
    return out + "\x00\x00\xff\x00\xff\x00\xff\x00\x00\xff\xff\xff"s;
}
static string code() {
    auto w = word;
    return w(0x19) + w(0x1c) + w(0x3e) + w(4) + "BG_NIWA\0"s + w(0x39) + w(0x1b) + w(0x40) + "Jo" +
           w(0x41) + w(6) + "Arrival!" + w(7) + w(0x1a) + w(0x19) + w(8) + little(18) + "Return" +
           w(7) + w(0x1a) + w(5) + w(7) + w(0x1a);
}
static string script(const string &label, const string &raw) {
    string out(512, 0);
    unsigned index = 512 + unsigned(raw.size());
    out.replace(0, 16, "CLS\0"s + little(0x20040801) + little(64) + little(index + 72));
    out.replace(32, 20, little(64) + little(512) + little(256) + little(index) + little(index + 4));
    out += raw + little(0) + little(1) + little(0) + little(1) + string(8, 0) + label;
    out.resize(index + 72, 0);
    return out;
}
static string mbt(const vector<string> &rows) {
    auto n = unsigned(rows.size() + 1), pos = 16 + 4 * n;
    string out = "MBT0"s + little(1) + little(n) + little(pos) + string(4 * n, 0) + little(1) +
                 little(n - 1) + little(pos + 12) + "Intro\0\0\0"s;
    unsigned index = 20;
    for (auto &row : rows) {
        out.replace(index, 4, little(unsigned(out.size())));
        index += 4;
        out += row;
        out.push_back(0);
        while (out.size() % 4)
            out.push_back(0);
    }
    return out;
}
using Blocks = vector<pair<string, vector<string>>>;
static string grouped(const Blocks &groups) {
    unsigned n = 1;
    for (auto &item : groups)
        n += unsigned(item.second.size());
    unsigned record = 16 + 4 * n;
    string out = "MBT0" + little(unsigned(groups.size())) + little(n) + little(record);
    out.resize(record + groups.size() * 12, 0);
    unsigned first = 1;
    for (auto &[name, lines] : groups) {
        out.replace(record, 12,
                    little(first) + little(unsigned(lines.size())) + little(unsigned(out.size())));
        out += name;
        out.push_back(0);
        first += unsigned(lines.size());
        record += 12;
    }
    out.resize((out.size() + 3) & ~size_t(3), 0);
    unsigned index = 20;
    for (auto &item : groups)
        for (auto &line : item.second) {
            out.replace(index, 4, little(unsigned(out.size())));
            index += 4;
            out += line;
            out.push_back(0);
            out.resize((out.size() + 3) & ~size_t(3), 0);
        }
    return out;
}
} // namespace cls_fixture
static void playLambda(ocha::Engine &host, const fs::path &root) {
    using namespace cls_fixture;
    for (int i = 0; i < 23; ++i) {
        Game game(host, root / ("bin" + to_string(i)));
        auto p = picture(), raw = code();
        auto boot = "base.dat\r\nFIX.DAT\r\n"s;
        if (i == 1)
            boot = "BASE.DAT\n";
        if (i == 2)
            boot = "Fix.dat\nbase.dat\n";
        if (i == 3)
            boot += "BASE.DAT\n";
        if (i == 4)
            boot += "Another.dat\n";
        if (i == 5)
            boot += "../dir/item.dat\n";
        if (i == 6)
            boot = "other.dat";
        if (i == 7)
            game.add("other_BOOT.DAT", boot);
        if (i == 8)
            raw.replace(2, 2, word(0x77));
        if (i == 9)
            raw.resize(raw.size() - 4);
        if (i == 10)
            raw.replace(6, 2, word(100));
        if (i == 11)
            raw[15] = 'A';
        if (i == 12)
            raw.erase(raw.rfind(word(0x41)), 2);
        if (i == 13)
            raw.replace(raw.find(little(18)), 4, little(61000));
        if (i == 14)
            p.pop_back();
        if (i == 15)
            p.replace(120, 4, little(513));
        if (i == 16)
            p.replace(76, 4, little(0));
        if (i == 17)
            p[96] = 2;
        if (i == 18)
            p.replace(32, 4, little(50));
        auto source = script(i == 19 ? "OPEN2" : "OPEN1", raw);
        auto items = Files{{"SID_ADV_OPEN1", source}, {"CID_BG_NIWA", "invalid"}};
        if (i == 20)
            items.emplace_back("cid_bg_niwa", p);
        if (i == 21)
            items.emplace_back("other", script("open1", raw));
        auto data = pack(items);
        if (i == 22)
            data.replace(128 + 44, 4, data.substr(64 + 44, 4));
        game.add("Base.dat", data);
        game.add("Fix.dat", pack({{"cid_bg_niwa", p}}));
        game.add("BOOT.DAT", boot);
        game.check("lambda", i == 0);
        if (i)
            continue;
        game.expect("Enter", "Arrival!");
        game.key("F5");
        game.key("Enter");
        game.frame(.2f);
        auto r = game.frame(.1f);
        if (r.find("Return") == string::npos) {
            cerr << r << endl;
            abort();
        }
        game.expect("F9", "Arrival!");
        game.key("Enter");
        game.expect("Enter", "Return");
        game.expect("Enter", "开始游戏");
        game.stop();
    }

    for (int i = 0; i < 21; i++) {
        Game game(host, root / ("msg" + to_string(i)));
        vector<string> rows{"#TYPE_OP",        "#BG:cid_waves", "River",
                            "#VSEL:East:West", "#VSEL_1",       "#EVENT_FLAG_OFF:red",
                            "Sunset",          "#VSEL_0",       "#EVENT_FLAG_ON:red",
                            "Sunrise",         "#VEND",         "#FSEL:red",
                            "#FSEL_ON",        "Day",           "#FSEL_OFF",
                            "Night",           "#FEND",         "#TYPE_OP_END"};
        if (i == 1)
            rows.erase(rows.begin() + 17);
        if (i == 2)
            rows[7] = "#VSEL_1";
        if (i == 3)
            rows[4] = "#VSEL_2";
        if (i == 4)
            rows[7] = "#FSEL_ON";
        if (i == 5)
            rows[6] = "#Unknown:123";
        if (i == 6)
            rows[1] = "#STM:notPresent";
        if (i == 7)
            rows[1] = "#SE:tide";
        if (i == 8)
            rows[6] = "[voice]Test";
        if (i == 9)
            rows[3] = "#VSEL::West";
        if (i == 10)
            rows[5] = "#WAIT:-1";
        if (i == 11)
            rows[0] = "#TYPE_OTHER";
        if (i == 12)
            rows[10] = "#FEND";
        if (i == 13)
            rows[12] = "#FSEL_OFF";
        if (i == 14)
            rows[14] = "#FSEL_BOTH";
        if (i == 15)
            rows[6] = "#TYPE_OP_END";
        if (i == 16)
            rows.push_back("Unused");
        auto data = mbt(rows);
        if (i == 17)
            data[16] = 1;
        if (i == 18)
            data.replace(20, 4, little(20));
        if (i == 19)
            data.replace(24, 4, data.substr(20, 4));
        if (i == 20)
            data.back() = 'x';
        game.add("Message.DAT", pack({{"Text", data}, {"CID_WAVES", picture()}}));
        game.add("test_BOOT.DAT", "MESSAGE.DAT\n");
        game.check("lambda", i == 0);
        if (i)
            continue;
        game.expect("Enter", "River");
        game.expect("Enter", "West");
        game.key("F5");
        game.key("ArrowDown");
        game.expect("Enter", "Sunset");
        game.expect("Enter", "Night");
        game.expect("F9", "East");
        game.expect("Enter", "Sunrise");
        game.key("F5");
        game.expect("Enter", "Day");
        game.expect("Enter", "剧本已结束");
        game.expect("F9", "Sunrise");
        game.expect("Enter", "Day");
        game.stop();
    }
    for (int i = 0; i < 17; ++i) {
        Game game(host, root / ("sound" + to_string(i)));
        auto descriptor = audioDescriptor(i == 1   ? "..\\test.wav"
                                          : i == 2 ? "music/../test.wav"
                                          : i == 3 ? "/music/test.wav"
                                          : i == 4 ? "C:\\test.wav"
                                          : i == 5 ? "music/test.ogg"
                                                   : "music\\test.wav");
        auto pcm = wave();
        if (i == 6)
            descriptor.pop_back();
        if (i == 7)
            descriptor.replace(48, 4, little(80));
        if (i == 8)
            descriptor.replace(36, 4, little(0x7fffffff));
        if (i == 9)
            descriptor.back() = 'x';
        if (i == 10)
            descriptor[descriptor.size() - 16] = '?';
        if (i == 11)
            pcm[34] = 8;
        if (i == 12)
            pcm[32] = 8;
        if (i == 13)
            pcm[40] = 1;
        if (i == 14)
            pcm[4] = 0;
        Files files{{"BGM", descriptor}, {"SE", pcm}, {"graphic", picture()}};
        auto msg = mbt({"#TYPE_OP", "#BG:graphic", "#BGM:BGM", "#SE:SE", "Start", "#SE_OFF",
                        "#BGM_OFF", "Return", "#TYPE_OP_END"});
        files.emplace_back("text", msg);
        files.emplace_back("unreferenced", picture());
        files.emplace_back(i == 16 ? "graphic" : "unreferenced", picture());
        game.add("PACK.DAT", pack(files));
        game.add("BOOT.DAT", "PACK.DAT\n");
        if (i != 15)
            game.add(i == 5 ? "Music/Test.ogg" : "Music/Test.WAV", wave());
        game.check("lambda", i == 0);
        if (!i) {
            game.expect("Enter", "Start");
            game.key("F5");
            game.expect("Enter", "Return");
            game.expect("F9", "Start");
            game.stop();
        }
    }
    for (int i = 0; i < 25; ++i) {
        Game game(host, root / ("catalog" + to_string(i)));
        auto book = mbt({"#TYPE_OP", "#BG:\x82\xa0", "#BGM:Wave", "#SE:Wave", "Morning", "#BGM_OFF",
                         "#SE_OFF", "Noon", "#TYPE_OP_END"});
        auto audio = audioDescriptor("Audio/river.wav", i == 17 ? "BGM_OTHER" : "BGM_STREAM");
        Files files{{"script", book},
                    {"CID_RIVER", picture()},
                    {"music_index", audio},
                    {"SEID_DROP", wave()}};
        if (i == 18)
            files.emplace_back("other", audio);
        if (i == 19)
            files.emplace_back("SEID_DROP", wave());
        if (i == 20)
            files.emplace_back("SEID_DROP", picture());
        if (i == 21)
            files.emplace_back("WAVE", wave());
        if (i == 22)
            files.emplace_back("BGM_STREAM", wave());
        if (i == 23)
            files.emplace_back("SEID_DROP", string(64, '-'));
        game.add("Primary.dat", pack(files));
        game.add("Boot.dat", "Primary.dat\n");
        game.add("Audio/RIVER.wav", wave());
        game.add(i == 24 ? "tools/dictionary.exe" : "Dictionary.EXE", nameTables(i));
        game.check("lambda", i <= 1);
        if (i <= 1) {
            game.expect("Enter", "Morning");
            game.key("F5");
            game.expect("Enter", "Noon");
            game.expect("F9", "Morning");
            game.stop();
        }
    }
    for (int i = 0; i < 14; ++i) {
        Game game(host, root / ("slots" + to_string(i)));
        string layer(624, 0);
        layer.replace(0, 11, "CLS_TEXFILE");
        layer.replace(16, 24,
                      little(1) + little(32) + little(48) + little(624) + little(48) + little(576));
        layer.replace(48, 8, little(512) + little(1));
        layer.replace(60, 4, little(576));
        layer[96] = 1;
        layer[97] = 5;
        for (unsigned p = 0; p < 4; ++p) {
            layer.replace(120 + 4 * p, 4, little(512 + 16 * p));
            layer.replace(136 + 4 * p, 4, little(2));
        }
        auto slot = wave();
        slot.resize(65536, i == 1 ? 0 : 42);
        if (i == 2)
            layer[96] = 0;
        if (i == 3)
            layer[97] = 4;
        if (i == 4)
            layer[120] = 1;
        if (i == 5)
            layer.back() = 1;
        if (i == 6)
            layer[136] = 0;
        if (i == 7)
            layer[76] = 1;
        if (i == 8)
            layer[80] = 1;
        if (i == 9)
            slot.pop_back();
        if (i == 10)
            slot.replace(4, 4, little(0xfffffff8u));
        if (i == 11)
            slot.replace(4, 4, little(36));
        if (i == 12)
            slot.replace(40, 4, little(1234));
        if (i == 13) {
            game.add("Audio/Cue.wav", slot);
            slot = audioDescriptor("Audio/Cue.wav");
        }
        auto story = mbt({"#TYPE_OP", "#BG:Sky", "#STM:Face", "Entry", "#SE:Cue", "#STM:Blank",
                          "#BG:Blank", "Exit", "#TYPE_OP_END"});
        game.add("Scenes.dat", pack({{"Story", story},
                                     {"Sky", picture()},
                                     {"Face", picture()},
                                     {"Cue", slot},
                                     {"Blank", layer}}));
        game.add("Boot.dat", "Scenes.dat\n");
        game.check("lambda", i < 2);
        if (i < 2) {
            game.expect("Enter", "Entry");
            game.expect("Enter", "Exit");
            game.key("F5");
            game.key("Enter");
            game.expect("F9", "Exit");
            game.stop();
        }
    }
    for (int i = 0; i < 19; ++i) {
        Game game(host, root / ("groups" + to_string(i)));
        Blocks a{{"Intro",
                  {"#TYPE_OP", "#BG:Sky", "#MES_ADD:Start", "#CALL:Visit", "Home", "#TYPE_OP_END"}},
                 {"Start", {"Today"}},
                 {"Unused", {"#CALL:Missing"}}};
        Blocks b{{"Start", {"Tomorrow"}},
                 {"Visit",
                  {"#CALL:Start", "#VSEL:Lake:Sea", "#VSEL_0", "#CG1:Boat", "#STZ_OFF", "#JISIN",
                   "Dawn", "#VSEL_1", "Dusk", "#VEND", "#CG1_OFF", "#NEXT_MES:Farewell", ""}}};
        Blocks c{{"Farewell", {"Goodbye"}}};
        auto &script = a[0].second;
        auto &visit = b[1].second;
        if (i == 1)
            script[2] = "#CALL:Start";
        if (i == 2)
            script[2] = "#CALL:Missing";
        if (i == 3)
            script[2] = "#MES_ADD:Intro";
        if (i == 4)
            visit[0] = "#CALL:Intro";
        if (i == 5)
            c.emplace_back("Visit", vector<string>{"No"});
        if (i == 6)
            a.emplace_back("Start", vector<string>{"No"});
        if (i == 7)
            visit.back() = "Unreachable";
        if (i == 8)
            visit[0] = "#CALL";
        if (i == 9)
            visit[0] = "#MES_ADD:";
        if (i == 10)
            visit[0] = "#CALL:Start:Visit";
        if (i == 11)
            visit[3] = "#CG1:Absent";
        if (i == 12)
            visit[5] = "#JISIN:bad";
        if (i == 13)
            visit[10] = "#CG1_OFF:1";
        if (i == 14)
            visit[11] = "#NEXT_MES:Absent";
        if (i == 15)
            c[0].second.clear();
        if (i == 16)
            c[0].second = {"#TYPE_OP", "Another", "#TYPE_OP_END"};
        if (i == 17 || i == 18) {
            script[2] = "#CALL:Layer0";
            for (unsigned n = 0; n < 68; ++n) {
                auto next = "#CALL:Layer" + to_string(n + 1);
                vector<string> calls{next};
                if (i == 18)
                    calls.push_back(next);
                if (n == (i == 17 ? 67u : 20u))
                    calls = {"Last"};
                a.emplace_back("Layer" + to_string(n), calls);
            }
        }
        game.add("Scene.dat", pack({{"Alpha", grouped(a)},
                                    {"Beta", grouped(b)},
                                    {"Other", grouped(c)},
                                    {"Sky", picture()},
                                    {"Boat", picture()}}));
        game.add("BOOT.dat", "scene.dat\n");
        game.check("lambda", i <= 1);
        if (i <= 1) {
            game.expect("Enter", "Today");
            game.expect("Enter", "Tomorrow");
            game.expect("Enter", "Lake");
            game.key("F5");
            game.key("ArrowDown");
            game.expect("Enter", "Dusk");
            game.expect("Enter", "Goodbye");
            game.expect("Enter", "Home");
            game.expect("F9", "Lake");
            game.expect("Enter", "Dawn");
            game.expect("Enter", "Goodbye");
            game.expect("Enter", "Home");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    cout << "PASS Lambda CLS opening, update order, timed waits and MBT0 branch replay" << endl;
}
} // namespace native_scenarios

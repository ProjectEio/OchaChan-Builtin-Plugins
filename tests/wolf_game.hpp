#pragma once
#include <string>
#include <initializer_list>
#include <vector>
#include <utility>
#include <cstdint>

namespace wolf_sample {
using namespace std;
inline string word(int n) {
    string out;
    for (int i = 0; i < 4; ++i)
        out += char(uint32_t(n) >> (8 * i));
    return out;
}
inline string text(string s) { return word(int(s.size()) + 1) + s + char(0); }
inline string packed(const string &raw) {
    // One final literal sequence is a complete LZ4 block.
    string block(1, char(0xf0));
    size_t n = raw.size() - 15;
    while (n >= 255) {
        block += char(255);
        n -= 255;
    }
    block += char(n);
    block += raw;
    return word(int(raw.size())) + word(int(block.size())) + block;
}
inline vector<pair<string, string>> files(bool compressed, bool unknown = false) {
    string settings("\x00W\0\0OL\0FM", 9);
    settings += char(compressed ? 0x55 : 0);
    settings += word(1) + char(16) + word(2) + text("Project") + text("0000-0000");
    settings += word(0) + word(0) + word(18) + string(32, 0) + string("\x40\x01\xf0\0", 4);
    string sys("\0W\0\0OL\0FM\0", 10);
    int version = compressed ? 0xc4 : 0xc1;
    if (compressed)
        sys[6] = 0x55;
    sys += char(version);
    string table = word(8);
    for (int i = 0; i < 8; ++i) {
        table += word(-2) + word(0);
        if (!i)
            table += word(1) + word(2000) + word(2) + text("MapData/Decoy.mps") +
                     text("MapData/Story.mps");
        else if (i == 7)
            table += word(3) + word(1000) + word(1001) + word(1002) + word(1) + word(1) + word(0) +
                     word(0);
        else
            table += word(0) + word(0);
    }
    table += char(version);
    sys += compressed ? packed(table) : table;
    string events;
    int count = 0;
    auto cmd = [&](int id, int depth, initializer_list<int> args,
                   initializer_list<string> strings) {
        events += char(args.size() + 1);
        events += word(id);
        for (auto a : args)
            events += word(a);
        events += char(depth);
        events += char(strings.size());
        for (auto &s : strings)
            events += text(s);
        events += char(0);
        if (compressed)
            events += char(0);
        ++count;
    };
    cmd(150, 0, {0, 1, 0, 1, 1, 1, 255, 0, 0, 100, 0}, {"Picture/Red.bmp"});
    cmd(101, 0, {}, {"Opening"});
    cmd(102, 0, {18}, {"North", "South"});
    cmd(401, 0, {1}, {});
    cmd(121, 1, {2000000, 11, 0, 0}, {});
    cmd(401, 0, {2}, {});
    cmd(121, 1, {2000000, 21, 2, 0x2000}, {});
    cmd(499, 0, {}, {});
    cmd(111, 0, {1, 2000000, 42, 2}, {});
    cmd(401, 0, {1}, {});
    cmd(101, 1, {}, {"South route"});
    cmd(420, 0, {}, {});
    cmd(101, 1, {}, {"North route"});
    cmd(499, 0, {}, {});
    cmd(unknown ? 9999 : 175, 0, {}, {});
    string map = string(10, 0) + string("WOLFM\0", 6) + char(compressed ? 0x55 : 0) + string(3, 0);
    map += word(compressed ? 0x67 : 0x64) + char(0x69);
    string body = text("") + word(0) + word(2) + word(2) + word(1);
    if (compressed)
        body += word(3) + word(3) + word(-1);
    else
        body += string(2 * 2 * 3 * 4, 0);
    body +=
        char(0x6f) + word(12345) + word(0) + text("Intro") + word(0) + word(0) + word(1) + word(0);
    body += char(0x79) + word(0) + text("") + string(4, 0) + char(1) + string(42, 0) + word(0);
    body += word(count) + events + word(3) + string(3, 0) + char(0x7a) + char(0x70) + char(0x66);
    map += compressed ? packed(body) : body;
    return {{"BasicData/Game.dat", settings},
            {"BasicData/SysDatabase.dat", sys},
            {"MapData/Decoy.mps", "Not the entry map"},
            {"MapData/Story.mps", map}};
}
} // namespace wolf_sample

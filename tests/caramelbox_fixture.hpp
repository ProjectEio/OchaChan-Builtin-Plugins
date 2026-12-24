#pragma once
#include "pixel_png.hpp"
namespace native_scenarios::caramel_fixture {
using Files = vector<pair<string, string>>;
static string byte1(unsigned v) { return string(1, char(v)); }
static string word(unsigned v) { return little(v).substr(0, 2); }
static string big(unsigned v) {
    auto s = little(v);
    reverse(s.begin(), s.end());
    return s;
}
static string be3(unsigned v) { return big(v).substr(1); }
static string scb(string code, vector<string> strings = {}, vector<string> vars = {},
                  vector<pair<unsigned, string>> labels = {}) {
    string out = "_bcs" + little(0x85) + little(unsigned(code.size())) + code +
                 little(unsigned(vars.size()));
    for (auto &v : vars)
        out += v + char(0);
    out += little(unsigned(labels.size()));
    for (auto &[addr, label] : labels)
        out += little(1) + little(addr) + label + char(0);
    out += string(16, 0) + little(unsigned(strings.size()));
    string contents;
    for (auto &v : strings) {
        out += little(unsigned(contents.size()));
        contents += v + char(0);
    }
    return out + little(unsigned(contents.size())) + contents;
}
static string tz(string body) {
    unsigned state = 1597;
    auto n = unsigned(body.size());
    auto s = "tZ" + little(n) + "St" + word(n) + word(n) + word(state);
    for (size_t i = 0; i + 1 < body.size(); i += 2) {
        state = state * 0x1465d9 + 4021;
        auto n = (unsigned char)body[i] + 256u * (unsigned char)body[i + 1] + (state >> 16);
        body.replace(i, 2, word(n));
    }
    return s + body;
}
static string arc4(const Files &files, int bad = 0) {
    unsigned count = unsigned(files.size()), alignment = 32;
    string table, names, body, segments;
    auto part = [&](const string &b) {
        auto blocks = unsigned(16 + b.size() + 31) / 32;
        body += big(blocks) + big(unsigned(b.size())) + big(unsigned(b.size())) + big(0) + b;
        body.resize((body.size() + 31) & ~size_t(31));
    };
    for (auto &[key, b] : files) {
        table += be3(unsigned(names.size() / 2)) + byte1(unsigned(key.size()));
        names += key;
        if (names.size() % 2)
            names += char(0);
        if (key == "sea.png") {
            table += byte1(2) + be3(bad == 1 ? 3 : 0);
            segments += be3(unsigned(body.size() / 32));
            part(b.substr(0, 39));
            segments += be3(unsigned(body.size() / 32));
            part(b.substr(39));
        } else {
            table += byte1(1) + be3(bad == 2 ? 0 : unsigned(body.size() / 32));
            part(key.ends_with(".scb") ? tz(b) : b);
        }
    }
    auto data = tz(table + names + segments);
    if (bad == 3)
        data[6] = '!';
    if (bad == 4)
        data[10] ^= 1;
    auto n = unsigned(data.size()), pos = unsigned(table.size()) + 48,
         end = pos + unsigned(names.size());
    auto base = (48 + n + 31) / 32;
    string header = "ARC4" + little(0x10000) + little(n) + little(alignment) + little(count) +
                    little(48) + little(pos - 48) + little(pos) + little(end - pos) + little(end) +
                    little(unsigned(segments.size())) + little(base) + data;
    header.resize(base * 32);
    return header + body;
}
static string arc3(const Files &files) {
    string names, body;
    unsigned dir = 32;
    for (auto &[key, b] : files)
        dir += unsigned(key.size() + 3);
    unsigned base = (dir + 31) / 32;
    for (auto &[key, b] : files) {
        auto dot = key.rfind('.');
        auto name = key.substr(dot + 1) + key.substr(0, dot);
        assert(name.size() <= 15 && key.size() == dot + 4);
        names += byte1(unsigned(name.size())) + name + be3(unsigned(body.size() / 32));
        body += string(8, 0) + big(unsigned(b.size())) + string(20, 0) + b;
        body.resize((body.size() + 31) & ~size_t(31));
    }
    string out = "arc3" + big(1) + big(32) + big(base) + string(8, 0) + big(1) +
                 big(unsigned(names.size())) + names;
    out.resize(32 * base);
    return out + body;
}
static Files sample(int i) {
    auto ref = [](unsigned op, unsigned n) { return byte1(op) + word(n); };
    auto literal = [](int val) { return byte1(2) + word(val); };
    auto variable = [](int index) { return byte1(0) + word(index); };
    auto end = byte1(15);
    string title = ref(17, 0) + end;
    string doc = ref(28, 0) + word(0) + word(0) + ref(76, 1) + word(0) + word(0) + ref(6, 2);
    string menu = byte1(1) + byte1(2);
    auto dest = unsigned(doc.size() + 20);
    auto enable = i == 6 ? variable(5) : literal(i == 7 ? 0 : 1);
    menu += word(3) + enable + little(dest + (i == 8 ? 1 : 0));
    menu += word(4) + enable + little(dest + 19);
    auto set = [&](int n) {
        return byte1(13) + variable(i == 9 ? 2 : 0) + literal(n) + literal(0) + byte1(0);
    };
    string left = set(1) + ref(0, 5) + byte1(4) + little(dest + 33);
    string right = set(0) + ref(0, 6);
    string test = byte1(11) + byte1(1) + variable(0) + byte1(i == 10 ? 99 : 2) + literal(1) +
                  little(dest + 49);
    string code = doc + menu + left + right + test + ref(0, 7) + ref(0, 8) + end;
    if (i == 11)
        code[0] = char(255);
    if (i == 12)
        code.replace(1, 2, word(99));
    if (i == 13)
        code.pop_back();
    if (i == 14)
        code = byte1(4) + little(0) + end;
    if (i == 15)
        code = byte1(8) + end;
    if (i == 16)
        code = byte1(10) + end;
    if (i == 17)
        code = byte1(9) + little(0) + end;
    if (i == 18)
        code = byte1(0) + word(3) + byte1(0x3f) + end;
    if (i == 19)
        code = byte1(20) + end;
    if (i == 20)
        code = byte1(0) + word(3) + ref(0x22, 3) + word(0) + word(0) + word(0) + end;
    if (i == 21)
        code = byte1(1) + byte1(22) + end;
    if (i == 22)
        code = byte1(0x31) + word(128) + word(0) + word(0) + word(0) + ref(0, 5) + end;
    if (i == 23)
        code = byte1(0x33) + word(0) + word(101) + little(1) + ref(0, 5) + end;
    if (i == 24)
        code = byte1(0x3e) + word(0) + word(0) + word(0) + word(0) + ref(0, 5) + end;
    string sub = ref(0, 0) + byte1(i == 25 ? 10 : 8) + end;
    Files files = {{"start.scb", scb(title, {"main"})},
                   {"global.scb", scb(end, {}, {"flag"})},
                   {"main.scb", scb(code, {"sea", "ping", "hello", "Forest", "Hill", "Trees",
                                           "View", "Signs", "Finish"})},
                   {"sub.scb", scb(sub, {"Arrival"}, {}, {{i == 26 ? 1u : 0u, "hello"}})},
                   {"sea.png", pixel_fixture::solid(4, 4, 20, 135, 255)},
                   {"ping.wav", wave()}};
    if (i == 3)
        files[0].first = "START.SCB";
    if (i == 4)
        files[0].first = "other.scb";
    if (i == 5)
        files[2].first = "other.scb";
    if (i == 27)
        files[3].first = "other.scb";
    if (i == 28)
        files[1].first = "other.scb";
    if (i == 29)
        files[4].second.pop_back();
    if (i == 30)
        files[5].second = "RIFF";
    if (i == 31)
        files[0].second[4] = char(0x80);
    if (i == 32)
        files[0].second.pop_back();
    if (i == 33)
        files[2].second.replace(8, 4, little(~0u));
    if (i == 34)
        files[2].second.back() = 'A';
    if (i == 35)
        files.emplace_back("START.SCB", files[0].second);
    if (i == 36)
        files.emplace_back("../bad", "X");
    if (i == 37)
        files.emplace_back("normal.fnt", "FNT2");
    if (i == 38)
        files[4].first = "other.png";
    if (i == 39)
        files.emplace_back("ping.ogg", "OggS");
    if (i == 40)
        files[2].second = "lz" + big(900) + "ze";
    return files;
}
} // namespace native_scenarios::caramel_fixture

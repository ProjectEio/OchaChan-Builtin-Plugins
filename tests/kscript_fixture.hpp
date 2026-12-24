#pragma once
#include "pixel_png.hpp"
#include <cassert>
#include <utility>
#include <vector>
namespace ks_fixture {
using namespace std;
using Files = vector<pair<string, string>>;
inline string le32(unsigned n) { return {char(n), char(n >> 8), char(n >> 16), char(n >> 24)}; }
inline string kpc(const Files &files) {
    auto size = unsigned(32 * files.size());
    string out = "SCRPACK1"s + le32(unsigned(files.size())) + le32(size) + string(16 + size, 0);
    unsigned at = 32;
    for (auto &[name, data] : files) {
        assert(name.size() < 24);
        out.replace(at, name.size(), name);
        out.replace(at + 24, 8, le32(unsigned(out.size())) + le32(unsigned(data.size())));
        at += 32;
        out += data;
    }
    for (unsigned i = 32; i < 32 + size; i++)
        out[i] ^= 0x45;
    return out;
}
inline string kgp(bool animated) {
    auto png = pixel_fixture::solid(64, animated ? 96 : 48, 44, 88, 122);
    auto out = "GRPH"s + le32(19531) + le32(unsigned(png.size())) + le32(animated ? 1 : 0) +
               le32(animated ? 48 : 0);
    if (animated) {
        out += le32(1) + le32(3) + le32(2) + string(12, 0);
        out += le32(3) + le32(1) + le32(0) + string(12, 0);
        out += le32(3) + le32(0) + le32(1) + string(12, 0);
    }
    for (auto &byte : png)
        byte ^= 7;
    return out + png;
}
inline string mask() {
    string data(80 * 60, 0);
    for (auto y : {10, 30})
        for (int row = 0; row < 12; row++)
            for (int x = 10; x < 70; ++x) {
                if (x == 40 && row > 0 && row < 11)
                    continue;
                data[(row + y) * 80 + x] = char(y == 10 ? 1 : 2);
            }
    for (auto &byte : data)
        byte ^= 10;
    return "KSLM"s + le32(0x5a50) + le32(unsigned(data.size())) + le32(80) + le32(60) + data;
}
inline string snr(string code, vector<string> table) {
    string pool, index;
    for (auto &line : table) {
        pool += line;
        pool += char(0);
        index += le32(unsigned(pool.size()));
    }
    return le32(unsigned(code.size())) + code + le32(unsigned(table.size())) + index + pool;
}
inline string op(unsigned id, initializer_list<string> expr = {}) {
    string out{char(id), char(expr.size())};
    for (auto &item : expr)
        out += item;
    return out;
}
inline string value(int n) {
    auto word = le32(unsigned(n));
    return n >= -128 && n < 128 ? "\1\x11"s + word[0] : "\1\x21"s + word.substr(0, 2);
}
inline string text(unsigned index) { return "\1\2"s + le32(index); }
inline string addr(unsigned at) { return "\1\6"s + le32(at); }
inline string sample(int test) {
    auto num = value;
    auto blank = text(0);
    auto say = [&](int line) { return op(23, {num(255), blank, text(line)}) + op(24); };
    string code = op(25, {num(1), num(3)}) + op(27, {num(1), num(0), text(1)}) +
                  op(29, {num(1), num(0)}) + op(31, {num(1), num(0), num(400), num(300)}) +
                  op(58, {num(1)}) + say(2);
    code += op(48, {text(3)}) + op(49, {num(1), num(2), num(2), num(255), num(255)}) +
            op(49, {num(2), num(1), num(1), num(255), num(255)}) + op(50, {num(1)}) + op(51);
    string comparison = "\3\3"s + op(10, {num(0)}) + "\4\x0a"s + num(1).substr(1);
    if (test == 3)
        comparison[2] = char(127);
    if (test == 4)
        comparison[7] = char(24);
    if (test == 5)
        comparison[0] = char(2);
    code += op(0, {comparison, addr(0)});
    auto target = code.size() - 4;
    code += say(4) + op(1, {addr(0)});
    auto finish = code.size() - 4;
    code.replace(target, 4, le32(test == 6 ? 999999 : unsigned(code.size()) + (test == 7)));
    if (test == 8)
        code += op(27, {num(1), num(0), text(7)});
    if (test == 9)
        code += op(0, {num(0), addr(unsigned(code.size()))});
    if (test == 10)
        code += op(3, {num(1), addr(0)}) + op(4, {addr(unsigned(code.size()))});
    if (test == 11)
        code += op(8);
    if (test == 12)
        code += op(7, {"\1\7\3xyz"s});
    if (test == 13)
        code += op(57, {num(-1)});
    if (test == 14)
        code += op(32, {num(2), num(5), num(1)});
    if (test == 15)
        code += op(33, {num(1), num(0), num(0), num(257), num(10)});
    if (test == 16)
        code += op(18, {text(8), num(0)});
    if (test == 17)
        code += op(27, {num(0), num(0), text(120)});
    if (test == 18)
        code += op(102);
    if (test == 19)
        code += op(57);
    if (test == 20)
        code += op(48, {text(7)});
    code += say(5);
    code.replace(finish, 4, le32(unsigned(code.size())));
    code +=
        op(47) + op(33, {num(1), num(0), num(255), num(0), num(350)}) + op(13) + say(6) + op(52);
    if (test == 21)
        code.pop_back();
    if (test == 22)
        code = op(52);
    auto b = snr(code, {"00000000", "Room", "Welcome", "pick", "Garden", "Sea", "Finish", "Missing",
                        "Click"});
    if (test == 23)
        b.replace(0, 4, le32(999999));
    if (test == 24)
        b.back() = 'a';
    if (test == 25)
        b.replace(8 + code.size(), 4, le32(42));
    if (test == 26)
        b.resize(b.size() - 4);
    return b;
}
} // namespace ks_fixture

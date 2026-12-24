#pragma once
#include <string>
#include <utility>
#include <vector>

namespace gxp_fixture {
using std::pair;
using std::string;
using std::u16string;
using std::vector;
using namespace std::string_literals;

inline string bundle(const vector<pair<u16string, string>> &items, bool protectedIndex = false) {
    auto little = [](unsigned n) {
        return string{char(n), char(n >> 8), char(n >> 16), char(n >> 24)};
    };
    string table, body;
    for (auto &[name, bytes] : items) {
        auto n = unsigned(name.size());
        table += little(34 + 2 * n) + little(unsigned(bytes.size())) + little(0) + little(n) +
                 string(8, 0) + little(unsigned(body.size())) + little(0);
        for (auto c : name)
            table += little(c).substr(0, 2);
        table += string(2, 0);
        body += bytes;
    }
    return "GXP\0"s + little(100) + little(0x10203040) + little(1) + little(0) +
           little(protectedIndex) + little(unsigned(items.size())) +
           little(unsigned(table.size())) + little(unsigned(body.size())) + little(0) +
           little(48 + unsigned(table.size())) + little(0) + table + body;
}
} // namespace gxp_fixture

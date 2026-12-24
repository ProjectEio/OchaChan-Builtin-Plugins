#pragma once
#include <string>
#include <cstdint>

namespace live_sample {
using namespace std;
inline string word(int n) {
    string result;
    for (int i = 0; i < 4; ++i)
        result += char(uint32_t(n) >> (8 * i));
    return result;
}
inline string s(const string &input) { return word(int(input.size())) + input; }
inline string header(int commands) {
    return word(117) + char(1) + word(64) + word(22) + string(64 * 22, 0) + word(commands);
}
inline string op(int id, int line) { return char(id) + string(6, 0) + word(line); }
inline string yes() { return word(1) + char(1) + s("____arg") + word(1) + char(3) + char(1); }
inline string page(const string &text, int line) {
    auto event = char(6) + word(0) + s("\1CREATECG\r\nbackground\r\n$008000\r\nNORMAL");
    string body = "TpWord105" + word(0) + word(0) + word(0) + word(int(text.size() + 1)) + event;
    for (char c : text)
        body += char(1) + word(0) + word(0) + word(30) + c + char(0) + word(0);
    return op(20, line) + s(body) + string(16, 0);
}
inline string entry() {
    return header(4) + op(5, 0) + s("Scenes\\Intro.lsb") + word(2) + s("") + yes() + word(0) +
           page("Back at entry", 1) + op(6, 2) + yes() + page("Wrong", 3);
}
inline string intro() {
    return header(5) + page("Skipped", 0) + op(6, 1) + yes() + op(3, 2) + s("start") +
           page("Live chapter", 3) + op(6, 4) + yes();
}
} // namespace live_sample

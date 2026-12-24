#pragma once
// Hand-built, one-function ISM units. The trailer is the outer script's
// startup CALL, separate from the function body and its return value.
namespace ism_fixture {
static string num(unsigned v) { return char(0x30) + little(v); }
static string ins(int k, unsigned v) { return char(k) + little(v); }
static string literal(string s) {
    for (char &c : s)
        c = char(~c);
    return string{char(0x33), char(s.size())} + s;
}
static string cmd(int k) { return string{char(k), char(5)}; }
static string values(initializer_list<int> args) {
    string s;
    for (auto n : args)
        s += num(n);
    return s;
}
static string nameRecord(string s) { return string(1, char(s.size())) + s + char(0); }
static string unit(string body, bool boot, string provides = {}, string requiresName = {},
                   unsigned args = 0) {
    string desc = little(0) + little(2) + little(args);
    auto table = [&](string s, bool exported) {
        if (s.empty())
            return string(12, 0);
        return little(1) + little(1) + little(0) + (exported ? desc : "") + nameRecord(s);
    };
    string header = desc + table(provides, true) + table(requiresName, false);
    string code = ins(0x24, unsigned(5 + body.size())) + body;
    if (boot)
        code += ins(0x23, 0) + char(5) + num(0) + cmd(0x2f);
    return "ISM SCRIPT\0\0"s + little(unsigned(32 + header.size() + code.size())) +
           little(unsigned(32 + header.size())) + little(6) + little(1) + little(1) + header + code;
}
static string bundle(vector<pair<string, string>> items) {
    string h = "ISM ARCHIVED"s + little(65536 + unsigned(items.size()));
    unsigned offset = unsigned(16 + items.size() * 64);
    string data;
    for (auto &[name, bytes] : items) {
        name.resize(48);
        h += name + little(0) + little(offset) + little(unsigned(bytes.size())) + little(0);
        data += bytes;
        offset += unsigned(bytes.size());
    }
    return h + data;
}
static string tile(unsigned w, unsigned h, unsigned value) {
    auto n = w * h * 4;
    auto s = "BM" + little(54 + n) + little(0) + little(54) + little(40) + little(w) + little(h) +
             little(0x200001) + little(0) + little(n);
    s.resize(54);
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++)
            s += little(value + ((x / 8 + y / 8) % 2 == 0 ? 0x121212 : 0));
    return s;
}
static string picture(int slot, string name) {
    return num(slot) + literal(name) + values({0, 0, -1, 7}) + cmd(0xd0);
}
static string message(string s) { return literal(s) + num(0) + cmd(0xb0); }
static string waitMs(int n) { return num(n) + cmd(0xa0); }
static string validIf(string check, string yes, string no) {
    return check + ins(0x21, unsigned(10 + yes.size())) + yes + ins(0x20, unsigned(5 + no.size())) +
           no;
}
static string start(int defect = 0) {
    string code = values({0, 0, 320, 240}) + cmd(0x8c);
    code += literal("Lib.ism") + num(0) + cmd(0x2e);
    code += ins(0x3a, 0) + num(12) + ins(0x23, 0x80000000) + cmd(0x10);
    code += validIf(ins(0x38, 0) + num(19) + char(0x16), "", cmd(0x05));
    code += literal("Lib.ism") + num(1) + cmd(0x2e);
    code += picture(28, "bg");
    code += picture(37, "sheet.bmp");
    code += values({2, 320, 240}) + cmd(0x8d);
    code += values({2, 16, 22, 37, 2, 2, 60, 30, 1}) + cmd(0x91);
    code += values({2, 220, 152, 0, 500}) + cmd(0xd2);
    code += values({2, 82}) + cmd(0x83);
    code += literal("click") + values({4, 0}) + cmd(0xe0);
    code += values({-1, -1, -1, -1}) + cmd(0x86);
    code += values({128, 0, 250, 0, 0, 0, 0, 0}) + cmd(0x88);
    string child = waitMs(180) + ins(0x3a, 2) + num(1) + cmd(0x10) + num(0) + char(0x25);
    code +=
        ins(0x3a, 1) + char(0x28) + ins(0x21, 10) + ins(0x20, unsigned(5 + child.size())) + child;
    code += message("Landing") + waitMs(500) + num(128) + cmd(0x89) + num(4) + cmd(0xe1);
    code += validIf(ins(0x38, 2), message("Choose a side"), cmd(0x05));
    string poll = waitMs(0) + num(16) + char(0xc1);
    code += poll + ins(0x21, 0u - unsigned(poll.size()));
    code += validIf(num(1) + char(0xc1) + num(160) + char(0x18), message("West"), message("East"));
    code += waitMs(320) + num(0) + char(0x25);
    if (defect == 1)
        code = picture(0, "absent") + code;
    if (defect == 2)
        code = values({0, 0, 8192, 8192}) + cmd(0x8c) + code;
    if (defect == 3)
        code = values({0, 0, 0, 77, 0, 0, 160, 30, 1}) + cmd(0x91) + code;
    if (defect == 4)
        code = values({0, 13, 3, 0, 0, 0, 0, 0}) + cmd(0x88) + code;
    if (defect == 5)
        code = picture(2, "bad\0name"s) + code;
    if (defect == 6)
        code = waitMs(-1) + code;
    if (defect == 7)
        code = values({5, 120}) + cmd(0x83) + code;
    if (defect == 8)
        code = literal("none") + values({2, 1}) + cmd(0xe0) + code;
    if (defect == 9)
        code = ins(0x3a, 6) + cmd(0x28) + code;
    if (defect == 10)
        code = ins(0x23, 0x80000000) + char(5) + code;
    if (defect == 11)
        code = values({0, 0, 0, 0, 0}) + cmd(0xd2) + ins(0x20, 0) + code;
    if (defect == 12)
        code = picture(7, "bad.bmp") + code;
    if (defect == 13)
        code = literal("Lib.ism") + num(1) + cmd(0x2e) + code;
    if (defect == 14)
        code = num(0) + char(0x25);
    return unit(code, true, {}, defect == 15 ? "Missing%1" : "Plus%1");
}
static inline string data(int defect = 0) {
    string fn = ins(0x38, 0x80000000) + num(7) + char(0x11) + char(0x25);
    vector<pair<string, string>> items = {
        {"Lib.ism", unit(fn, false, "Plus%1", {}, defect == 16 ? 2 : 1)},
        {"bg.bmp", tile(320, 240, 0x234862)},
        {"sheet.bmp", tile(64, 32, 0xd54c3d)},
        {"click.wav", wave()}};
    if (defect == 12)
        items.emplace_back("bad.bmp", "invalid");
    if (defect == 17)
        items.emplace_back("Second.ism", start());
    if (defect == 18)
        items.emplace_back("BG.bmp", tile(2, 2, 0));
    if (defect == 19)
        items.emplace_back("bg.png", "invalid");
    if (defect == 20)
        items.erase(items.begin());
    return bundle(std::move(items));
}
} // namespace ism_fixture

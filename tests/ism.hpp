#pragma once
#include <bit>
namespace native_scenarios {
#include "ism_fixture.hpp"
static void playIsm(ocha::Engine &host, const fs::path &root) {
    auto push = [](unsigned n) { return char(0x30) + little(n); };
    auto literal = [](string raw, bool wide = false) {
        for (char &c : raw)
            c = char(~c);
        return char(0x33) +
               (wide ? char(255) + little(unsigned(raw.size())) : string(1, char(raw.size()))) +
               raw;
    };
    auto show = [&](string v) { return literal(v) + char(0x80); };
    auto module = [&](string body, string pool = "") {
        auto code = char(0x24) + little(unsigned(body.size() + 5)) + body;
        return "ISM SCRIPT\0\0"s + little(unsigned(68 + code.size() + pool.size())) + little(68) +
               little(1) + little(1) + little(1) + string(36, 0) + code + pool;
    };
    auto pack = [](const string &script, bool large = false) {
        auto name = "SYSTEM.ISM"s;
        name.resize(large ? 48 : 12);
        auto head = "ISM ARCHIVED"s + little(large ? 0x10001 : 1) + name + little(0) +
                    little(large ? 80 : 48) + little(unsigned(script.size()));
        head.resize(large ? 80 : 48);
        return head + script;
    };
    // Build the same program with different initial data so changing a
    // variable changes the page. The branch is relative to its own opcode.
    for (int i = 0; i < 17; i++) {
        Game game(host, root / to_string(i));
        string code = push(0) + push(i == 1 ? 1 : 2) + push(3) + char(0x13) + char(0x10) + char(5);
        code += literal("First ") + literal("page", true) + char(0x11) + char(0xb0) + char(0xd0);
        code += char(0x38) + little(0) + push(6) + char(0x16);
        string yes = show("Equal"), no = show("Different");
        auto jump = code.size();
        code += char(0x21) + little(unsigned(10 + yes.size())) + yes + char(0x20) +
                little(unsigned(5 + no.size())) + no;
        auto ref = code.size();
        code += char(0x45) + little(unsigned(ref + 12)) + char(0x80) + char(0x2f);
        if (i == 3)
            code[jump + 1] = 2;
        if (i == 4)
            code[ref + 1] = 1;
        if (i == 5)
            code[0] = char(5);
        if (i == 6)
            code[0] = char(0xee);
        if (i == 7)
            code = show("Page") + char(0x20) + little(0);
        if (i == 8)
            code = show("Page") + push(7) + push(0) + char(0x14) + char(0x2f);
        if (i == 9)
            code = literal("not displayed") + char(0x2f);
        if (i == 10)
            code.pop_back();
        if (i == 11)
            code[1] = char(2);
        auto script = module(code, literal("Last page", true));
        if (i == 12)
            script[16] = char(100);
        if (i == 13)
            script.pop_back();
        if (i == 14)
            script[28] = char(0);
        if (i == 15)
            script[69] = char(0xff);
        if (i == 16)
            game.add("other.isa", pack(script));
        if (i == 0)
            game.add("SYSTEM.ISM", script);
        else
            game.add("data.isa", pack(script, i == 2));
        game.check("ism", i < 3);
        if (i < 3) {
            game.expect("Enter", "First page");
            game.expect("Enter", i == 1 ? "Different" : "Equal");
            game.key("F5");
            game.expect("Enter", "Last page");
            game.expect("F9", i == 1 ? "Different" : "Equal");
            game.expect("Enter", "Last page");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    // Mixed comparisons must produce an integer that JZ can consume.
    {
        Game game(host, root / "compare");
        auto real = [](double value) {
            auto bits = bit_cast<uint64_t>(value);
            return char(0x32) + little(unsigned(bits)) + little(unsigned(bits >> 32));
        };
        struct Check {
            string expression;
            bool expected;
        };
        const Check checks[] = {
            {push(0x7fffffff) + real(2147483647.0) + char(0x16), true},
            {real(-1.5) + push(0xffffffff) + char(0x17), false},
            {push(0x80000000) + real(-2147483647.5) + char(0x18), true},
            {push(0) + real(-0.0) + char(0x19), false},
            {real(0.5) + real(0.5) + char(0x1a), true},
            {push(1) + push(0) + char(0x1b), false},
        };
        const auto yes = show("True"), no = show("False");
        string code;
        for (const auto &check : checks)
            code += check.expression + char(0x21) + little(unsigned(10 + yes.size())) + yes +
                    char(0x20) + little(unsigned(5 + no.size())) + no;
        game.add("SYSTEM.ISM", module(code + char(0x2f)));
        game.check("ism", true);
        for (const auto &check : checks)
            game.expect("Enter", check.expected ? "True" : "False");
        game.stop();
    }
    // SWITCH is relative to the instruction. The second JMP (0x24) skips
    // the default arm and must execute even when there is a single block.
    for (int i = 0; i < 11; ++i) {
        Game game(host, root / ("switch" + to_string(i)));
        bool dense = i == 0 || i == 2 || i == 4;
        auto hit = show("Matched");
        auto miss = show("Default");
        string arm = hit + char(0x24) + little(unsigned(5 + miss.size())) + miss;
        auto first = show("Select") + push(i == 2 || i == 3 ? 7 : 12);
        auto last = show("Finished") + char(0x2f);
        unsigned def = unsigned(14 + hit.size());
        unsigned tableAt = unsigned(5 + first.size() + 9 + arm.size() + last.size());
        auto body = first + char(0xf) + little(i == 6 ? 4 : tableAt) + little(i == 7 ? 65535 : 2) +
                    arm + last;
        string table = little(i == 8  ? 42
                              : dense ? 0xff000000
                                      : 0xfe000000) +
                       little(i == 9 ? 1 : def);
        table += dense ? little(11) + little(def) + little(i == 4 ? 10 : 9)
                       : little(12) + little(i == 5 ? 8 : 9);
        if (i == 10)
            table.pop_back();
        game.add("SYSTEM.ISM", module(body, table));
        game.check("ism", i < 4);
        if (i < 4) {
            game.expect("Enter", "Select");
            game.key("F5");
            game.expect("Enter", i < 2 ? "Matched" : "Default");
            game.expect("F9", "Select");
            game.expect("Enter", i < 2 ? "Matched" : "Default");
            game.expect("Enter", "Finished");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    for (int i = 0; i <= 20; ++i) {
        Game game(host, root / ("units" + to_string(i)));
        game.add("Entry.ism", ism_fixture::start(i));
        game.add("Art.isa", ism_fixture::data(i));
        game.check("ism", !i);
        if (!i) {
            game.expect("Enter", "Landing");
            game.key("F5");
            game.expect("F9", "Landing");
            game.stop();
        }
    }
}
} // namespace native_scenarios

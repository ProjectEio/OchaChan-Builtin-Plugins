#pragma once
static string be(unsigned n) {
    string out = little(n);
    reverse(out.begin(), out.end());
    return out;
}

struct Moa {
    using Row = vector<string>;
    struct File {
        string name;
        vector<string> labels, rows;
    };
    vector<File> files;
    vector<string> globals, vars, builtins;
    int bad = 0;
    static string t(unsigned type, unsigned value) { return char(type) + be(value); }
    static string str(const string &s) { return t(26, unsigned(s.size())) + s + char(0); }
    static string list(const Row &rows) {
        string out = t(32, unsigned(rows.size()));
        for (auto &item : rows)
            out += item;
        return out + '!';
    }
    static string typed(unsigned k, unsigned flags) { return t(21, flags) + t(6, k); }
    static string punct(unsigned k) { return typed(k, 0); }
    static string scalar(unsigned k, long long v) {
        return typed(k, 1) + char(7) + be(unsigned(uint64_t(v) >> 32)) + be(unsigned(v));
    }
    static string num(long long v) { return v ? scalar(3, v) : punct(3); }
    static string word(unsigned k, const string &s) { return typed(k, 4) + str(s); }
    static string text(string s) { return word(5, s); }
    static string ref(string s) { return typed(5, 5) + char(7) + string(8, char(255)) + str(s); }
    static string var(string s = "score") { return word(0x90009, s); }
    static string jump(unsigned k, unsigned address, unsigned condition = ~0u,
                       unsigned token = ~0u) {
        string head = typed(k, k == 36 ? 3 : 2);
        if (k == 36)
            head += char(7) + be(0) + be(3);
        for (auto n : {address, 0u, condition, token, 0u, ~0u, 0u, ~0u})
            head += t(5, n);
        return head;
    }
    static string invoke(unsigned id, string name) {
        return typed(1, 5) + char(7) + be(0) + be(id) + str(name);
    }
    void function(unsigned id, string fn, unsigned peer = ~0u, unsigned type = 1) {
        builtins.push_back(str(fn) + t(5, id) + t(5, peer) + t(5, type));
    }
    void file(string name) { files.push_back({name, {}, {}}); }
    unsigned position() const { return unsigned(files.back().rows.size()); }
    void raw(Row words) { files.back().rows.push_back(list(words)); }
    void label(string name, bool corrupt = false) {
        bool local = name.starts_with("@");
        auto &records = local ? files.back().labels : globals;
        records.push_back(str(name) + t(5, position() + int(corrupt)) + t(5, 0) +
                          str(files.back().name) + t(5, local ? 1 : 5));
        raw({word(local ? 0x10007 : 0x50007, name)});
    }
    void call(unsigned id, string fn, Row args = {}) {
        Row words = {punct(14), invoke(id, fn)};
        if (!args.empty()) {
            words.push_back(punct(40));
            for (unsigned i = 0; i < args.size(); ++i) {
                if (i)
                    words.push_back(punct(35));
                if (!args[i].empty())
                    words.push_back(args[i]);
            }
            words.push_back(punct(41));
        }
        raw(std::move(words));
    }
    void say(const string &value) {
        call(910, "text");
        raw({word(8, value)});
        call(911, "endtext");
    }
    void declarations() {
        function(910, "msg.img");
        function(910, "text", 911, 2);
        function(911, "endtext", bad == 18 ? 920 : 910, 3);
        function(64, "go");
        function(65, "goif");
        function(66, "gosub");
        function(67, "gosubif");
        function(68, "return");
        function(70, "exit");
        function(2000, "sel");
        function(2001, "sel.go");
        function(1100, "bg");
        function(1020, "stand", 1021, 2);
        function(1021, "endstand", 1020, 3);
        function(1017, "sp.act_move");
        function(1016, "sp.clearall");
        function(1500, "bgm");
        function(1522, "se_1");
        function(2101, "wa.time");
        function(1310, "flash");
        function(1320, "shake");
        function(901, "dlg");
        function(822, "getdialogresult");
        function(1030, "fc");
        function(1031, "fc.sync");
        function(825, "setgamedatatitle");
        function(10000, "extra");
        function(1200, "ev");
        function(1530, "vo");
        vars.push_back(str("score") + t(5, ~0u) + t(5, 9) + t(6, 254) + str("lib.txt") + t(5, 0));
    }
    string compile() {
        Row blocks;
        for (auto &unit : files)
            blocks.push_back(str(unit.name) + list(unit.labels) + list({}) + list(unit.rows));
        string raw = list(globals) + list(vars) + list(builtins) + t(32, unsigned(blocks.size()));
        for (auto &s : blocks)
            raw += s;
        raw += '!';
        raw += str(bad == 11 ? "END_BAD" : "END_MARKER");
        auto z = storedZlib(raw);
        return "ZMOA" + string(12, 0) + little(100) + little(unsigned(raw.size())) +
               little(unsigned(z.size())) + z;
    }

    string events(int variant) {
        declarations();
        function(21021, "egs_setstageobjectstate");
        function(21032, "egs_getstageobjectstate");
        function(21020, "egs_setstageobjectvisible");
        function(21031, "egs_getstageobjectvisible");
        function(21070, "egs_showinstantmessage");
        function(20008, "egs_addmember");
        function(20009, "egs_changememberskill");
        file("lib.txt");
        label("MAIN");
        call(20008, "egs_addmember", {text("Root"), num(variant == 1 ? 0 : 5), num(1)});
        call(20009, "egs_changememberskill", {text(variant == 2 ? "None" : "Root"), text("Water")});
        if (variant != 3)
            call(21021, "egs_setstageobjectstate", {text("door"), num(7)});
        call(21020, "egs_setstageobjectvisible", {text("door"), num(variant == 4 ? 2 : 1)});
        call(21070, "egs_showinstantmessage", {text("New skill")});
        raw({punct(14), invoke(65, "goif"), punct(40), invoke(21031, "egs_getstageobjectvisible"),
             punct(40), text("door"), punct(41), punct(63),
             invoke(21032, "egs_getstageobjectstate"), punct(40), text("door"), punct(41),
             punct(42), num(7), punct(35), ref("@ask"), punct(41)});
        call(10000, "extra");
        label("@ask");
        call(901, "dlg", {text("Enter?"), num(3)});
        raw({punct(14), invoke(65, "goif"), punct(40), invoke(822, "getdialogresult"), punct(40),
             punct(41), punct(42), num(1), punct(35), ref("@yes"), punct(41)});
        say("Leave");
        call(70, "exit");
        label("@yes");
        say("Go in");
        call(70, "exit");
        return compile();
    }
    string flow(int variant, bool media = false) {
        bad = variant;
        declarations();
        file("lib.txt");
        label("PREP", bad == 1);
        raw({punct(14), var(bad == 14 ? "unknown" : "score"), punct(69), num(2), punct(48), num(3),
             punct(bad == 13 ? 52 : 51), num(bad == 13 ? 0 : 4)});
        if (bad == 15)
            call(66, "gosub", {ref("PREP")});
        call(64, "go", {ref("@resume")});
        say("Skipped");
        label("@resume");
        if (media) {
            call(1100, "bg", {text("朝"), num(0)});
            call(1500, "bgm", {text("intro")});
            call(1020, "stand", {text("A"), num(-150), num(0), {}, num(0)});
            raw({text("coat")});
            raw({text("eyes")});
            call(1021, "endstand");
            call(1030, "fc", {text("A"), text("coat"), text("eyes")});
            call(1031, "fc.sync", {num(1)});
            call(910, "text", {text("A"), text("hello")});
            raw({word(8, "Harbour")});
            raw({word(8, "Lights")});
            call(911, "endtext");
            call(1017, "sp.act_move", {text("A"), num(150), num(0), num(500), num(1)});
            call(1522, "se_1", {text("bell")});
            call(1320, "shake", {num(250), num(5), num(10)});
            call(1310, "flash", {num(100), num(100), num(0x803050)});
            call(2101, "wa.time", {num(500)});
            call(1016, "sp.clearall", {num(0)});
            call(1500, "bgm", {{}, num(80)});
        } else
            say("Harbour");
        call(bad == 7 ? 10000 : 68, bad == 7 ? "extra" : "return");
        file("start.txt");
        label(bad == 10 ? "BEGIN" : "MAIN");
        call(66, "gosub", {ref(bad == 2 ? "none" : "PREP")});
        auto pos = position();
        raw({jump(27, pos + 1, pos, 2), punct(40), var(), punct(42), num(variant == 24 ? 99 : 14),
             punct(41)});
        raw({jump(36, pos + (bad == 3 ? 4 : 3), 0)});
        raw({punct(14), var(), punct(70), num(1)});
        raw({scalar(37, 3)});
        raw({jump(28, pos + 5)});
        auto brace = jump(36, pos + 7, 0);
        brace[18] = 4;
        raw({brace});
        raw({punct(14), var(), punct(69), num(0)});
        raw({scalar(37, 4)});
        raw({punct(14), invoke(65, "goif"), punct(40), var(), punct(42), num(15), punct(35),
             ref("@resume"), punct(41)});
        say("Detour");
        label("@resume");
        call(825, "setgamedatatitle", {text("Crossing")});
        if (bad != 4)
            call(2001, "sel.go", {ref("@one"), ref(bad == 5 ? "@unknown" : "TWO")});
        call(2000, "sel", bad == 6 ? Row{text("Left")} : Row{text("Left"), text("Right")});
        label("@one");
        say("Hill");
        call(70, "exit");
        file("east.txt");
        label("TWO");
        if (bad == 8)
            call(10000, "extra");
        if (bad == 9)
            call(64, "go", {ref("TWO")});
        if (bad == 12)
            call(68, "return");
        if (bad == 16)
            call(1100, "bg", {text("missing")});
        if (bad == 17)
            raw({punct(14), var(), punct(69), num(INT64_MAX), punct(48), num(1)});
        if (bad == 19)
            raw({punct(14), var(), punct(69), num(0), punct(53), num(0)});
        if (bad == 20)
            raw({punct(14), var(), punct(69), num(1), punct(60), num(64)});
        if (bad == 21)
            raw({punct(14), var(), punct(69), num(1), punct(52), num(0)});
        if (bad == 22)
            raw({punct(14), var(), punct(69), num(INT64_MIN), punct(52), num(-1)});
        if (bad == 23)
            call(65, "goif", {num(1), ref("@one")});
        if (bad == 25)
            raw({punct(14), var(), punct(69), num(1), punct(64), num(8), punct(52), num(0)});
        say("Sea");
        call(70, "exit");
        return compile();
    }
};

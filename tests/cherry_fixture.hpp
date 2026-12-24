#pragma once
struct Gs3 {
    vector<string> actions, strings;
    vector<pair<string, unsigned>> labels;
    static string words(initializer_list<unsigned> values) {
        string out;
        for (auto i : values)
            out += little(i);
        return out;
    }
    static string arg(unsigned type, unsigned value, unsigned op = 0x100) {
        unsigned reg = type == 0x10004 || type == 0x10008 || type == 0x10010;
        return words({1, type, value, op, 0, 0, reg, reg, 0});
    }
    static string integer(unsigned n) { return arg(0x10001, n); }
    unsigned word(string s) {
        strings.push_back(s);
        return unsigned(strings.size() - 1);
    }
    string str(string s) { return arg(0x20002, word(s)); }
    string label(string s) { return arg(0x200020, word(s)); }
    void mark(string s) { labels.emplace_back(s, unsigned(actions.size())); }
    void op(unsigned tag, string args = {}, unsigned flags = 0) {
        auto n = unsigned(actions.size());
        actions.push_back(words({flags | (tag << 16), unsigned(24 + args.size()), n + 1, n, 0, 0}) +
                          args);
    }
    void say(string line, string voice = {}) {
        auto text = word(line);
        auto track = voice.empty() ? ~0u : word(voice);
        op(0x20, words({text, track}));
    }
    void end() { op(0, {}, 3); }
    string build(int bad = 0) const {
        string meta, code, table, chars, links, targets;
        vector<unsigned> offsets;
        for (auto &cmd : actions) {
            offsets.push_back(unsigned(code.size()));
            meta += words({offsets.back(), 0, 0, 0});
            code += cmd;
        }
        for (auto &s : strings) {
            table += words({unsigned(chars.size()), 0, unsigned(s.size() + 1), 0});
            chars += s + char(0);
        }
        for (auto &[name, id] : labels) {
            links += words({unsigned(targets.size()), offsets.at(id) + unsigned(bad == 1), 0, 0});
            targets += name + char(0);
        }
        string h = "SCW for GsWin3";
        h.resize(16);
        h += words({3u << 24, 0, 0, 1, unsigned(actions.size()), unsigned(strings.size()),
                    unsigned(labels.size()), unsigned(code.size()), unsigned(chars.size()),
                    unsigned(targets.size())});
        h.resize(256);
        if (bad == 2)
            meta[16]++;
        if (bad == 3)
            chars.back() = 1;
        if (bad == 4)
            table[8]++;
        if (bad == 5)
            code[12] = 1;
        return h + meta + table + links + code + chars + targets;
    }
    static string start(int bad) {
        Gs3 p;
        p.op(0x41, p.str("pre"));
        p.op(0x50, words({1, 0, bad == 6 ? 4u : 3u, 0, 0, 0, 1}) + arg(0x10004, 12) +
                       arg(0x10001, 3, 0x2500) + words({1, 0}));
        p.say("Open", "voice.wav");
        p.op(0x51, words({3, 0, 5, 0, 0, 0}));
        p.say("Closed");
        p.op(0x53);
        p.op(0x49);
        p.option("Climb", "a");
        p.option("Swim", bad == 7 ? "absent" : "b");
        p.op(0x4a);
        p.mark("a");
        p.say("Summit");
        p.op(0x43, p.label("done"));
        p.mark("b");
        p.say("Pier", bad == 8 ? "other.wav" : "");
        p.mark("done");
        p.op(0x40, p.str("next"));
        p.end();
        return p.build(bad);
    }
    void option(string caption, string branch) {
        auto text = str(caption);
        op(0x4b, text + label(branch) + little(~0u));
    }
    static string prepare(int bad) {
        Gs3 p;
        p.op(0x16, arg(0x10004, 12) + little(0x1300) + integer(bad == 10 ? 0 : 3));
        p.op(0x42);
        p.end();
        return p.build();
    }
    static string grid(bool bad) {
        Gs3 p;
        p.op(0x70, integer(0));
        p.op(0x73, p.str("button.bmp"));
        for (unsigned n = 0; n < 2; ++n) {
            string args;
            for (unsigned v : {2u, 100 + n * 200, 100u, 1u, 1u, 0u, 0u, unsigned(bad), 0u})
                args += integer(v);
            p.op(0x75, args + p.label(n ? "r" : "l") + little(~0u));
        }
        p.op(0x71);
        p.op(0x72, integer(14));
        p.mark("l");
        p.say("Red");
        p.op(0x42);
        p.mark("r");
        p.say("Blue");
        p.end();
        return p.build();
    }
};

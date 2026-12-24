#pragma once
namespace native_scenarios {
namespace hgo_fixture {
static string op(unsigned n) { return {char(n >> 8), char(n)}; }
static string number(int n) {
    uint64_t v = 0xfe0200 + (n < 0 ? -2ll * n - 1 : 2ll * n);
    string out;
    for (int i = 0; i < 4; ++i) {
        out += char(v % 255);
        v /= 255;
    }
    return out;
}
static string constant(int n) { return op(0x0101) + op(0x0110) + number(n) + op(0x0102); }
static string line(string text) { return op(0x0301) + text + char(0) + op(0x0302); }
static string page() { return op(0x0303) + char(0x11) + op(0x0303) + char(0x12) + op(0x0302); }
static string name(string s, size_t n) {
    s.resize(n);
    return s;
}
static string script(int bad = 0, bool voice = false) {
    string menu = op(0x0480) + number(bad == 1 ? 7 : 6);
    for (int i = 0; i < 2; i++) {
        auto label = i ? "West" : "East";
        auto header = op(0x0481) + label + char(0) + constant(bad == 2 ? 0 : 1);
        auto body = constant(i) + op(0x0420);
        int next = int(menu.size() + header.size() + 4 + body.size());
        if (bad == 3 && i)
            --next;
        if (bad == 4 && !i)
            next = 6;
        if (bad == 5 && i)
            body[1] = char(0xff);
        menu += header + number(next) + body;
    }
    menu += op(0x0482);
    auto ending = op(0x0420);
    string start = line("Wind") + line("Sea");
    if (voice)
        start += op(0x1305) + "voice.wav" + char(0);
    start += page() + op(0x0410) +
             (bad == 6   ? "$missing"
              : bad == 7 ? "$main"
                         : "$select") +
             char(0);
    auto yes = line("Cliff") + page(), no = line("Beach") + page();
    int label = int(menu.size() + start.size() + 6 + yes.size() + 6);
    start += op(0x04fd) + number(label + (bad == 8 ? 1 : 0)) + yes + op(0x04ff) +
             number(bad == 9 ? int(menu.size()) : label + int(no.size())) + no;
    start += line("Home") + page() + ending;
    string data = little(2) + name("$select", 28) + little(2) + little(0) +
                  name(bad == 10   ? "$select"
                       : bad == 11 ? "$other"
                                   : "$main",
                       28) +
                  little(1) + little(bad == 12 ? 0 : unsigned(menu.size())) + menu + start;
    if (bad == 13)
        data.pop_back();
    if (bad == 14)
        data[data.size() - 6] = char(0x11);
    if (bad == 15)
        data[0] = char(0xff);
    return data;
}
static string pack(const string &s, bool legacy) {
    if (legacy)
        return "\x02\x00"s + "START   HGO" + char(0) + little(34) + string(12, 0) +
               little(unsigned(s.size() + 34)) + s;
    return "ADPACK32"s + little(0) + little(2) + name("START.HGO", 28) + little(80) +
           string(28, 0) + little(unsigned(s.size() + 80)) + s;
}
// 4 blue-grey pixels, a length-2 copy run followed by an unchanged prediction.
static string edt() {
    return ".TRUE\x8d\x5d\x8c\xcb\0"s + little(256) + little(0x10004) + little(~0u) + little(0) +
           little(2) + little(3) + "\xfd\x0c\x07\x0b\x13";
}
static string ed8() {
    return ".8Bit\x8d\x5d\x8c\xcb\0"s + little(256) + little(0x10002) + little(2) + little(2) +
           "\0\0\0\x16\x20\x30\x80\0"s;
}
static string withMedia() {
    auto ref = [](unsigned tag, const char *s) { return op(tag) + s + char(0); };
    return little(1) + name("$main", 28) + little(1) + little(0) + ref(0x201d, "sky") +
           ref(0x130b, "song") + ref(0x201f, "face") + line("Ada\x81\x75Hello\x81\x76") +
           ref(0x1305, "one.wav") + page() + op(0x130c) + ref(0x1308, "bell") + line("Arrival") +
           page() + op(0x0420);
}
// Same assignment -> function return -> variable load -> case-chain layout
// as the scene selector calls in A98SYS, with independent text and targets.
static string dispatch(int variant) {
    auto original = script();
    auto mainOffset = unsigned(static_cast<unsigned char>(original[72]));
    auto header = original.substr(0, 76 + mainOffset);
    string bind = op(0x0101) + op(0x0120) + "_answer" + char(0);
    string get = variant == 6 ? op(0x0101) + op(0x0120) + "_missing" + char(0) : bind;
    string invoke = op(0x0101) + op(0x0130) + "$select" + char(0) + op(0x01f1) + op(0x0102);
    string body = bind + invoke + op(0x0210) + op(0x0102) + get + op(0x0102);
    string a = line("North") + page(), b = line("South") + page();
    int head = int(mainOffset + body.size()) + 12;
    int second = head + 10 + int(a.size()) + 6;
    int end = second + 10 + int(b.size());
    int exit = end + 2;
    body += op(0x04e0) + number(head + (variant == 2)) + op(0x04ff) + number(exit);
    body += op(0x04e1) + number(0) + number(variant == 3 ? head : second) + a + op(0x04ff) +
            number(exit);
    body += op(0x04e1) +
            number(variant == 4   ? 0
                   : variant == 1 ? 2
                                  : 1) +
            number(variant == 5 ? exit : end) + b + op(0x04e3) + line("Station") + page() +
            op(0x0420);
    return header + body;
}
static string ref(unsigned tag, string key) { return op(tag) + key + char(0); }
static string var(string key) { return ref(0x120, key); }
static string expression(string body) { return op(0x101) + body + op(0x102); }
static string literal(int n) { return op(0x110) + number(n); }
static string module(string body) {
    return little(1) + name("$main", 28) + little(1) + little(0) + body;
}
static string route(int bad) {
    auto prologue = expression(var("_arg") + var("@@para00") + op(0x210));
    auto settings = op(0x484) + constant(0);
    int target = int(2 + prologue.size() + 6 + settings.size());
    string code = prologue + op(0x480) + number(target + (bad == 2)) + settings;
    for (int n = 0; n < 3; ++n) {
        auto condition = n == 1 ? expression(var("_arg") + literal(40) + op(0x1c7))
                                : expression(var("_arg") + literal(40) + op(0x1cc));
        auto item = ref(0x481, n == 0 ? "Pine" : n == 1 ? "Locked" : "Lake") + condition;
        string body = expression(var("_arg") + literal(n) + op(0x1c3)) + op(0x420);
        code += item + number(int(2 + code.size() + item.size() + 4 + body.size())) + body;
    }
    code += op(0x482);
    return little(2) + name("$main", 28) + little(1) + little(0) + name("$route", 28) + little(2) +
           little(2) + op(0x420) + code;
}
static string startup(int bad) {
    auto lead = line("Prelude");
    auto wait = op(0x1304) + constant(10000);
    auto clear = op(0x303) + char(0x12) + op(0x302);
    auto timeout = clear + line("Timeout") + page();
    string body = lead + op(0x111e) +
                  number(int(lead.size() + 6 + wait.size() + timeout.size()) + (bad == 3)) + wait +
                  timeout + op(0x111e) + number(-1) + clear;
    auto math = expression(literal(6) + literal(bad == 4 ? 0 : 7) + op(bad == 4 ? 0x1c1 : 0x1c0));
    auto select = expression(ref(0x130, "$route") + op(0x1f0) + math + op(0x1f1));
    body += expression(var("_answer") + select + op(0x210));
    body += expression(var("_answer") + literal(42) + op(0x1c9));
    auto yes = line("Forest") + page(), no = line("Shore") + page();
    auto pos = int(body.size() + 6 + yes.size() + 6);
    body += op(0x4fd) + number(pos) + yes + op(0x4ff) + number(pos + int(no.size())) + no;
    body += ref(0x1103, "extra") + op(0x1f0) + expression(var("_answer")) + op(0x1f1);
    body += ref(0x1101, "last") + op(0x1f1) + op(0x420);
    return module(body);
}
static string extra(int bad) {
    string arg = var("@@para00");
    return module(expression(var("@path") + arg + op(0x210)) +
                  expression(var("@path") + literal(1) + op(0x211)) +
                  expression(var("@path") + literal(bad == 5 ? 0 : 1) + op(0x1c1)) + op(0x420));
}
static string finalUnit(int bad) {
    auto prefix = expression(var("@path") + literal(43) + op(0x1c9));
    auto yes = line("Fir") + page() + op(0x420);
    auto end = line("Water") + page() + op(0x420);
    return module(prefix + op(0x4fd) + number(int(prefix.size() + 6 + yes.size())) + yes +
                  (bad == 6 ? expression(var("_missing")) : "") + end);
}
} // namespace hgo_fixture
static void playActiveSoft(ocha::Engine &host, const fs::path &root) {
    using namespace hgo_fixture;
    for (int i = 0; i < 9; ++i) {
        Game game(host, root / ("modules" + to_string(i)));
        game.add("START.HGO", startup(i));
        game.add("INIT.HGO", module(ref(0x1105, "lib") + op(0x1f1) + op(0x420)));
        if (i != 1)
            game.add("LIB.HGO", route(i));
        if (i != 7)
            game.add("extra.hgo", extra(i));
        if (i != 8)
            game.add("last.hgo", finalUnit(i));
        game.check("activesoft", i == 0);
        if (!i) {
            game.expect("Enter", "Prelude");
            game.expect("Enter", "Pine");
            game.key("F5");
            game.expect("Enter", "Forest");
            game.expect("Enter", "Fir");
            game.expect("F9", "Lake");
            game.key("ArrowDown");
            game.expect("Enter", "Shore");
            game.key("F5");
            game.expect("Enter", "Water");
            game.expect("F9", "Shore");
            game.expect("Enter", "Water");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    for (int i = 0; i < 25; ++i) {
        Game game(host, root / to_string(i));
        bool voiced = i == 3 || i == 19 || i == 20;
        auto data = script(i >= 4 && i <= 18 ? i - 3 : 0, voiced);
        if (i == 1 || i == 2 || i == 21 || i == 22 || i == 23) {
            bool legacy = i != 2;
            auto archive = pack(data, legacy);
            if (i == 21)
                archive.pop_back();
            if (i == 22)
                archive[14] = char(33);
            if (i == 23)
                game.add("other.pak", pack(data, false));
            game.add(legacy ? "A98SYS.PAK" : "scene.pak", archive);
        } else {
            if (i == 24)
                game.add("another.pak", pack(data, false));
            game.add("START.HGO", data);
        }
        if (i == 3 || i == 20)
            game.add("VOICE.WAV", i == 3 ? wave() : "RIFF");
        game.check("activesoft", i < 4);
        if (i < 4) {
            game.expect("Enter", "Wind");
            game.expect("Enter", "East");
            game.key("F5");
            game.expect("Enter", "Beach");
            game.expect("F9", "East");
            game.key("ArrowDown");
            game.expect("Enter", "Cliff");
            game.key("F5");
            game.expect("Enter", "Home");
            game.expect("F9", "Cliff");
            game.expect("Enter", "Home");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    for (int i = 0; i < 13; i++) {
        Game game(host, root / ("media" + to_string(i)));
        if (i == 1)
            game.add("A98SYS.PAK", pack(withMedia(), true));
        else
            game.add("START.HGO", withMedia());
        auto bg = edt(), face = ed8();
        if (i == 2)
            bg[34] = 5;
        if (i == 3)
            bg.pop_back();
        if (i == 4)
            face[32] = char(0xc0);
        if (i == 5)
            face.pop_back();
        if (i == 6)
            bg[22] = 1;
        if (i == 7)
            bg[34] = char(0xff);
        if (i != 8)
            game.add("SKY.EDT", bg);
        game.add("face.ed8", face);
        if (i == 9)
            game.add("face.edt", bg);
        if (i != 10)
            game.add("song.wav", wave());
        if (i != 11)
            game.add("one.wav", wave());
        if (i != 12)
            game.add("bell.wav", wave());
        game.check("activesoft", i < 2);
        if (i < 2) {
            game.expect("Enter", "Hello");
            game.key("F5");
            game.expect("Enter", "Arrival");
            game.expect("F9", "Ada");
            game.expect("Enter", "Arrival");
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
    for (int i = 0; i < 7; ++i) {
        Game game(host, root / ("dispatch" + to_string(i)));
        game.add("START.HGO", dispatch(i));
        game.check("activesoft", i < 2);
        if (i < 2) {
            game.expect("Enter", "East");
            game.key("F5");
            game.expect("Enter", "North");
            game.expect("F9", "East");
            game.key("ArrowDown");
            game.expect("Enter", i ? "Station" : "South");
            if (!i) {
                game.key("F5");
                game.expect("Enter", "Station");
                game.expect("F9", "South");
                game.expect("Enter", "Station");
            }
            game.expect("Enter", "剧本已结束");
            game.stop();
        }
    }
}
} // namespace native_scenarios

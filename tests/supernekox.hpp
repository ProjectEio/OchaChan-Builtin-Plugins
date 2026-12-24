#pragma once
namespace native_scenarios {
static void playSuperNekoX(ocha::Engine &host, const fs::path &root) {
    auto b = [](unsigned x) { return string(1, char(x)); };
    auto w = [&](unsigned x) { return little(x).substr(0, 2); };
    auto val = [&](unsigned x) { return (x < 256 ? b(0) + b(x) : b(2) + w(x)) + b(127); };
    auto unit = [&](string code, string pool = "") {
        return "SNX"s + w(6) + "X" + w(unsigned(code.size() + 9)) + code + b(255) + pool;
    };
    auto compressed = [&](const string &data) {
        string body;
        for (size_t i = 0; i < data.size(); i += 8)
            body += b(0) + data.substr(i, 8);
        return w(unsigned(data.size())) + w(unsigned(body.size())) + body;
    };
    auto gpc = [&](string data, bool packed = false) {
        auto size = unsigned(data.size());
        if (packed) {
            assert(size > 29 && size < 286);
            data = b(29) + b(size - 30) + data;
        }
        return "Gpc7"s + little(1) + little(12) + little(packed ? unsigned(data.size()) : 0) +
               little(size) + data;
    };
    auto bind = [&](unsigned offset, unsigned handle, bool script) {
        return b(0x70) + w(offset) + val(1) + val(handle) + val(script ? 1 : 0) +
               val(script ? 0 : 6);
    };
    auto result = b(0x0c) + val(0);
    auto subret = b(7) + val(0);
    string reference = "@%\"%s\",s800@\0"s;
    string rows = "Arrival\0North\0River\0Summit\0Harbor\0Home\0end\0"s;
    auto copyRow = [&](unsigned index) {
        return b(0x74) + val(4) + val(621) + val(index) + b(0x64) + w(65535) + val(0) + val(800);
    };
    string module =
        unit(bind(0, 621, false) + copyRow(0) + b(0x26) + w(9) + result, "text.gpc\0"s + reference);
    string boot = unit(bind(0, 411, true) + b(6) + val(411) + val(1) + val(2) + val(3) + val(4) +
                           b(9) + w(9) + val(1) + val(1),
                       "init.gpc\0route.gpc\0"s);
    auto route = [&](int bad) {
        string pool;
        auto ref = [&](string name) {
            auto off = unsigned(pool.size());
            pool += name + b(0);
            return w(off);
        };
        auto line = ref("@%\"%s\",s800@");
        string code = b(1) + w(0);
        auto pos = [&]() { return unsigned(code.size() + 8); };
        auto patch = [&](size_t off) { code.replace(off, 2, w(pos())); };
        auto pre = w(pos());
        // The before hook writes a global, the after hook increments it.
        code += (bad == 6 ? b(0x99) : b(0)) + b(0) + b(5) + b(0x13) + b(0) + b(2) + b(0x70) +
                b(127) + subret;
        auto after = w(pos());
        code += (bad == 7 ? b(0x99) : b(0)) + b(0) + b(5) + b(0x13) + b(0x40) + b(127) + subret;
        patch(1);
        code += b(11) + val(4) + w(65535) + val(0) + pre + after + val(841) + val(0);
        auto option = [&](string label, bool enabled = true) {
            code += b(0) + ref(label);
            auto addr = code.size();
            code += w(0) + val(enabled && bad != 3);
            return addr;
        };
        auto first = option("North");
        auto guard = option("Closed", false);
        auto second = option("River");
        code += b(bad == 4 ? 0x81 : 0x80);
        auto page = [&](unsigned row) {
            return copyRow(row) + b(0x9a) + val(3) + val(0) + line + pre + after + val(0) + val(0) +
                   val(0) + val(0);
        };
        patch(first);
        code += page(3) + b(1);
        auto merge = code.size();
        code += w(0);
        if (bad != 2)
            patch(second);
        code += page(bad == 1 ? 30 : 4);
        patch(guard);
        patch(merge);
        code += b(2) + b(0) + b(5) + b(0x13) + b(0) + b(3) + b(0x59) + b(127);
        auto ok = code.size();
        code += w(0) + b(0xf0);
        patch(ok);
        code += page(5) + (bad == 5 ? b(1) + w(pos()) : result);
        return unit(code, pool);
    };
    for (int n = -2; n <= 16; ++n) {
        Game game(host, root / to_string(n));
        auto start = n == -2 ? boot : compressed(boot);
        if (n == 8)
            start.pop_back();
        if (n == 9)
            start.replace(2, 2, w(65535));
        if (n == 10)
            start = unit(b(1) + w(8));
        if (n == 11)
            start = unit(b(0x26) + w(1) + result, "hidden\0"s);
        if (n == 12)
            start = unit(b(0x26) + w(0) + result, "unterminated");
        if (n == 13)
            start = unit(b(0x26) + w(0) + result, "@%\"%s\",s999@\0"s);
        if (n == 15)
            start = unit(b(0x26) + w(0) + result, "@I@K08missing\0"s);
        if (n == 16)
            start = unit(b(0x26) + w(0) + result, "@B99large\0"s);
        auto prefix = n == -2 ? ""s : "Data/"s;
        if (n == -1)
            game.add("START_UP.SNX", unit(b(0x26) + w(0) + result, "Updater\0"s));
        game.add(prefix + "init.gpc", gpc(compressed(module)));
        game.add(prefix + "route.gpc", gpc(route(n)));
        if (n != 14)
            game.add(prefix + "TEXT.GPC", gpc(n == 0 ? "@I@K08A@J" + rows : rows, true));
        game.add(prefix + "START_UP.SNX", start);
        game.check("supernekox", n <= 0);
        if (n > 0)
            continue;
        game.expect("Enter", "Arrival");
        game.expect("Enter", "North");
        game.key("F5");
        game.key("ArrowDown");
        game.expect("Enter", "Harbor");
        game.expect("Enter", "Home");
        game.expect("F9", "River");
        game.expect("Enter", "Summit");
        game.key("F5");
        game.expect("Enter", "Home");
        game.expect("F9", "Summit");
        game.expect("Enter", "Home");
        game.expect("Enter", "剧本已结束");
        game.stop();
    }
}
} // namespace native_scenarios

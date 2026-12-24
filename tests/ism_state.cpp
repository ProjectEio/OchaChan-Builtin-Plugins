// Explicit input storage, event replay, sub-frame position and pixel checks.
#include "formats.hpp"
#include "../plugins/ism/src/playback.hpp"
#include <cassert>
#include <iostream>
namespace sample {
using namespace std;
#include "fixture_bytes.hpp"
#include "ism_fixture.hpp"
} // namespace sample
int main() {
    using namespace ism;
    using namespace sample::ism_fixture;
    Storage state;
    state.fingerprint = 47;
    state.quick.page = 16001;
    for (unsigned i = 1; i <= 16000; ++i)
        state.quick.events.push_back({i, {int(i % 450), 45, int(i % 2), 0}});
    auto bytes = state.pack();
    Storage check;
    assert(bytes.size() == 160092 && check.unpack(bytes, 47) && check.pack() == bytes);
    auto bad = bytes;
    bad.back() ^= 0x20;
    assert(!check.unpack(bad, 47) && !check.unpack(bytes, 48));
    bad = bytes;
    bad.resize(89);
    assert(!check.unpack(bad, 47) && check.pack() == bytes);
    state.quick.events.back().state.x = 8192;
    assert(state.pack().empty());
    state.quick.events.back().state.x = 12;
    state.quick.events.back().page = 7;
    assert(state.pack().empty());
    Saves legacy{};
    legacy.fingerprint = 49;
    legacy.quick.page = 3;
    Bytes old(sizeof legacy);
    memcpy(old.data(), &legacy, sizeof legacy);
    assert(check.unpack(old, 49) && check.quick.page == 3 && check.quick.events.empty());
    legacy.quick.count = 1;
    memcpy(old.data(), &legacy, sizeof legacy);
    assert(!check.unpack(old, 49));
    Program p;
    auto bytesOf = [](const string &s) { return Bytes(s.begin(), s.end()); };
    auto add = [&](string file, string bytes) {
        auto b = bytesOf(bytes);
        p.put(file, {"", 0, u32(b.size()), 0, [b]() { return b; }});
    };
    auto fn = ins(0x38, 0x80000000) + num(7) + char(0x11) + char(0x25);
    assert(p.add("lib.ism", bytesOf(unit(fn, false, "Plus%1", {}, 1))));
    assert(p.add("start.ism", bytesOf(start())) && p.link());
    add("bg.bmp", tile(320, 240, 0x234862));
    add("sheet.bmp", tile(64, 32, 0xd54c3d));
    add("click.wav", sample::wave());
    Player a;
    assert(a.start(p) && a.step() && a.timer == 180 && a.fibers.size() == 1);
    Image atStart, atTime, restored;
    a.render(atStart, 0);
    assert(all_of(atStart.rgba.begin(), atStart.rgba.end(), [](u32 c) { return c == 0xff000000; }));
    a.mark.offset = 112;
    a.render(atTime, 112);
    assert(atTime.rgba != atStart.rgba && a.audio[4].stem == "click");
    Player b;
    assert(b.restore(p, {}, a.mark));
    b.render(restored, b.ticks + b.mark.offset);
    assert(restored.rgba == atTime.rgba);
    auto invalid = a.mark;
    invalid.offset = 180;
    Player reject;
    assert(!reject.restore(p, {}, invalid));
    assert(a.step() && a.fibers.empty() && a.ticks == 180 && a.timer == 320);
    assert(a.step() && a.timer == 16 && a.text == "Choose a side" && a.audio[4].stem.empty());
    for (int i = 1; i <= 6000; ++i) {
        a.input.x = i % 300;
        assert(a.step());
    }
    a.input = {51, 120, 1, 0};
    assert(a.step() && a.text == "West");
    state.quick = a.mark;
    assert(state.quick.events.size() == 6001 && check.unpack(state.pack(), 47));
    Player restoredGame;
    assert(restoredGame.restore(p, {}, check.quick) && restoredGame.ticks == a.ticks);
    assert(restoredGame.text == a.text && restoredGame.input == a.input);
    assert(!restoredGame.step() && restoredGame.ended);
    // Exact clipping and straight-alpha composition into a transparent surface.
    Image source{3, 1, {0xff408020, 0x800000ff, 0xffffff00}};
    Image target{2, 1, {0xffff0000, 0}};
    Canvas::copyRect(target, -1, 0, source, 0, 0, 3, 1, true);
    assert(target.rgba[0] == 0xff7f0080 && target.rgba[1] == 0xffffff00);
    assert(Canvas::over(0, 0x80102030, 128) == 0x40102030);
    cout << "PASS ISM storage events=16000 replay=" << check.quick.events.size()
         << " offset=112ms legacy=1 click=1 clipping=1" << endl;
}

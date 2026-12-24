#pragma once
#include "pixel_png.hpp"
#include <algorithm>
#include <cassert>
#include <string>
#include <utility>
#include <vector>
namespace e3_fixture {
using namespace std;
using Files = vector<pair<string, string>>;
static string le32(unsigned n) { return {char(n), char(n >> 8), char(n >> 16), char(n >> 24)}; }
inline string cabinet(const Files &files) {
    string b = "PackDat3" + le32(unsigned(files.size()));
    b.resize(12 + 268 * files.size(), 0);
    size_t at = 12;
    for (auto &[name, data] : files) {
        assert(name.size() < 256);
        b.replace(at, name.size(), name);
        b.replace(at + 256, 12,
                  le32(unsigned(b.size())) + le32(unsigned(data.size())) +
                      le32(unsigned(data.size())));
        b += data;
        at += 268;
    }
    return b;
}
static string pcm() {
    return "RIFF"s + le32(100) + "WAVEfmt " + le32(16) + le32(0x10001) + le32(8000) + le32(16000) +
           le32(0x100002) + "data" + le32(64) + string(64, 32);
}
static const string entry = R"scp(// E3 fixture
#ScpCall, "data/scp/movement.txt";
#ScpCall, "data/scp/layer.txt";
#LayerLoad, "B", "data/bg/RED.png";
#LayerDraw, "B", "Show";
#TextLayerLoad, "Text", "data/bg/box.png";
#TextLayerDraw, "Text", "Lower";
#BGMLoad, "Music", "data/sound/song.wav";
#BGMDraw, "Music", "Loop";
#SELoad, "Bell", "data/sound/bell.wav";
#SEDraw, "Bell", "Once";
#IFMode, 1;
#MsgDraw, 1, "Text", "Write", "data/sound/voice.wav" {
Start
};
#InputWait;
#MsgDraw, 0, "Text", "Clear";
#IFMode, 0;
#LayerLoad, "Over", "data/bg/blue.png";
#LayerDraw, "Over", "Fade", "Cross", "B";
#MoveWait;
#LayerLoad, "Over", "data/bg/red.png";
#LayerDraw, "Over", "Show", "Blind", "B", 4, 2;
#MoveWait;
#ScpCall, "data/scp/choice.txt";
#CGFlag, 1, 2;
#SCEFlag, 5, 1;
#IFMode, 1;
#BGMDraw, "Music", "Stop";
#MsgDraw, 4, "Text", "Write" {
Return
};
#InputWait;
#Reset;
#TitleBack;
#ExitScp;
)scp";
static const string layer = R"scp(#Layer, "B", 64, 48;
#Layer, "Over", 64, 48;
#SelLayer, "North", 24, 6;
#SelLayer, "South", 24, 6;
#TextLayer, "Text", 1, 1;
#BGMLayer, "Music";
#SELayer, "Bell";
#ExitScp;
)scp";
static const string choice = R"scp(#LayerLoad, "North", "data/bg/button.png";
#LayerLoad, "South", "data/bg/button.png";
#LayerDraw, "North", "Up";
#LayerDraw, "South", "Down";
#SelectWait, {
, "North", "A", 1, 0, "",
, "South", "B", 1, 0, "",
};
@A;
#LayerDraw, "North", "Hide";
#LayerDraw, "South", "Hide";
#IFMode, 1;
#MsgDraw, 2, "Text", "Write" {
Pines
};
#InputWait;
#LabelJump, "End";
@B;
#LayerDraw, "North", "Hide";
#LayerDraw, "South", "Hide";
#IFMode, 1;
#MsgDraw, 3, "Text", "Write" {
Ocean
};
#InputWait;
@End;
#ExitScp;
)scp";
static const string motion = R"scp(#Move, "Show", {
, 0, "A", 1,
, 24, "END", 0,
};
#Move, "Hide", {
, 0, "A", 0,
, 0, "END", 0,
};
#Move, "Lower", {
, 0, "A", 1,
, 0, "Y", 36,
, 0, "END", 0,
};
#Move, "Up", {
, 0, "A", 1,
, 0, "X", 20,
, 0, "Y", 12,
, 0, "END", 0,
};
#Move, "Down", {
, 0, "A", 1,
, 0, "X", 20,
, 0, "Y", 30,
, 0, "END", 0,
};
#Move, "Fade", {
, 0, "STEPTIME", 1,
, 0, "A", 0,
, 0, "VA", 0.05,
, 20, "VA", 0,
, 20, "A", 1,
, 20, "END", 0,
};
#Move, "Loop", {
, 0, "VOL", 1,
, 0, "PLAY2", -1,
, 0, "END", 1,
};
#Move, "Once", {
, 0, "PLAY2", 1,
, 0, "END", 1,
};
#Move, "Stop", {
, 0, "STOP", 1,
, 0, "END", 1,
};
#MsgMove, "Write", 4, 7, {
, 0, "A", 1,
, 1, "END", 0,
};
#MsgMove, "Clear", 4, 7, {
, 0, "A", 0,
, 1, "END", 0,
};
#ExitScp;
)scp";

using pixel_fixture::solid;
static Files sound() { return {{"bell.wav", pcm()}, {"song.wav", pcm()}, {"voice.wav", pcm()}}; }
static Files images() {
    return {{"red.png", solid(64, 48, 255, 0, 0)},
            {"blue.png", solid(64, 48, 0, 0, 255)},
            {"box.png", solid(64, 12, 96, 96, 96)},
            {"button.png", solid(24, 6, 0, 255, 0)}};
}
static Files scripts() {
    return {{"AppAccess.txt", entry},
            {"layer.txt", layer},
            {"movement.txt", motion},
            {"choice.txt", choice}};
}
} // namespace e3_fixture

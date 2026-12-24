// Run on the generated matrix fixtures and a two-second MPEG test pattern.
#include "formats.hpp"
#include "../plugins/winters/src/progress.hpp"
#include "stb_vorbis.c"
#include <cassert>
#include <iostream>
#include <filesystem>
#include <fstream>
using namespace winters;
static Entry file(const string &path) { return {path, 0, u32(fileSize(path))}; }
static void layers(const string &root) {
    Program data;
    auto dir = root + "/media0/data/Game/";
    assert(data.scripts(dir + "SCR.IFP") && data.art(dir + "CG.IFP"));
    assert(data.file("vv.wav", file(dir + "voice/vv.wav")));
    assert(data.file("m01.wav", file(dir + "Music/m01.wav")));
    assert(data.file("s02.wav", file(dir + "Se/S02.wav")));
    assert(data.prepare());
    Player player;
    assert(player.restore(data, "", Mark{1}));
    assert(player.text == "Opening" && player.scene.voice == "vv" && player.scene.music == "m01");
    assert(player.effects[1].key == "s02" && player.effects[1].loop);
    Image back, front;
    assert(loadImage(data, player.scene.background, back));
    assert(loadImage(data, player.scene.sprites.at(0).file, front));
    assert(back.w == 1 && back.h == 1 && back.rgba[0] == 0xff793511u);
    assert(front.w == 1 && front.h == 1 && front.rgba[0] == 0x5e2bf046u);
    assert(player.step() && player.timer == 200 && player.text.empty() &&
           player.scene.voice.empty());
    assert(!player.effects[1].dirty);
    Player replay;
    assert(replay.restore(data, "", player.mark));
    assert(replay.timer == 200 && replay.effects[1].dirty && replay.effects[1].loop);
    assert(replay.step() && replay.text == "After" && replay.scene.sprites.empty() &&
           replay.scene.music.empty() && replay.effects[1].key.empty());
    assert(!replay.step() && replay.ended);
    cout << "PASS Winters mask, three audio channels, delay, removal and restore" << endl;
}
static void wide(const string &root) {
    Program data;
    auto dir = root + "/wide0/data/Game/";
    assert(data.scripts(dir + "SCRIPT.DAT") && data.resources(dir + "GRAPHIC.DAT", false) &&
           data.resources(dir + "data/data01.cfp", true) && data.prepare());
    Player player;
    assert(player.restore(data, "", Mark{1}));
    assert(player.scene.sprites.size() == 1 && player.scene.music == "tune" &&
           player.scene.voice == "voice" && player.effects[0].key == "step");
    auto image = player.scene.background;
    assert(player.step() && player.choices.size() == 1);
    assert(player.step(0) && player.keyWait && player.scene.music.empty());
    assert(player.scene.sprites.empty() && player.scene.background == image);
    assert(player.step() && player.text == "Evening");
    Player copy;
    assert(copy.restore(data, "", player.mark) && player.text == copy.text);
    cout << "PASS Winters sparse DAT, named CFP and single-item confirmation" << endl;
}
static void cinema(const string &path) {
    auto src = file(path);
    Movie check;
    assert(check.open(src) && check.measure() == 50 && check.sound && check.rate == 25);
    Movie film;
    assert(film.open(src) && film.frame.w == 160 && film.frame.h == 112);
    vector<u32> digests;
    for (unsigned i = 0; i < 50; ++i) {
        assert(film.seek(i));
        auto bytes = reinterpret_cast<const u8 *>(film.frame.rgba.data());
        auto digest = ocha::runtime::fnv1a(bytes, u32(film.frame.rgba.size() * 4));
        digests.push_back(digest);
    }
    assert(set<u32>(digests.begin(), digests.end()).size() >= 45);
    assert(film.seek(0));
    auto digest = ocha::runtime::fnv1a(reinterpret_cast<const u8 *>(film.frame.rgba.data()),
                                       u32(film.frame.rgba.size() * 4));
    assert(digest == digests[0] && film.seek(49));
    Vorbis codec;
    Track track(codec);
    assert(film.audio(track) && track.rate == 44100 && track.channels == 2);
    assert(track.wavSize / 4 >= 88200 && track.wavSize / 4 < 90000);
    float pcm[8192]{};
    assert(track.mix(pcm, 4096, .6f));
    assert(any_of(begin(pcm), end(pcm), [](float x) { return abs(x) > .001f; }));
    cout << "PASS Winters MPEG frames=50 MP2 samples=" << track.wavSize / 4 << endl;
}

static void saves(const string &root) {
    constexpr u32 id = 0x10203040;
    auto scratch = filesystem::path(root) / "storage-test";
    filesystem::create_directories(scratch);
    auto dir = scratch.string();
    const char *base = "roundtrip";
    auto path = scratch / "roundtrip.save";
    auto load = [&](bool locked, u32 key = 0x10203040) {
        Storage storage;
        storage.read(dir.c_str(), base, key);
        assert(storage.locked == locked);
        return storage;
    };
    auto bytes = [&]() { return file(path.string()).read(); };
    auto protect = [&](u32 key = 0x10203040) {
        auto before = bytes();
        auto storage = load(true, key);
        assert(!storage.write(dir.c_str(), base));
        assert(before == bytes());
    };
    ReaderSaves<Bookmark> legacy;
    legacy.fingerprint = id;
    legacy.latest.page = 4;
    legacy.latest.count = 2;
    legacy.latest.answers[0] = 3;
    legacy.latest.answers[1] = 4;
    legacy.quick.page = 2;
    legacy.slots[1].page = 3;
    legacy.speed = 4;
    legacy.volume[2] = 1;
    auto save = [&](const auto &s) {
        assert(ocha::runtime::writeSaveFile(dir.c_str(), base, &s, sizeof(s)));
    };
    save(legacy);
    protect(id + 1);
    Storage migrated = load(false);
    assert(migrated.quick.page == 2 && migrated.slots[1].page == 3 && migrated.latest.page == 4 &&
           migrated.latest.count == 2 && migrated.latest.answers[1] == 4 &&
           migrated.latest.initialized == 1 && migrated.speed == 4 && migrated.volume[2] == 1 &&
           migrated.fingerprint == id);
    migrated.latest.initial[511] = -138;
    migrated.global[17] = INT32_MIN;
    migrated.global[0] = INT32_MAX;
    assert(migrated.write(dir.c_str(), base));
    assert(bytes().size() == sizeof(Disk));
    auto now = load(false);
    assert(now.global == migrated.global && now.latest.initial == migrated.latest.initial &&
           now.latest.answers == legacy.latest.answers);
    protect(id + 1);
    auto good = bytes();
    auto write = [&](const Bytes &b) {
        ofstream file(path, ios::binary | ios::trunc);
        if (b.size())
            file.write(reinterpret_cast<const char *>(b.data()), b.size());
        file.close();
        assert(file);
    };
    for (size_t k : {0u, 4u, 24u, 500u, unsigned(good.size() - 5), unsigned(good.size() - 1)}) {
        auto bad = good;
        bad[k] ^= 1;
        write(bad);
        protect();
    }
    write({});
    protect();
    auto bad = good;
    bad.pop_back();
    write(bad);
    protect();
    Disk corrupt = migrated;
    corrupt.quick.initialized = 3;
    corrupt.checksum = corrupt.sum();
    save(corrupt);
    protect();
    legacy.slots[1].count = 257;
    save(legacy);
    protect();
    legacy.slots[1].count = 0;
    legacy.speed = 5;
    save(legacy);
    protect();
    write(good);
    assert(load(false).global == migrated.global);
    cout << "PASS Winters saves, legacy migration, register limits and 13 protected writes" << endl;
}

int main(int argc, char **argv) {
    assert(argc == 3);
    layers(argv[1]);
    wide(argv[1]);
    cinema(argv[2]);
    saves(argv[1]);
}
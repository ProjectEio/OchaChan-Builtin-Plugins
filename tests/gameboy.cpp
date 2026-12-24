#include "gameboy.hpp"
#include "core.h"
#include <algorithm>
#include <cassert>
#include <iostream>

int main() {
    auto data = gameBoyTestRom();
    auto *rom = reinterpret_cast<unsigned char *>(data.data());
    assert(!gb_create(rom, data.size() - 1));
    rom[0x149] = 255;
    assert(!gb_create(rom, data.size()));
    rom[0x149] = 2;
    rom[0x14d]++;
    assert(!gb_create(rom, data.size()));
    rom[0x14d]--;
    auto *m = gb_create(rom, data.size());
    assert(m && !gb_snapshot(m, 1));
    assert(gb_step(m, 0) && gb_step(m, 0));
    unsigned frames, bytes;
    auto *samples = gb_audio(m, &frames);
    assert(frames > 800 && frames < 810);
    assert(std::any_of(samples, samples + 2 * frames, [](int x) { return x != 0; }));
    auto *ram = gb_sram(m, &bytes);
    assert(bytes == 8192 && ram[0] == 0 && gb_video(m)[720] == 0xffd0f8e0);
    assert(gb_snapshot(m, 0));
    assert(gb_step(m, 1) && gb_step(m, 1));
    assert(ram[0] == 0xff && gb_video(m)[720] == 0xff202808);
    assert(gb_snapshot(m, 1) && ram[0] == 0 && gb_video(m)[720] == 0xffd0f8e0);
    gb_destroy(m);
    rom[0x150] = 0xd3;
    m = gb_create(rom, data.size());
    assert(m && !gb_step(m, 0));
    gb_destroy(m);
    std::cout << "PASS GB CPU, LCD, audio, controller, RAM, snapshot and invalid cartridge handling\n";
}

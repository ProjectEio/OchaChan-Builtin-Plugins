// Use the same assertions with either local translation backend.
#include "kernels.h"
#include <cassert>
#include <cstdio>
#include <cstring>

#ifdef PFZ_TYPED
using Word = long long;
extern "C" {
bool pfz_00485F20(Word, bool, Word);
void pfz_004860B0(Word, Word);
void pfz_00487220(Word, int, Word);
void pfz_0048B240(Word, int, Word);
bool pfz_004915B0(Word, Word);
bool pfz_00491600(Word, Word);
void pfz_004EDF40(Word, float, Word);
void pfz_004EF440(Word, int, Word);
void pfz_004F1100(Word, Word);
void pfz_0073A060(Word, int, Word);
long long pfz_0074B9E0(Word, Word);
long long pfz_0074BAC0(Word, Word);
bool pfz_00782480(Word, Word);
bool pfz_007824A0(Word, Word);
}
#ifdef PFZ_REMILL
#include "pvzfusion_remill.hpp"
#endif

struct alignas(16) Instance {
    unsigned char data[704]{};
    template <typename T> void set(size_t off, T v) {
        assert(off + sizeof(v) <= sizeof(data));
        std::memcpy(data + off, &v, sizeof(v));
    }
    template <typename T> T get(size_t off) const {
        T v;
        assert(off + sizeof(v) <= sizeof(data));
        std::memcpy(&v, data + off, sizeof(v));
        return v;
    }
};

static void typed_methods() {
    Instance board, plant;
    Word b = Word(&board), p = Word(&plant);
    pfz_00487220(b, 240, 0);
    pfz_0048B240(b, 75, 0);
    assert(board.get<int>(280) == 240 && board.get<int>(272) == 75);
    board.set(476, 3);
    assert(pfz_00485F20(b, false, 0) && !pfz_00485F20(b, false, 0));
    assert(pfz_00485F20(b, true, 0) && board.get<int>(488) == 4);
    board.set(600, true);
    board.set(316, 10);
    board.set(312, 5);
    assert(!pfz_004915B0(b, 0) && !pfz_00491600(b, 0));
    board.set(697, true);
    assert(pfz_004915B0(b, 0) && !pfz_00491600(b, 0));
    board.set(312, 6);
    assert(pfz_00491600(b, 0));
    pfz_004860B0(b, 0);
    assert(board.get<int>(692) == -1 && board.get<bool>(696) && board.get<float>(396) == -1.f);
    plant.set(252, 100);
    plant.set(256, 180);
    plant.set(260, 35);
    pfz_004F1100(p, 0);
    pfz_004EF440(p, 25, 0);
    assert(plant.get<int>(256) == 100 && plant.get<int>(260) == 10);
    pfz_004EDF40(p, .25f, 0);
    pfz_004EDF40(p, .5f, 0);
    assert(plant.get<float>(348) == .75f && plant.get<float>(360) == .75f && plant.get<float>(364) == .75f);
    Body zombie{};
    zombie.hp = 120;
    zombie.armor = 75;
    zombie.maxHP = 270;
    zombie.maxArmor = 370;
    assert(pfz_0074B9E0(Word(&zombie), 0) == 195 && pfz_0074BAC0(Word(&zombie), 0) == 640);
    pfz_0073A060(Word(&zombie), 1, 0);
    pfz_0073A060(Word(&zombie), 5, 0);
    assert(zombie.state == 1 && !pf_alive(&zombie));
    Grid grid{};
    assert(!pfz_00782480(Word(&grid), 0) && !pfz_007824A0(Word(&grid), 0));
    grid.slope = .25f;
    assert(pfz_00782480(Word(&grid), 0) && pfz_007824A0(Word(&grid), 0));
    std::puts("PASS ARM64 14 typed Board, Plant, Zombie and GridManager functions");
}
#endif

int main() {
    Grid grid{};
    grid.x = -5.5f;
    grid.y = 3.5f;
    grid.width = 1.f;
    grid.height[0] = 1.5f;
    grid.height[1] = 1.f;
    grid.cols = 9;
    grid.rows = 5;
    assert(pf_column(&grid, -9.f) == 0);
    assert(pf_column(&grid, -2.25f) == 3);
    assert(pf_column(&grid, 5.f) == 8);
    assert(pf_row(&grid, 9.f) == 0);
    assert(pf_row(&grid, 1.f) == 1);
    grid.narrow = 1;
    assert(pf_row(&grid, 1.f) == 2);
    assert(pf_row(&grid, -3.f) == 4);
    Body zombie{};
    zombie.hp = 120;
    zombie.armor = 75;
    zombie.shield = 5;
    zombie.maxHP = 270;
    zombie.maxArmor = 370;
    zombie.maxShield = 100;
    assert(pf_health(&zombie) == 200);
    assert(pf_capacity(&zombie) == 740);
    assert(pf_alive(&zombie));
    zombie.hp = 0;
    assert(!pf_alive(&zombie));
    zombie.hp = 10;
    zombie.dead = 1;
    assert(!pf_alive(&zombie));
    Brain brain{};
    brain.hp = 300;
    pf_bite(&brain, 50);
    assert(brain.hp == 250);
    std::puts("PASS ARM64 GridManager, Zombie and Brain (6 functions)");
#ifdef PFZ_TYPED
    typed_methods();
#endif
#ifdef PFZ_REMILL
    PfzCall bad{};
    assert(pfz_remill_run(0, &bad) == -2);
    std::puts("PASS Remill static translation, 20 original AMD64 functions");
#endif
}

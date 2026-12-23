#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char pad[32];
    float x, y, width, height[2];
    int cols, rows;
    unsigned char narrow;
    char reserved[19];
    float slope;
} Grid;
typedef struct { char pad[36]; int hp; } Brain;
typedef struct {
    char pad[120];
    int state;
    char unused[52];
    int64_t hp, maxHP;
    int armor, maxArmor, shield, maxShield;
    char tail[135];
    unsigned char dead;
} Body;

int pf_column(Grid *grid, float x);
int pf_row(Grid *grid, float y);
bool pf_alive(Body *body);
long long pf_health(Body *body);
long long pf_capacity(Body *body);
void pf_bite(Brain *brain, int damage);
#ifdef __cplusplus
}
static_assert(offsetof(Grid,slope)==0x50 && offsetof(Brain,hp)==0x24);
static_assert(offsetof(Body,hp)==0xb0 && offsetof(Body,dead)==0x157);
#endif

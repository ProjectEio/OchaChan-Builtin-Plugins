#ifndef OCHA_GB_CORE_H
#define OCHA_GB_CORE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { GB_WIDTH = 160, GB_HEIGHT = 144, GB_RATE = 48000 };
typedef struct GbMachine GbMachine;
GbMachine *gb_create(const uint8_t *rom, size_t size);
void gb_destroy(GbMachine *machine);
int gb_step(GbMachine *machine, unsigned buttons);
const uint32_t *gb_video(const GbMachine *machine);
const int16_t *gb_audio(const GbMachine *machine, unsigned *frames);
uint8_t *gb_sram(GbMachine *machine, unsigned *bytes);
int gb_snapshot(GbMachine *machine, int restore);
#ifdef __cplusplus
}
#endif
#endif

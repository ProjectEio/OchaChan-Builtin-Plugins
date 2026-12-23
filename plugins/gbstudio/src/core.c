#include "core.h"
#include <setjmp.h>
#include <stdlib.h>
#define AUDIO_SAMPLE_RATE 48000
#define MINIGB_APU_AUDIO_FORMAT_S16SYS
#include "../vendor/audio/minigb_apu.c"

#define PEANUT_GB_USE_INTRINSICS 0
#define ENABLE_SOUND 1
#define audio_read(addr) minigb_apu_audio_read((struct minigb_apu_ctx *)gb->direct.priv, (addr))
#define audio_write(addr, val) minigb_apu_audio_write((struct minigb_apu_ctx *)gb->direct.priv, (addr), (val))
#include "../vendor/peanut_gb.h"
#undef audio_read
#undef audio_write

typedef struct {
    struct minigb_apu_ctx apu; /* First field for the audio register callbacks. */
    struct gb_s cpu;
    uint8_t ram[128 * 1024];
    uint32_t pixels[GB_WIDTH * GB_HEIGHT];
} State;

struct GbMachine {
    State current;
    State *checkpoint;
    jmp_buf fault;
    const uint8_t *rom;
    size_t size, ram_size;
    int16_t audio[2 * (GB_RATE / 59)];
};

static uint8_t read_rom(struct gb_s *gb, uint_fast32_t addr) {
    const GbMachine *m = gb->direct.priv;
    return addr < m->size ? m->rom[addr] : 0xff;
}
static uint8_t read_ram(struct gb_s *gb, uint_fast32_t addr) {
    const GbMachine *m = gb->direct.priv;
    return addr < m->ram_size ? m->current.ram[addr] : 0xff;
}
static void write_ram(struct gb_s *gb, uint_fast32_t addr, uint8_t value) {
    GbMachine *m = gb->direct.priv;
    if (addr < m->ram_size) m->current.ram[addr] = value;
}
static void fail(struct gb_s *gb, enum gb_error_e error, uint16_t address) {
    (void)error;
    (void)address;
    GbMachine *m = gb->direct.priv;
    longjmp(m->fault, 1);
}
static void line(struct gb_s *gb, const uint8_t *px, uint_fast8_t y) {
    if (y >= GB_HEIGHT) return;
    GbMachine *m = gb->direct.priv;
    static const uint32_t shades[] = {0xffd0f8e0, 0xff70c088, 0xff566834, 0xff202808};
    for (unsigned x = 0; x < GB_WIDTH; ++x)
        m->current.pixels[y * GB_WIDTH + x] = shades[px[x] & 3];
}

GbMachine *gb_create(const uint8_t *rom, size_t size) {
    if (!rom || size < 32768 || rom[0x148] > 8 || rom[0x149] > 5 ||
        size != (32768u << rom[0x148]) || rom[0x143] == 0xc0) return NULL;
    GbMachine *m = calloc(1, sizeof(*m));
    if (!m) return NULL;
    m->rom = rom;
    m->size = size;
    struct gb_s *cpu = &m->current.cpu;
    minigb_apu_audio_init(&m->current.apu);
    if (setjmp(m->fault) || gb_init(cpu, read_rom, read_ram, write_ram, fail, m) != GB_INIT_NO_ERROR ||
        gb_get_save_size_s(cpu, &m->ram_size) || m->ram_size > sizeof(m->current.ram)) {
        free(m);
        return NULL;
    }
    memset(m->current.ram, 0xff, m->ram_size);
    gb_init_lcd(cpu, line);
    return m;
}

void gb_destroy(GbMachine *m) {
    if (m) free(m->checkpoint);
    free(m);
}

int gb_step(GbMachine *m, unsigned buttons) {
    if (!m || setjmp(m->fault)) return 0;
    struct gb_s *cpu = &m->current.cpu;
    cpu->direct.joypad = (uint8_t)~buttons;
    cpu->gb_frame = false;
    for (unsigned i = 0; i < 100000 && !cpu->gb_frame; ++i)
        __gb_step_cpu(cpu);
    if (!cpu->gb_frame) return 0;
    minigb_apu_audio_callback(&m->current.apu, m->audio);
    return 1;
}

const uint32_t *gb_video(const GbMachine *m) { return m->current.pixels; }
const int16_t *gb_audio(const GbMachine *m, unsigned *frames) {
    *frames = AUDIO_SAMPLES;
    return m->audio;
}
uint8_t *gb_sram(GbMachine *m, unsigned *bytes) {
    *bytes = (unsigned)m->ram_size;
    return m->current.ram;
}

/* A checkpoint contains function pointers and only lives inside this machine.
   The on-disk save contains raw cartridge RAM exclusively. */
int gb_snapshot(GbMachine *m, int restore) {
    if (!m) return 0;
    if (restore) {
        if (!m->checkpoint) return 0;
        m->current = *m->checkpoint;
    } else {
        if (!m->checkpoint) m->checkpoint = malloc(sizeof(State));
        if (!m->checkpoint) return 0;
        *m->checkpoint = m->current;
    }
    return 1;
}

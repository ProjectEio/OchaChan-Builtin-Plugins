// This file is only the Windows x64 register ABI for the existing assertions.
#include "pfz_remill.h"

static uint64_t guest(unsigned rva, uint64_t object, uint64_t second=0, float scalar=0) {
    PfzCall frame{};
    frame.gp[0] = object;
    frame.gp[1] = second;
    std::memcpy(frame.xmm[1], &scalar, sizeof(scalar));
    const int rc = pfz_remill_run(rva, &frame);
    if (rc) std::fprintf(stderr, "Remill RVA %#x failed (%d)\n", rva, rc);
    assert(!rc);
    return frame.rax;
}
static bool low_bool(uint64_t bits) { return static_cast<uint8_t>(bits) != 0; }
extern "C" {
int pf_column(Grid *p, float x) { return int(guest(0x781C00, uint64_t(p), 0, x)); }
int pf_row(Grid *p, float y) { return int(guest(0x782070, uint64_t(p), 0, y)); }
bool pf_alive(Body *p) { return low_bool(guest(0x74B580, uint64_t(p))); }
long long pf_health(Body *p) { return guest(0x74B9C0, uint64_t(p)); }
long long pf_capacity(Body *p) { return guest(0x74BAA0, uint64_t(p)); }
void pf_bite(Brain *p, int n) { guest(0xB6E5A0, uint64_t(p), unsigned(n)); }
bool pfz_00485F20(Word p, bool b, Word) { return low_bool(guest(0x485F20,p,b)); }
void pfz_004860B0(Word p, Word) { guest(0x4860B0,p); }
void pfz_00487220(Word p, int n, Word) { guest(0x487220,p,unsigned(n)); }
void pfz_0048B240(Word p, int n, Word) { guest(0x48B240,p,unsigned(n)); }
bool pfz_004915B0(Word p, Word) { return low_bool(guest(0x4915B0,p)); }
bool pfz_00491600(Word p, Word) { return low_bool(guest(0x491600,p)); }
void pfz_004EDF40(Word p, float n, Word) { guest(0x4EDF40,p,0,n); }
void pfz_004EF440(Word p, int n, Word) { guest(0x4EF440,p,unsigned(n)); }
void pfz_004F1100(Word p, Word) { guest(0x4F1100,p); }
void pfz_0073A060(Word p, int n, Word) { guest(0x73A060,p,unsigned(n)); }
long long pfz_0074B9E0(Word p, Word) { return guest(0x74B9E0,p); }
long long pfz_0074BAC0(Word p, Word) { return guest(0x74BAC0,p); }
bool pfz_00782480(Word p, Word) { return low_bool(guest(0x782480,p)); }
bool pfz_007824A0(Word p, Word) { return low_bool(guest(0x7824A0,p)); }
}

#pragma once
// Bitwise projections in Hex-Rays output. Reject casts that change width.
_Static_assert(sizeof(void *) == 8 && sizeof(_QWORD) == 8, "LP64 Android only");
#ifndef DWORD1
#define DWORD1(x) (((_DWORD *)&(x))[1])
#endif
#ifndef DWORD2
#define DWORD2(x) (((_DWORD *)&(x))[2])
#endif
#ifndef COERCE_DOUBLE
#define COERCE_DOUBLE(x) __builtin_bit_cast(double, (x))
#endif
#ifndef COERCE_FLOAT
#define COERCE_FLOAT(x) __builtin_bit_cast(float, (x))
#endif
#ifndef COERCE__INT64
#define COERCE__INT64(x) __builtin_bit_cast(__int64, (x))
#endif
#define _mm_unpackhi_pd(a,b) __builtin_shufflevector((a),(b),1,3)
#define _mm_shuffle_ps(a,b,n) __builtin_shufflevector((a),(b),((n)&3),(((n)>>2)&3),4+(((n)>>4)&3),4+(((n)>>6)&3))
static inline __m128i pfz_low64(const void *ptr) {
    __m128i value = {0,0};
    __builtin_memcpy(&value, ptr, 8);
    return value;
}
#define _mm_loadl_epi64(p) pfz_low64(p)

#pragma once
// SSE lane conversions used in the typed IDA output (little-endian ARM64).
typedef int pfz_i32x4 __attribute__((vector_size(16)));
#define _mm_cvtsi128_si32(v) (((pfz_i32x4)(v))[0])
#define _mm_cvtsi32_si128(v) ((__m128i)(pfz_i32x4){(int)(v), 0, 0, 0})
#define _mm_cvtepi32_ps(v) __builtin_convertvector((pfz_i32x4)(v), __m128)
#define _mm_unpacklo_ps(a, b) __builtin_shufflevector((a), (b), 0, 4, 1, 5)
#define _mm_unpacklo_pd(a, b) __builtin_shufflevector((a), (b), 0, 2)
#define _mm_load_si128(p) (*(const __m128i *)(p))
typedef union {
    unsigned __int128 bits;
    uint64_t m128i_u64[2];
    int64_t m128i_i64[2];
} pfz_lanes;
static inline pfz_lanes pfz_shift_bytes(__m128i value, unsigned count) {
    pfz_lanes result;
    result.bits = count < 16 ? (unsigned __int128)value >> (count * 8) : 0;
    return result;
}
#define _mm_srli_si128(v, n) pfz_shift_bytes((v), (n))

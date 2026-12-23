#pragma once
// Types and ABI spelling only. defs.h comes from the local Hex-Rays installation.
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "defs.h"
#include "kernels.h"
#define __fastcall
#define __stdcall
#define __cdecl
#define __thiscall
typedef unsigned __int128 _OWORD;
typedef float __m128 __attribute__((vector_size(16)));
typedef long long __m128i __attribute__((vector_size(16)));
typedef double __m128d __attribute__((vector_size(16)));

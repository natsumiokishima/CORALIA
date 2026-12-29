// SPDX-License-Identifier: GPL-3.0
// g++ -std=c++17 -march=x86-64 -O2 test_cpu.cpp -o test_cpu
// Compile-time safety checks. At runtime print the native/emulated CPUID choice.
#include "cpu.h"
#include <cstdio>
using namespace Coralia;
constexpr unsigned f = sse42 | popcnt | avxState;
static_assert(selectEngine({f, avx2Set, 0, avxVnni, 6, true}) == Engine::AVXVNNI);
static_assert(selectEngine({f, avx2Set, 0, 0, 6, true}) == Engine::AVX2);
static_assert(selectEngine({f, avx2Set & ~bit(8), 0, avxVnni, 6, true}) == Engine::SSE42);
static_assert(selectEngine({f, avx2Set & ~bit(3), 0, avxVnni, 6, true}) == Engine::SSE42);
static_assert(selectEngine({f, avx2Set & ~bit(5), 0, avxVnni, 6, true}) == Engine::SSE42);
static_assert(selectEngine({f & ~bit(27), avx2Set, 0, avxVnni, 6, true}) == Engine::SSE42);
static_assert(selectEngine({f, avx2Set, 0, avxVnni, 2, true}) == Engine::SSE42);
static_assert(selectEngine({f, avx2Set, 0, avxVnni, 4, true}) == Engine::SSE42);
static_assert(selectEngine({sse42, 0, 0, 0, 0, true}) == Engine::SSE42);
static_assert(selectEngine({f, avx2Set, 0, avxVnni, 6, false}) == Engine::None);
static_assert(selectEngine({bit(19), 0, 0, 0, 0, true}) == Engine::None);
// AVX-512 VNNI needs F, DQ, BW, VL, VNNI, FMA, F16C and all ZMM state. Otherwise AVX2.
constexpr unsigned z = f | fmaF16c, zb = avx2Set | avx512Set;
static_assert(selectEngine({z, zb, avx512Vnni, 0, 0xE6, true}) == Engine::AVX512VNNI);
static_assert(selectEngine({z, zb, avx512Vnni, avxVnni, 0xE6, true}) == Engine::AVXVNNI);
static_assert(selectEngine({z, zb, 0, 0, 0xE6, true}) == Engine::AVX2);
static_assert(selectEngine({z, zb, avx512Vnni, 0, 6, true}) == Engine::AVX2);
static_assert(selectEngine({z, zb, avx512Vnni, 0, 0x66, true}) == Engine::AVX2);
static_assert(selectEngine({f, zb, avx512Vnni, 0, 0xE6, true}) == Engine::AVX2);
static_assert(selectEngine({z, zb & ~bit(16), avx512Vnni, 0, 0xE6, true}) == Engine::AVX2);
static_assert(selectEngine({z, zb & ~bit(17), avx512Vnni, 0, 0xE6, true}) == Engine::AVX2);
static_assert(selectEngine({z, zb & ~bit(30), avx512Vnni, 0, 0xE6, true}) == Engine::AVX2);
static_assert(selectEngine({z, zb & ~bit(31), avx512Vnni, 0, 0xE6, true}) == Engine::AVX2);
static_assert(selectEngine({z, zb & ~bit(8), avx512Vnni, 0, 0xE6, true}) == Engine::SSE42);
int main() {
    switch (selectEngine(probe(true))) {
    case Engine::AVX512VNNI: return puts("CORALIA_AVX512VNNI.exe") < 0;
    case Engine::AVXVNNI: return puts("CORALIA_AVXVNNI.exe") < 0;
    case Engine::AVX2:    return puts("CORALIA_AVX2.exe") < 0;
    case Engine::SSE42:   return puts("CORALIA_SSE42.exe") < 0;
    default:              return puts("unsupported") < 0;
    }
}

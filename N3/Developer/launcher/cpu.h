// SPDX-License-Identifier: GPL-3.0
// Dispatch only on features actually enabled by the Windows build.
#pragma once
#include <cpuid.h>
#if !defined(__x86_64__) || defined(__SSE3__) || defined(__AVX__) || defined(__BMI__) || defined(__POPCNT__)
#error Build the launcher with -march=x86-64 (SSE2 baseline)
#endif

namespace Coralia {
enum class Engine { None, SSE42, AVX2, AVXVNNI, AVX512VNNI };
struct Features {
    unsigned ecx1 = 0;     // CPUID 1
    unsigned ebx7 = 0;     // CPUID 7,0
    unsigned ecx7 = 0;     // CPUID 7,0
    unsigned eax71 = 0;    // CPUID 7,1
    unsigned xcr0 = 0;     // Low 32 bits, read only with hardware and OS XSAVE.
    bool xmm = false;
};
constexpr unsigned bit(unsigned b) { return 1u << b; }
constexpr unsigned sse42 = bit(20), popcnt = bit(23);
constexpr unsigned avxState = bit(26) | bit(27) | bit(28); // XSAVE, OSXSAVE, AVX
constexpr unsigned avx2Set = bit(3) | bit(5) | bit(8);     // BMI, AVX2, BMI2
constexpr unsigned avxVnni = bit(4);
constexpr unsigned fmaF16c = bit(12) | bit(29);            // Implied by -mavx512f
constexpr unsigned avx512Set = bit(16) | bit(17) | bit(30) | bit(31); // F, DQ, BW, VL
constexpr unsigned avx512Vnni = bit(11);
constexpr unsigned avx512State = 0xE6u; // XMM, YMM, opmask and both ZMM groups saved by OS

// [CORALIA 追加] CPU の命令対応と OS のレジスタ保存機能の両方を確認し、実行できる最上位の版を選ぶ。
constexpr Engine selectEngine(Features cpu) {
    if (!cpu.xmm || !(cpu.ecx1 & sse42)) return Engine::None;
    if ((cpu.ecx1 & (avxState | popcnt)) != (avxState | popcnt)
        || (cpu.xcr0 & 6u) != 6u // Both XMM and YMM state saved by OS
        || (cpu.ebx7 & avx2Set) != avx2Set)
        return Engine::SSE42;
    // AVX-VNNI (7,1 EAX bit 4) and AVX512-VNNI (7,0 ECX bit 11) are different
    // instruction sets. CPUs with both (Sapphire Rapids, Zen 5) use the former.
    if (cpu.eax71 & avxVnni) return Engine::AVXVNNI;
    if ((cpu.ecx1 & fmaF16c) == fmaF16c && (cpu.ebx7 & avx512Set) == avx512Set
        && (cpu.ecx7 & avx512Vnni) && (cpu.xcr0 & avx512State) == avx512State)
        return Engine::AVX512VNNI;
    return Engine::AVX2;
}

inline Features probe(bool xmm) {
    Features f;
    f.xmm = xmm;
    unsigned a, b, c, d;
    const auto maxLeaf = __get_cpuid_max(0, nullptr);
    if (maxLeaf < 1) return f;
    __cpuid_count(1, 0, a, b, c, d);
    f.ecx1 = c;
    if ((c & avxState) != avxState || maxLeaf < 7) return f;
    // Do not enable -mxsave for the baseline executable.
    __asm__ volatile ("xgetbv" : "=a"(a), "=d"(d) : "c"(0));
    f.xcr0 = a;
    __cpuid_count(7, 0, a, b, c, d);
    f.ebx7 = b;
    f.ecx7 = c;
    if (a >= 1) {
        __cpuid_count(7, 1, a, b, c, d);
        f.eax71 = a;
    }
    return f;
}
}

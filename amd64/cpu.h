#pragma once
#include <stdint.h>
#include <stdbool.h>

static inline uint64_t arch_read_cycles(void) {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

static inline void arch_cpu_relax(void) {
    __asm__ volatile("pause" ::: "memory");
}

static inline void arch_memory_barrier(void) {
    __asm__ volatile("" ::: "memory");
}

__attribute__((noreturn)) static inline void arch_halt_forever(void) {
    while(1) __asm__ volatile("hlt");
}

// SSE ビットマスク定義
enum {
    FEAT_SSE    = (1U << 0),
    FEAT_SSE2   = (1U << 1),
    FEAT_SSE3   = (1U << 2),
    FEAT_SSSE3  = (1U << 3),
    FEAT_SSE4_1 = (1U << 4),
    FEAT_SSE4_2 = (1U << 5),
    FEAT_SSE4A  = (1U << 6),
};

// AVX ビットマスク定義
enum {
    FEAT_AVX     = (1U << 0),
    FEAT_AVX2    = (1U << 1),
    FEAT_AVX512F = (1U << 2),
};

static inline void cpuid(uint32_t leaf, uint32_t subleaf,
                         uint32_t *eax, uint32_t *ebx,
                         uint32_t *ecx, uint32_t *edx) {
    __asm__ volatile (
        "cpuid"
        : "=a"(*eax), "=b"(*ebx), "=c"(*ecx), "=d"(*edx)
        : "a"(leaf), "c"(subleaf)
    );
}

static inline uint64_t xgetbv(uint32_t index) {
    uint32_t eax, edx;
    __asm__ volatile (
        "xgetbv"
        : "=a"(eax), "=d"(edx)
        : "c"(index)
    );
    return ((uint64_t)edx << 32) | eax;
}

static inline bool has_cpuid(void) {
#if defined(__x86_64__) || defined(_M_X64)
    return true;
#else
    uint32_t eflags_before, eflags_after;
    __asm__ volatile (
        "pushfl\n\t"
        "popl %0\n\t"
        "movl %0, %1\n\t"
        "xorl $0x00200000, %0\n\t"
        "pushl %0\n\t"
        "popfl\n\t"
        "pushfl\n\t"
        "popl %0\n\t"
        "pushl %1\n\t"
        "popfl"
        : "=&r"(eflags_before), "=&r"(eflags_after)
        :
        : "cc"
    );
    return ((eflags_before ^ eflags_after) & 0x00200000) != 0;
#endif
}

// SSE系機能のビットマスクを取得
uint32_t get_sse_flags(void) {
    if (!has_cpuid()) {
        return 0;
    }

    uint32_t flags = 0;
    uint32_t eax, ebx, ecx, edx;

    cpuid(0, 0, &eax, &ebx, &ecx, &edx);
    if (eax >= 1) {
        cpuid(1, 0, &eax, &ebx, &ecx, &edx);
        if (edx & (1U << 25)) flags |= FEAT_SSE;
        if (edx & (1U << 26)) flags |= FEAT_SSE2;
        if (ecx & (1U << 0))  flags |= FEAT_SSE3;
        if (ecx & (1U << 9))  flags |= FEAT_SSSE3;
        if (ecx & (1U << 19)) flags |= FEAT_SSE4_1;
        if (ecx & (1U << 20)) flags |= FEAT_SSE4_2;
    }

    // 拡張リーフ (SSE4a)
    cpuid(0x80000000U, 0, &eax, &ebx, &ecx, &edx);
    if (eax >= 0x80000001U) {
        cpuid(0x80000001U, 0, &eax, &ebx, &ecx, &edx);
        if (ecx & (1U << 6)) flags |= FEAT_SSE4A;
    }

    return flags;
}

// AVX系機能のビットマスクを取得 (OSのXCR0有効化チェック込み)
uint32_t get_avx_flags(void) {
    if (!has_cpuid()) {
        return 0;
    }

    uint32_t eax, ebx, ecx, edx;
    cpuid(0, 0, &eax, &ebx, &ecx, &edx);
    uint32_t max_leaf = eax;
    if (max_leaf < 1) {
        return 0;
    }

    cpuid(1, 0, &eax, &ebx, &ecx, &edx);

    // OSXSAVE (ECX bit 27) が立っていない場合、XGETBV命令自体が #UD 例外になる
    bool osxsave = (ecx & (1U << 27)) != 0;
    bool cpu_avx = (ecx & (1U << 28)) != 0;
    if (!osxsave || !cpu_avx) {
        return 0;
    }

    // XCR0 で XMM(bit 1) と YMM(bit 2) の保存が有効か確認 (0x6 = 0b110)
    uint64_t xcr0 = xgetbv(0);
    if ((xcr0 & 0x6ULL) != 0x6ULL) {
        return 0;
    }

    uint32_t flags = FEAT_AVX;

    // Leaf 7, Subleaf 0: AVX2 / AVX-512 判定
    if (max_leaf >= 7) {
        cpuid(7, 0, &eax, &ebx, &ecx, &edx);

        if (ebx & (1U << 5)) {
            flags |= FEAT_AVX2;
        }

        // AVX-512F: XCR0 で opmask(bit 5), ZMM_Hi256(bit 6), Hi16_ZMM(bit 7) が有効か確認 (0xE0 = 0b11100000)
        if ((ebx & (1U << 16)) && ((xcr0 & 0xE0ULL) == 0xE0ULL)) {
            flags |= FEAT_AVX512F;
        }
    }

    return flags;
}

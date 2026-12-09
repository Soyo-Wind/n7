#pragma once

#include <stdbool.h>
#include <stdint.h>

// ============================================================================
// 1. 公開バージョン定数 (API)
// ============================================================================

typedef enum {
    SSE_VER_NONE  = 0,
    SSE_VER_1     = 10,
    SSE_VER_2     = 20,
    SSE_VER_3     = 30,
    SSE_VER_SSSE3 = 31,
    SSE_VER_4_1   = 41,
    SSE_VER_4_2   = 42,
} SseVersion;

typedef enum {
    AVX_VER_NONE = 0,
    AVX_VER_1    = 1,
    AVX_VER_2    = 2,
    AVX_VER_512  = 512,
} AvxVersion;

typedef enum {
    X86_64_VER_V1 = 1,
    X86_64_VER_V2 = 2,
    X86_64_VER_V3 = 3,
    X86_64_VER_V4 = 4,
} X86_64Version;

// ============================================================================
// 2. 内部定数 (CPUID / XCR0 ビット定義)
// ============================================================================

enum {
    EFLAGS_ID_BIT = (1U << 21),

    CPUID_FEAT_EDX_SSE     = (1U << 25),
    CPUID_FEAT_EDX_SSE2    = (1U << 26),
    CPUID_FEAT_ECX_SSE3    = (1U << 0),
    CPUID_FEAT_ECX_SSSE3   = (1U << 9),
    CPUID_FEAT_ECX_CMPXCHG16B = (1U << 13),
    CPUID_FEAT_ECX_SSE4_1  = (1U << 19),
    CPUID_FEAT_ECX_SSE4_2  = (1U << 20),
    CPUID_FEAT_ECX_OSXSAVE = (1U << 27),
    CPUID_FEAT_ECX_AVX     = (1U << 28),
    CPUID_FEAT_ECX_POPCNT  = (1U << 23),

    CPUID_FEAT_EBX_BMI1    = (1U << 3),
    CPUID_FEAT_EBX_AVX2    = (1U << 5),
    CPUID_FEAT_EBX_BMI2    = (1U << 8),
    CPUID_FEAT_EBX_AVX512F = (1U << 16),
    CPUID_FEAT_EBX_AVX512DQ = (1U << 17),
    CPUID_FEAT_EBX_AVX512CD = (1U << 28),
    CPUID_FEAT_EBX_AVX512BW = (1U << 30),
    CPUID_FEAT_EBX_AVX512VL = (1U << 31),

    CPUID_EXT_ECX_LAHF_LM = (1U << 0),
    CPUID_EXT_ECX_SSE4A   = (1U << 6),
};

enum {
    XCR0_XMM_STATE = (1ULL << 1),
    XCR0_YMM_STATE = (1ULL << 2),
    XCR0_OPMASK    = (1ULL << 5),
    XCR0_ZMM_HI256 = (1ULL << 6),
    XCR0_HI16_ZMM  = (1ULL << 7),

    XCR0_AVX_MASK    = (XCR0_XMM_STATE | XCR0_YMM_STATE),
    XCR0_AVX512_MASK = (XCR0_AVX_MASK | XCR0_OPMASK | XCR0_ZMM_HI256 | XCR0_HI16_ZMM),
};

// ============================================================================
// 3. 低レベル命令ラッパー・ヘルパー
// ============================================================================

typedef struct {
    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;
} CpuidRegs;

static inline bool has_bits_u32(uint32_t value, uint32_t mask) {
    return (value & mask) == mask;
}

static inline bool has_bits_u64(uint64_t value, uint64_t mask) {
    return (value & mask) == mask;
}

static inline bool is_cpuid_supported(void) {
#if defined(__x86_64__) || defined(_M_X64)
    return true;
#else
    uint32_t before, after;
    __asm__ volatile (
        "pushfl\n\t"
        "popl %0\n\t"
        "movl %0, %1\n\t"
        "xorl %2, %0\n\t"
        "pushl %0\n\t"
        "popfl\n\t"
        "pushfl\n\t"
        "popl %0\n\t"
        "pushl %1\n\t"
        "popfl"
        : "=&r"(before), "=&r"(after)
        : "i"(EFLAGS_ID_BIT)
        : "cc"
    );
    return ((before ^ after) & EFLAGS_ID_BIT) != 0;
#endif
}

static inline CpuidRegs call_cpuid(uint32_t leaf, uint32_t subleaf) {
    CpuidRegs regs;
    __asm__ volatile (
        "cpuid"
        : "=a"(regs.eax), "=b"(regs.ebx), "=c"(regs.ecx), "=d"(regs.edx)
        : "a"(leaf), "c"(subleaf)
    );
    return regs;
}

static inline uint64_t read_xcr0(void) {
    uint32_t eax, edx;
    __asm__ volatile (
        "xgetbv"
        : "=a"(eax), "=d"(edx)
        : "c"(0)
    );
    return ((uint64_t)edx << 32) | eax;
}

// ============================================================================
// 4. 公開バージョン取得関数
// ============================================================================

static inline int get_sse_version(void) {
    if (!is_cpuid_supported()) return SSE_VER_NONE;

    uint32_t max_basic_leaf = call_cpuid(0x00000000U, 0).eax;
    if (max_basic_leaf < 0x00000001U) return SSE_VER_NONE;

    CpuidRegs r1 = call_cpuid(0x00000001U, 0);
    if (has_bits_u32(r1.ecx, CPUID_FEAT_ECX_SSE4_2)) return SSE_VER_4_2;
    if (has_bits_u32(r1.ecx, CPUID_FEAT_ECX_SSE4_1)) return SSE_VER_4_1;
    if (has_bits_u32(r1.ecx, CPUID_FEAT_ECX_SSSE3))  return SSE_VER_SSSE3;
    if (has_bits_u32(r1.ecx, CPUID_FEAT_ECX_SSE3))   return SSE_VER_3;
    if (has_bits_u32(r1.edx, CPUID_FEAT_EDX_SSE2))   return SSE_VER_2;
    if (has_bits_u32(r1.edx, CPUID_FEAT_EDX_SSE))    return SSE_VER_1;
    return SSE_VER_NONE;
}

static inline bool has_sse4a(void) {
    if (!is_cpuid_supported()) return false;

    uint32_t max_ext_leaf = call_cpuid(0x80000000U, 0).eax;
    if (max_ext_leaf < 0x80000001U) return false;

    CpuidRegs ext1 = call_cpuid(0x80000001U, 0);
    return has_bits_u32(ext1.ecx, CPUID_EXT_ECX_SSE4A);
}

static inline int get_avx_version(void) {
    if (!is_cpuid_supported()) return AVX_VER_NONE;

    uint32_t max_basic_leaf = call_cpuid(0x00000000U, 0).eax;
    if (max_basic_leaf < 0x00000001U) return AVX_VER_NONE;

    CpuidRegs r1 = call_cpuid(0x00000001U, 0);
    if (!has_bits_u32(r1.ecx, CPUID_FEAT_ECX_OSXSAVE | CPUID_FEAT_ECX_AVX)) {
        return AVX_VER_NONE;
    }

    uint64_t xcr0 = read_xcr0();
    if (!has_bits_u64(xcr0, XCR0_AVX_MASK)) return AVX_VER_NONE;

    if (max_basic_leaf >= 0x00000007U) {
        CpuidRegs r7 = call_cpuid(0x00000007U, 0);

        if (has_bits_u32(r7.ebx, CPUID_FEAT_EBX_AVX512F) &&
            has_bits_u64(xcr0, XCR0_AVX512_MASK)) {
            return AVX_VER_512;
        }

        if (has_bits_u32(r7.ebx, CPUID_FEAT_EBX_AVX2)) {
            return AVX_VER_2;
        }
    }

    return AVX_VER_1;
}

/* Returns the highest x86-64 microarchitecture level supported by CPU and OS. */
static inline int get_x86_64_level(void) {
    if (!is_cpuid_supported()) return X86_64_VER_V1;

    uint32_t max_basic_leaf = call_cpuid(0x00000000U, 0).eax;
    if (max_basic_leaf < 0x00000001U) return X86_64_VER_V1;

    CpuidRegs r1 = call_cpuid(0x00000001U, 0);
    bool v2 = has_bits_u32(r1.edx, CPUID_FEAT_EDX_SSE2) &&
              has_bits_u32(r1.ecx, CPUID_FEAT_ECX_SSE3 |
                                   CPUID_FEAT_ECX_SSSE3 |
                                   CPUID_FEAT_ECX_CMPXCHG16B |
                                   CPUID_FEAT_ECX_SSE4_1 |
                                   CPUID_FEAT_ECX_SSE4_2 |
                                   CPUID_FEAT_ECX_POPCNT);

    /* Extended leaves have a separate maximum-leaf value; they are not
       included in the maximum basic CPUID leaf returned by leaf 0. */
    uint32_t max_extended_leaf = call_cpuid(0x80000000U, 0).eax;
    if (max_extended_leaf >= 0x80000001U) {
        CpuidRegs ext1 = call_cpuid(0x80000001U, 0);
        v2 = v2 && has_bits_u32(ext1.ecx, CPUID_EXT_ECX_LAHF_LM);
    } else {
        v2 = false;
    }

    if (!v2) return X86_64_VER_V1;

    if (max_basic_leaf < 0x00000007U) return X86_64_VER_V2;
    CpuidRegs r7 = call_cpuid(0x00000007U, 0);

    bool v3 = has_bits_u32(r1.ecx, CPUID_FEAT_ECX_OSXSAVE | CPUID_FEAT_ECX_AVX) &&
              has_bits_u32(r7.ebx, CPUID_FEAT_EBX_AVX2 | CPUID_FEAT_EBX_BMI1 |
                                   CPUID_FEAT_EBX_BMI2) &&
              has_bits_u64(read_xcr0(), XCR0_AVX_MASK);

    if (!v3) return X86_64_VER_V2;

    bool v4 = has_bits_u32(r7.ebx, CPUID_FEAT_EBX_AVX512F |
                                   CPUID_FEAT_EBX_AVX512DQ |
                                   CPUID_FEAT_EBX_AVX512CD |
                                   CPUID_FEAT_EBX_AVX512BW |
                                   CPUID_FEAT_EBX_AVX512VL) &&
              has_bits_u64(read_xcr0(), XCR0_AVX512_MASK);

    return v4 ? X86_64_VER_V4 : X86_64_VER_V3;
}

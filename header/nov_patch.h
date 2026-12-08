#pragma once

#include <stdint.h>

/* x86-64-v3 feature flags required by NOV optimized patch slots. */
#define NOV_CAP_AVX2   (1U << 0)
#define NOV_CAP_BMI1   (1U << 1)
#define NOV_CAP_BMI2   (1U << 2)
#define NOV_CAP_FMA    (1U << 3)
#define NOV_CAP_POPCNT (1U << 4)
#define NOV_CAP_MOVBE  (1U << 5)

#define NOV_CAP_X86_64_V3 (NOV_CAP_AVX2 | NOV_CAP_BMI1 | NOV_CAP_BMI2 | NOV_CAP_FMA | NOV_CAP_POPCNT)

#define NOV_PATCH_NOP 0x90U
#define NOV_PATCH_SLOT_SIZE 64U

#define NOV_PATCH_MAGIC 0x4E4F56504E504348ULL /* "NOVNPCH\0" style 64-bit marker */

/* 16-byte fixed header followed by patch_size bytes of machine code. */
typedef struct __attribute__((packed)) {
    uint32_t target_offset;
    uint32_t slot_size;
    uint32_t patch_size;
    uint32_t required_caps;
    uint8_t  code[];
} nov_patch_entry_t;

typedef struct __attribute__((packed)) {
    uint64_t magic;
    uint32_t count;
    uint32_t reserved;
} nov_patch_table_t;

#if defined(__clang__) || defined(__GNUC__)
#define NOV_PATCHABLE \
    __attribute__((aligned(NOV_PATCH_SLOT_SIZE), section(".text.nov_patchable"), used))
#else
#define NOV_PATCHABLE
#endif

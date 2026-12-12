#pragma once

#include <stdint.h>

#define NOV_CAP_AVX2   (1U << 0)
#define NOV_CAP_BMI1   (1U << 1)
#define NOV_CAP_BMI2   (1U << 2)
#define NOV_CAP_FMA    (1U << 3)
#define NOV_CAP_POPCNT (1U << 4)
#define NOV_CAP_MOVBE  (1U << 5)
#define NOV_CAP_X86_64_V2 (1U << 6)
#define NOV_CAP_X86_64_V3 (NOV_CAP_AVX2 | NOV_CAP_BMI1 | NOV_CAP_BMI2 | NOV_CAP_FMA | NOV_CAP_POPCNT)
#define NOV_CAP_X86_64_V4 (1U << 7)

#define NOV_PATCH_NOP 0x90U
#define NOV_PATCH_SLOT_SIZE 64U
#define NOV_PATCH_MAGIC 0x4E4F56504E504348ULL
#define NOV_PATCH_FORMAT_SHARED_CODE 1U
#define NOV_PATCH_FORMAT_VARIANT_IMAGES 2U
#define NOV_PATCH_FORMAT_COMPACT_VARIANT_IMAGES 3U
#define NOV_PATCH_FORMAT_FUNCTION_BLOCKS 4U
#define NOV_PATCH_IMAGE_CHUNK_SIZE 64U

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
    uint32_t format;
} nov_patch_table_t;

typedef struct __attribute__((packed)) {
    uint32_t target_offset;
    uint32_t slot_size;
    uint32_t patch_size;
    uint32_t required_caps;
    uint32_t code_offset;
} nov_patch_shared_entry_t;

typedef struct __attribute__((packed)) {
    uint32_t required_caps;
    uint32_t code_size;
    uint32_t rx_offset;
    uint32_t chunk_count;
    uint32_t chunk_map_offset;
} nov_patch_image_entry_t;

typedef struct __attribute__((packed)) {
    uint16_t required_caps;
    uint16_t code_size;
    uint16_t rx_offset;
    uint16_t chunk_count;
    uint16_t chunk_map_offset;
} nov_patch_compact_image_entry_t;

typedef struct __attribute__((packed)) {
    uint16_t size;
    uint16_t code_offset;
} nov_patch_function_block_ref_t;

#define NOV_PATCHABLE __attribute__((aligned(NOV_PATCH_SLOT_SIZE), section(".text.nov_patchable"), used))

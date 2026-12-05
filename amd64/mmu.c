#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "nov_abi.h"
#include "nov_driver_fmt.h"
#include "plat.h"

#define PTE_P   (1ULL << 0)
#define PTE_W   (1ULL << 1)
#define PTE_NX  (1ULL << 63)

#define NOV_PERM_R (1U << 0)
#define NOV_PERM_W (1U << 1)
#define NOV_PERM_X (1U << 2)

// 4KB ページテーブル用プール (低位 0x00100000〜0x00400000 の 3MB を 4KB 粒度で W^X 管理)
static uint64_t pml4[512] __attribute__((aligned(4096)));
static uint64_t pdpt[512] __attribute__((aligned(4096)));
static uint64_t pd[512]   __attribute__((aligned(4096)));
static uint64_t pt_low[2][512] __attribute__((aligned(4096))); // 0x0 〜 0x400000 (4MB分)

static void init_wx_paging(void) {
    pml4[0] = (uintptr_t)pdpt | PTE_P | PTE_W;
    pdpt[0] = (uintptr_t)pd   | PTE_P | PTE_W;

    // 先頭 4MB は 4KB ページテーブルで細かく W^X 制御
    pd[0] = (uintptr_t)pt_low[0] | PTE_P | PTE_W;
    pd[1] = (uintptr_t)pt_low[1] | PTE_P | PTE_W;

    for (size_t i = 0; i < 1024; i++) {
        pt_low[i / 512][i % 512] = (i * 0x1000ULL) | PTE_P | PTE_W;
    }

    // 4MB 以降 (ローダー・ペイロード領域) は 2MB ページでアイデンティティマップ
    for (size_t i = 2; i < 512; i++) {
        pd[i] = (i * 0x200000ULL) | PTE_P | PTE_W | (1ULL << 7);
    }

    __asm__ volatile("mov %0, %%cr3" : : "r"(pml4) : "memory");
}

void plat_map_pages(uintptr_t addr, size_t size, uint32_t perm) {
    uint64_t flags = PTE_P;
    if (perm & NOV_PERM_W)  flags |= PTE_W;
    if (!(perm & NOV_PERM_X)) flags |= PTE_NX;

    for (uintptr_t cur = addr; cur < addr + size; cur += 0x1000) {
        size_t page_idx = cur / 0x1000;
        if (page_idx < 1024) {
            pt_low[page_idx / 512][page_idx % 512] = (cur & ~0xFFFULL) | flags;
            __asm__ volatile("invlpg (%0)" : : "r"(cur) : "memory");
        }
    }
}

bool plat_verify_signature(const void *file_buf, size_t file_size, nov_tier_t *out_tier) {
    (void)file_buf; (void)file_size;
    *out_tier = NOV_TIER_OFFICIAL;
    return true;
}

void plat_memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = dst; const uint8_t *s = src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
}

void plat_memset(void *dst, int val, size_t n) {
    uint8_t *d = dst;
    for (size_t i = 0; i < n; i++) d[i] = (uint8_t)val;
}

uintptr_t plat_assign_mmio(uint64_t device_uid, size_t *out_mmio_size) {
    (void)device_uid;
    *out_mmio_size = 0;
    return 0;
}

typedef struct { const void *buf; size_t size; } nov_file_blob_t;
extern _Noreturn void nov_boot_and_jump(
    uintptr_t dram_base, uintptr_t dram_limit,
    const nov_file_blob_t *driver_files, size_t driver_count,
    uintptr_t payload_entry
);

extern const uint8_t embedded_serial_nov_start[];
extern const uint8_t embedded_serial_nov_end[];
extern void kernel_main(uintptr_t nov_mem_end, const nov_table_t *nov);

_Noreturn void amd64_boot_start(void) {
    init_wx_paging();

    nov_file_blob_t drivers[] = {
        {
            .buf  = embedded_serial_nov_start,
            .size = (size_t)(embedded_serial_nov_end - embedded_serial_nov_start)
        }
    };

    // 0x00100000 (1MB) 〜 0x00400000 (4MB) に Persistent Nov Region を構築し、
    // 高位 (0x01000000〜) に配置された kernel_main へ完全撤退ジャンプ！
    nov_boot_and_jump(
        0x00100000ULL,
        0x00400000ULL,
        drivers,
        1,
        (uintptr_t)kernel_main
    );
}

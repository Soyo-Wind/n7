#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "nov_abi.h"
#include "nov_driver_fmt.h"
#include "plat.h"

#define PTE_P  (1ULL << 0)
#define PTE_W  (1ULL << 1)
#define PTE_PS (1ULL << 7)
#define PTE_NX (1ULL << 63)
#define PTE_ADDR_MASK 0x000FFFFFFFFFF000ULL

#define NOV_PERM_R (1U << 0)
#define NOV_PERM_W (1U << 1)
#define NOV_PERM_X (1U << 2)

/* フレームバッファ (fbdev) 用 UID・デフォルト MMIO 情報 */
#define FBDEV_DEVICE_UID   0x0000000046424456ULL /* "FBDV" */
#define FBDEV_DEFAULT_ADDR 0xFD000000ULL
#define FBDEV_DEFAULT_SIZE (4ULL * 1024 * 1024)  /* 1024x768x4 = 3MB をカバーする 4MB */

/* Identity-map する範囲 (4GB = 1GB × 4) */
#define MAP_GB_COUNT 4

/* 動的に 2MB -> 4KB 分割するためのページテーブルプール (最大 32面 = 64MB分) */
#define MAX_DYNAMIC_PTS 32

static uint64_t pml4[512] __attribute__((aligned(4096)));
static uint64_t pdpt[512] __attribute__((aligned(4096)));
static uint64_t pd[MAP_GB_COUNT][512] __attribute__((aligned(4096)));
static uint64_t pt_low[2][512] __attribute__((aligned(4096)));
static uint64_t pt_pool[MAX_DYNAMIC_PTS][512] __attribute__((aligned(4096)));
static size_t pt_pool_used = 0;

static inline void arch_invlpg(uintptr_t addr) {
    __asm__ volatile("invlpg (%0)" : : "r"(addr) : "memory");
}

void plat_init_mmu(void) {
    pml4[0] = (uintptr_t)pdpt | PTE_P | PTE_W;

    /* 先頭 4GB 分の PD を PDPT に接続 */
    for (size_t gb = 0; gb < MAP_GB_COUNT; gb++) {
        pdpt[gb] = (uintptr_t)pd[gb] | PTE_P | PTE_W;
    }

    /* 先頭 4MB は最初から 4KB 粒度でマップ (最初は RW + NX で安全側に倒す) */
    pd[0][0] = (uintptr_t)pt_low[0] | PTE_P | PTE_W;
    pd[0][1] = (uintptr_t)pt_low[1] | PTE_P | PTE_W;

    for (size_t i = 0; i < 1024; i++) {
        pt_low[i / 512][i % 512] = (i * 0x1000ULL) | PTE_P | PTE_W | PTE_NX;
    }

    /* 4MB ～ 4GB は 2MB 単位。カーネルローダー(8MB)とペイロード(16MB)は実行可能にする。 */
    for (size_t gb = 0; gb < MAP_GB_COUNT; gb++) {
        size_t start_i = (gb == 0) ? 2 : 0;
        for (size_t i = start_i; i < 512; i++) {
            uintptr_t phys = (gb * 0x40000000ULL) + (i * 0x200000ULL);
            uint64_t flags = PTE_P | PTE_W | PTE_PS;

            if (gb != 0 || (i != 4 && i != 8)) {
                flags |= PTE_NX;
            }
            pd[gb][i] = phys | flags;
        }
    }

    __asm__ volatile("mov %0, %%cr3" : : "r"(pml4) : "memory");
}

/* 指定された 4KB ページに対応する PTE ポインタを取得（必要なら 2MB ページを分割） */
static uint64_t *get_or_split_pte(uintptr_t vaddr) {
    size_t pdpt_idx = (vaddr >> 30) & 0x1FF;
    size_t pd_idx   = (vaddr >> 21) & 0x1FF;
    size_t pt_idx   = (vaddr >> 12) & 0x1FF;

    /* 4GB 以上のアドレスは未サポート */
    if ((vaddr >> 32) != 0 || pdpt_idx >= MAP_GB_COUNT) {
        return NULL;
    }

    /* 先頭 4MB の場合 */
    if (pdpt_idx == 0 && pd_idx < 2) {
        return &pt_low[pd_idx][pt_idx];
    }

    uint64_t pde = pd[pdpt_idx][pd_idx];

    /* すでに 4KB ページテーブルに分割済みの場合 */
    if ((pde & PTE_P) && !(pde & PTE_PS)) {
        uint64_t *pt = (uint64_t *)(uintptr_t)(pde & PTE_ADDR_MASK);
        return &pt[pt_idx];
    }

    /* 2MB ページのままなら、プールから 1 面確保して 512 個の 4KB エントリに分割 */
    if (pt_pool_used >= MAX_DYNAMIC_PTS) {
        return NULL;
    }

    uint64_t *new_pt = pt_pool[pt_pool_used++];
    uintptr_t base_2mb = (pdpt_idx * 0x40000000ULL) + (pd_idx * 0x200000ULL);
    uint64_t inherited_flags = pde & (PTE_P | PTE_W | PTE_NX);

    for (size_t i = 0; i < 512; i++) {
        new_pt[i] = (base_2mb + i * 0x1000ULL) | inherited_flags;
    }

    /* PDE を 2MB ページから 4KB PT 参照へ切り替え */
    pd[pdpt_idx][pd_idx] = (uintptr_t)new_pt | PTE_P | PTE_W;

    /* 該当 2MB 領域の古い TLB エントリを破棄 */
    for (size_t i = 0; i < 512; i++) {
        arch_invlpg(base_2mb + i * 0x1000ULL);
    }

    return &new_pt[pt_idx];
}

bool plat_map_pages(uintptr_t addr, size_t size, uint32_t perm) {
    /* W^X 違反最終防衛線 */
    if ((perm & (NOV_PERM_W | NOV_PERM_X)) == (NOV_PERM_W | NOV_PERM_X)) {
        return false;
    }

    uint64_t flags = PTE_P;
    if (perm & NOV_PERM_W) {
        flags |= PTE_W;
    }
    if (!(perm & NOV_PERM_X)) {
        flags |= PTE_NX;
    }

    uintptr_t start = addr & ~0xFFFULL;
    uintptr_t end   = (addr + size + 0xFFFULL) & ~0xFFFULL;

    for (uintptr_t cur = start; cur < end; cur += 0x1000ULL) {
        uint64_t *pte = get_or_split_pte(cur);
        if (!pte) {
            return false;
        }
        *pte = cur | flags;
        arch_invlpg(cur);
    }

    return true;
}

bool plat_verify_signature(const void *file_buf, size_t file_size, nov_tier_t *out_tier) {
    if (!file_buf || !out_tier || file_size < sizeof(nov_drv_header_t)) {
        return false;
    }
    const nov_drv_header_t *hdr = (const nov_drv_header_t *)file_buf;
    switch (hdr->tier) {
        case NOV_TIER_OFFICIAL:
        case NOV_TIER_EDUSER:
        case NOV_TIER_NTESTED:
            *out_tier = (nov_tier_t)hdr->tier;
            break;
        default:
            return false;
    }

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
    if (device_uid == FBDEV_DEVICE_UID) {
        if (out_mmio_size) {
            *out_mmio_size = (size_t)FBDEV_DEFAULT_SIZE;
        }
        return (uintptr_t)FBDEV_DEFAULT_ADDR;
    }

    if (out_mmio_size) {
        *out_mmio_size = 0;
    }
    return 0;
}

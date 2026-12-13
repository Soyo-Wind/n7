#pragma once
/* プラットフォーム依存関数 */
extern bool      plat_map_pages(uintptr_t addr, size_t size, uint32_t perm_flags);
extern bool      plat_verify_signature(const void *file_buf, size_t file_size, nov_tier_t *out_tier);
extern void      plat_memcpy(void *dst, const void *src, size_t n);
extern void      plat_memset(void *dst, int val, size_t n);
extern uintptr_t plat_assign_mmio(uint64_t device_uid, size_t *out_mmio_size);
extern void      plat_serial_putc(char c);

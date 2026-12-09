#include <stdint.h>
#include <stddef.h>

typedef struct {
    const void *buf;
    size_t size;
} nov_file_blob_t;

extern void plat_init_mmu(void);
extern void nov_boot_and_jump(uintptr_t, uintptr_t, const nov_file_blob_t *, size_t, uintptr_t);
extern void kernel_main(uintptr_t, const void *);

/* アセンブリ側で構築済みの配列の先頭と末尾 */
extern const nov_file_blob_t embedded_drivers_start[];
extern const nov_file_blob_t embedded_drivers_end[];

#define KERNEL_PHYS_BASE 0x100000ULL
#define KERNEL_VIRT_BASE 0x40000000ULL

void amd64_boot_start(void) {
    plat_init_mmu();

    const size_t driver_count = (size_t)(embedded_drivers_end - embedded_drivers_start);

    nov_boot_and_jump(
        KERNEL_PHYS_BASE,
        KERNEL_VIRT_BASE,
        embedded_drivers_start,
        driver_count,
        (uintptr_t)kernel_main
    );
}

#include <stdint.h>
#include <stddef.h>

void amd64_boot_start(void) {
    extern void plat_init_mmu(void);
    extern void nov_boot_and_jump(uintptr_t, uintptr_t, const void *, size_t, uintptr_t);

    plat_init_mmu();

    extern char embedded_serial_nov_start[];
    extern char embedded_serial_nov_end[];

    typedef struct {
        const void *buf;
        size_t size;
    } nov_file_blob_t;

    nov_file_blob_t driver = {
        .buf = embedded_serial_nov_start,
        .size = (size_t)(embedded_serial_nov_end - embedded_serial_nov_start)
    };

    extern void kernel_main(uintptr_t, const void *);

    nov_boot_and_jump(
        0x100000,
        0x40000000,
        &driver,
        1,
        (uintptr_t)kernel_main
    );
}

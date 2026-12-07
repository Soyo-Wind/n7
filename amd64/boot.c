#include <stdint.h>
#include <stddef.h>

void amd64_boot_start(void) {
    extern void plat_init_mmu(void);
    typedef struct {
        const void *buf;
        size_t size;
    } nov_file_blob_t;
    extern void nov_boot_and_jump(uintptr_t, uintptr_t, const nov_file_blob_t *, size_t, uintptr_t);

    extern char embedded_serial_nov_start[];
    extern char embedded_serial_nov_end[];
    extern char embedded_power_nov_start[];
    extern char embedded_power_nov_end[];
    extern char embedded_display_nov_start[];
    extern char embedded_display_nov_end[];
    extern void kernel_main(uintptr_t, const void *);

    plat_init_mmu();

    const nov_file_blob_t drivers[] = {
        {
            .buf = embedded_serial_nov_start,
            .size = (size_t)(embedded_serial_nov_end - embedded_serial_nov_start)
        },
        {
            .buf = embedded_power_nov_start,
            .size = (size_t)(embedded_power_nov_end - embedded_power_nov_start)
        },
        {
            .buf = embedded_display_nov_start,
            .size = (size_t)(embedded_display_nov_end - embedded_display_nov_start)
        },
    };

    nov_boot_and_jump(0x100000, 0x40000000, drivers, 3, (uintptr_t)kernel_main);
}

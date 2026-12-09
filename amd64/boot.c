#include <stdint.h>
#include <stddef.h>

typedef struct {
    const void *buf;
    size_t size;
} nov_file_blob_t;

extern void plat_init_mmu(void);
extern void nov_boot_and_jump(uintptr_t, uintptr_t, const nov_file_blob_t *, size_t, uintptr_t);
extern void kernel_main(uintptr_t, const void *);

#define DECLARE_NOV_BLOB(name) \
    extern const char embedded_##name##_nov_start[]; \
    extern const char embedded_##name##_nov_end[]

#define NOV_BLOB_ENTRY(name) \
    { \
        .buf = embedded_##name##_nov_start, \
        .size = (size_t)(embedded_##name##_nov_end - embedded_##name##_nov_start) \
    }

#define ARRAY_SIZE(arr) (sizeof(arr) / sizeof((arr)[0]))

DECLARE_NOV_BLOB(serial);
DECLARE_NOV_BLOB(power);
DECLARE_NOV_BLOB(display);
DECLARE_NOV_BLOB(timer);

void amd64_boot_start(void) {
    plat_init_mmu();

    static const nov_file_blob_t drivers[] = {
        NOV_BLOB_ENTRY(serial),
        NOV_BLOB_ENTRY(power),
        NOV_BLOB_ENTRY(display),
        NOV_BLOB_ENTRY(timer),
    };

    nov_boot_and_jump(0x100000, 0x40000000, drivers, ARRAY_SIZE(drivers), (uintptr_t)kernel_main);
}

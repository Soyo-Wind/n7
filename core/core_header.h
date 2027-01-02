#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "nov_abi.h"
#include "nov_driver_fmt.h"
#include "plat.h"
#include "JII.h"

#define NOV_PERM_R (1U << 0)
#define NOV_PERM_W (1U << 1)
#define NOV_PERM_X (1U << 2)
#define NOV_MAX_DEVS_PER_CAT 16
#define NOV_INITIAL_STACK_SIZE (64 * 1024)

__attribute__((noreturn)) extern void arch_halt_forever(void);
extern _Noreturn void arch_trampoline_jump(uintptr_t nov_mem_end, const nov_table_t *table, uintptr_t payload_entry, uintptr_t payload_stack);

static void serial_puts(const char *s) {
    if (!s) return;
    while (*s) {
        if (*s == '\n') plat_serial_putc('\r');
        plat_serial_putc(*s++);
    }
}

static void serial_put_hex(uint64_t val) {
    static const char hex_chars[] = "0123456789ABCDEF";
    serial_puts("0x");
    bool started = false;
    for (int i = 60; i >= 0; i -= 4) {
        uint8_t nibble = (val >> i) & 0xF;
        if (nibble != 0 || started || i == 0) {
            plat_serial_putc(hex_chars[nibble]);
            started = true;
        }
    }
}

static void serial_put_dec(uint64_t val) {
    char buf[21];
    int idx = 0;
    if (val == 0) { plat_serial_putc('0'); return; }
    while (val > 0) { buf[idx++] = '0' + (val % 10); val /= 10; }
    while (idx > 0) plat_serial_putc(buf[--idx]);
}

static inline uintptr_t align_up(uintptr_t val, uintptr_t align) {
    return (val + align - 1) & ~(align - 1);
}

typedef struct { uintptr_t cursor; uintptr_t limit; } bump_alloc_t;

static uintptr_t alloc_pages(bump_alloc_t *alloc, size_t bytes, uint32_t final_perm) {
    if ((final_perm & (NOV_PERM_W | NOV_PERM_X)) == (NOV_PERM_W | NOV_PERM_X)) {
        serial_puts("alloc_pages: W^X violation rejected");
        arch_halt_forever();
        return 0;
    }
    uintptr_t start = align_up(alloc->cursor, NOV_PAGE_SIZE);
    size_t mapped_size = (size_t)align_up(bytes, NOV_PAGE_SIZE);
    if (start + mapped_size > alloc->limit) {
        serial_puts("alloc_pages: Out of memory (req="); serial_put_hex(mapped_size);
        serial_puts(", limit="); serial_put_hex(alloc->limit); serial_puts(")\n");
        return 0;
    }
    if (!plat_map_pages(start, mapped_size, NOV_PERM_R | NOV_PERM_W)) {
        serial_puts("alloc_pages: Failed to map initial RW pages");
        arch_halt_forever();
        return 0;
    }
    plat_memset((void *)start, 0, mapped_size);
    alloc->cursor = start + mapped_size;
    return start;
}

typedef struct {
    uint32_t eax;
    uint32_t ebx;
    uint32_t ecx;
    uint32_t edx;
} nov_cpuid_t;

static uint32_t nov_cpu_caps(void) {
    int level = get_x86_64_level();
    uint32_t caps = 0;

    if (level >= X86_64_VER_V2) caps |= NOV_CAP_X86_64_V2;
    if (level >= X86_64_VER_V3) caps |= NOV_CAP_X86_64_V3;
    if (level >= X86_64_VER_V4) caps |= NOV_CAP_X86_64_V4;

    return caps;
}

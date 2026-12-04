#include "nov_abi.h"

void kernel_main(uintptr_t nov_mem_end, const nov_table_t *nov) {
    // 1. check magic
    if (nov->magic != NOV_TABLE_MAGIC) {
        for (;;) { __asm__ volatile("hlt"); }
    }
    while (1) {
        __asm__ volatile("hlt");
    }
}

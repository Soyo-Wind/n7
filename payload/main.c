#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_debug.h"
#include "cpu.h"

void kernel_main(uintptr_t nov_mem_end, const nov_table_t *nov) {
    (void)nov_mem_end;
    if (nov->magic != NOV_TABLE_MAGIC) {
        arch_halt_forever();
    }

    arch_halt_forever();
}

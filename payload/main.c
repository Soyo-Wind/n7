#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_debug.h"
#include "nov_power.h"
#include "nov_irq.h"
#include "cpu.h"

void kernel_main(uintptr_t nov_mem_end, const nov_table_t *nov) {
    (void)nov_mem_end;

    if (!nov || nov->magic != NOV_TABLE_MAGIC) {
        arch_halt_forever();
    }

    /* Emit a final serial line when the debug driver is available. */
    if (nov->debug && nov->debug[0].raw && nov->debug[0].raw->rx) {
        serial_ctx_t serial = {0};
        static const char shutting[] = "NOV payload: shutting down\n";
        nov_serial_write_fn write = (nov_serial_write_fn)nov->debug[0].raw->rx;
        (void)write(&serial, shutting, sizeof(shutting) - 1);
    }

    if (!nov->power || !nov->power[0].raw || !nov->power[0].raw->rx) {
        arch_halt_forever();
    }

    nov_power_control_fn power = (nov_power_control_fn)nov->power[0].raw->rx;
    (void)power(NULL, NOV_POWER_SHUTDOWN);

    /* Power operations should not return; stay halted if a platform ignores them. */
    arch_halt_forever();
}

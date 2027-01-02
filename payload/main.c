#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_debug.h"
#include "nov_irq.h"
#include "nov_power.h"

__attribute__((noreturn)) extern void arch_halt_forever(void);

static const char hex_chars[] = "0123456789abcdef";

static size_t timer_hex(char *dst, uint64_t value) {
    char digits[16];
    size_t digit_count = 0;

    do {
        digits[digit_count++] = hex_chars[value & 0xFULL];
        value >>= 4;
    } while (value);

    dst[0] = '0';
    dst[1] = 'x';

    size_t pos = 2;
    for (size_t i = digit_count; i > 0; --i) {
        dst[pos++] = digits[i - 1];
    }

    dst[pos++] = '\n';
    return pos;
}

static void write_timer_log(nov_serial_write_fn write, serial_ctx_t *serial,
                            const char *label, uint64_t value) {
    char line[64] = "NOV payload: ";
    size_t pos = 13;

    while (*label) {
        line[pos++] = *label++;
    }

    pos += timer_hex(line + pos, value);
    (void)write(serial, line, pos);
}

void kernel_main(uintptr_t nov_mem_end, const nov_table_t *nov) {
    (void)nov_mem_end;

    if (!nov || nov->magic != NOV_TABLE_MAGIC) {
        arch_halt_forever();
    }

    nov_serial_write_fn write = NULL;
    serial_ctx_t serial = {0};

    if (nov->debug && nov->debug[0].raw && nov->debug[0].raw->rx) {
        write = (nov_serial_write_fn)nov->debug[0].raw->rx;
    }

    nov_timer_fn timer = NULL;
    nov_timer_ctx_t timer_ctx = {0};

    if (nov->irq && nov->irq[0].raw && nov->irq[0].raw->rx) {
        timer = (nov_timer_fn)nov->irq[0].raw->rx;
    }

    uint64_t start_ticks = 0;
    if (timer) {

        nov_timer_result_t start = timer(&timer_ctx, NOV_TIMER_READ_TICKS);

        if (start.status == NOV_OK) {
            start_ticks = start.value;
            if (write) {
                write_timer_log(write, &serial, "timer start_ticks=", start_ticks);
            }
        }
    }

    if (!nov->power || !nov->power[0].raw || !nov->power[0].raw->rx) {
        arch_halt_forever();
    }

    if (timer) {
        nov_timer_result_t end = timer(&timer_ctx, NOV_TIMER_READ_TICKS);
        if (end.status == NOV_OK) {
            uint64_t elapsed_ticks = (end.value >= start_ticks) ? (end.value - start_ticks) : 0;
            if (write) {
                write_timer_log(write, &serial, "timer elapsed_ticks=", elapsed_ticks);
            }
        }
    }

    if (write) {
        static const char message[] = "NOV payload: shutting down\n";
        (void)write(&serial, message, sizeof(message) - 1);
    }

    nov_power_control_fn power = (nov_power_control_fn)nov->power[0].raw->rx;
    (void)power(NULL, NOV_POWER_SHUTDOWN);

    arch_halt_forever();
}

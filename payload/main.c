#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_debug.h"
#include "nov_power.h"
#include "cpu.h"

static const char hex_chars[] = "0123456789abcdef";

typedef nov_debug_result_t (*nov_serial_write_fn)(void *, const char *, size_t);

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
                            const char *label, uint64_t cycles) {
    char line[64] = "NOV payload: ";
    size_t pos = 13;

    while (*label) {
        line[pos++] = *label++;
    }

    pos += timer_hex(line + pos, cycles);
    (void)write(serial, line, pos);
}

void kernel_main(uintptr_t nov_mem_end, const nov_table_t *nov) {
    (void)nov_mem_end;

    uint64_t start_cycles = arch_read_cycles();

    if (!nov || nov->magic != NOV_TABLE_MAGIC) {
        arch_halt_forever();
    }

    nov_serial_write_fn write = NULL;
    serial_ctx_t serial = {0};

    if (nov->debug && nov->debug[0].raw && nov->debug[0].raw->rx) {
        write = (nov_serial_write_fn)nov->debug[0].raw->rx;
        write_timer_log(write, &serial, "timer start=", start_cycles);
    }

    if (!nov->power || !nov->power[0].raw || !nov->power[0].raw->rx) {
        arch_halt_forever();
    }

    if (write) {
        uint64_t elapsed_cycles = arch_read_cycles() - start_cycles;
        write_timer_log(write, &serial, "timer elapsed=", elapsed_cycles);
    }

    if (write) {
        static const char message[] = "NOV payload: shutting down\n";
        (void)write(&serial, message, sizeof(message) - 1);
    }

    nov_power_control_fn power = (nov_power_control_fn)nov->power[0].raw->rx;
    (void)power(NULL, NOV_POWER_SHUTDOWN);

    arch_halt_forever();
}

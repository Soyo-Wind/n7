#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_debug.h"
#include "nov_irq.h"
#include "nov_power.h"
#include "nov_display.h"
#include "cpu.h"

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

static int str_eq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *b) {
        if (*a != *b) return 0;
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

static nov_fb_fn find_fbdev_driver(const nov_table_t *nov, uint64_t *out_mmio) {
    if (!nov || !nov->display) {
        return NULL;
    }

    for (size_t i = 0; i < 16; i++) {
        if (!nov->display[i].raw) {
            break;
        }
        if (str_eq(nov->display[i].raw->name, "fbdev-lfb-drv") ||
            (nov->display[i].raw->mmio != 0 && nov->display[i].raw->rx != 0)) {
            if (out_mmio) {
                *out_mmio = (uint64_t)nov->display[i].raw->mmio;
            }
            return (nov_fb_fn)nov->display[i].raw->rx;
        }
    }
    return NULL;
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

    uint64_t fb_addr = 0;
    nov_fb_fn fb_entry = find_fbdev_driver(nov, &fb_addr);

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

    if (fb_entry) {
        const uint32_t width  = 1024;
        const uint32_t height = 768;
        const uint32_t pitch  = width * 4;

        if (fb_addr == 0) {
            fb_addr = 0xFD000000ULL;
        }

        nov_fb_ctx_t fb_ctx = {
            .fb_addr     = fb_addr,
            .width       = width,
            .height      = height,
            .pitch       = pitch,
            .bpp         = 32,
            .initialized = 0,
            ._pad        = {0}
        };

        nov_fb_params_t clear_params = {
            .color = 0x001E293B
        };
        nov_fb_result_t fb_res = fb_entry(&fb_ctx, NOV_FB_CMD_CLEAR, &clear_params);

        if (fb_res.status == NOV_OK) {
            nov_fb_params_t rect_red = {
                .x     = 100,
                .y     = 100,
                .w     = 200,
                .h     = 150,
                .color = 0x00EF4444
            };
            (void)fb_entry(&fb_ctx, NOV_FB_CMD_FILL_RECT, &rect_red);

            nov_fb_params_t rect_green = {
                .x     = 160,
                .y     = 150,
                .w     = 200,
                .h     = 150,
                .color = 0x0022C55E
            };
            (void)fb_entry(&fb_ctx, NOV_FB_CMD_FILL_RECT, &rect_green);

            nov_fb_params_t dot = {
                .x     = width / 2,
                .y     = height / 2,
                .color = 0x00FFFFFF
            };
            (void)fb_entry(&fb_ctx, NOV_FB_CMD_PUT_PIXEL, &dot);

            if (write) {
                write_timer_log(write, &serial, "fbdev clear_pixels=", fb_res.pixels_written);
            }
        } else if (write) {
            write_timer_log(write, &serial, "fbdev init_err=", (uint64_t)fb_res.status);
        }
    } else if (write) {
        static const char no_fb[] = "NOV payload: no fbdev driver found\n";
        (void)write(&serial, no_fb, sizeof(no_fb) - 1);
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

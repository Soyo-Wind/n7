#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_debug.h"
#include "nov_irq.h"
#include "nov_power.h"
#include "nov_fbdev.h" // 追加: fbdev ABI ヘッダ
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

    // --- 追加: display (fbdev) ドライバの取得 ---
    nov_fb_fn fb_entry = NULL;
    if (nov->display && nov->display[0].raw && nov->display[0].raw->rx) {
        fb_entry = (nov_fb_fn)nov->display[0].raw->rx;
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

    // --- 追加: fbdev の初期化と描画テスト ---
    if (fb_entry) {
        // TODO: 環境に合わせて実際のフレームバッファ物理アドレス・解像度に変更してください
        // 例: QEMU の標準的な LFB アドレスや UEFI GOP から渡された値
        const uint64_t fb_addr = 0xFD000000ULL;
        const uint32_t width   = 1024;
        const uint32_t height  = 768;
        const uint32_t pitch   = width * 4;

        nov_fb_ctx_t fb_ctx = {
            .fb_addr     = fb_addr,
            .width       = width,
            .height      = height,
            .pitch       = pitch,
            .bpp         = 32,
            .initialized = 0,
            ._pad        = {0}
        };

        // 1. 画面全体をダークブルーでクリア (初回呼び出しで遅延初期化を実行)
        nov_fb_params_t clear_params = {
            .color = 0x001E293B
        };
        nov_fb_result_t fb_res = fb_entry(&fb_ctx, NOV_FB_CMD_CLEAR, &clear_params);

        if (fb_res.status == NOV_OK) {
            // 2. 赤い矩形を描画
            nov_fb_params_t rect_red = {
                .x     = 100,
                .y     = 100,
                .w     = 200,
                .h     = 150,
                .color = 0x00EF4444
            };
            (void)fb_entry(&fb_ctx, NOV_FB_CMD_FILL_RECT, &rect_red);

            // 3. 緑の矩形を描画
            nov_fb_params_t rect_green = {
                .x     = 160,
                .y     = 150,
                .w     = 200,
                .h     = 150,
                .color = 0x0022C55E
            };
            (void)fb_entry(&fb_ctx, NOV_FB_CMD_FILL_RECT, &rect_green);

            // 4. 画面中央に白い点を描画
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
        static const char no_fb[] = "NOV payload: no display driver found\n";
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

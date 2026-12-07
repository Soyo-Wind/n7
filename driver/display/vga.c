#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_driver_fmt.h"
#include "nov_display.h"

#define VGA_DEFAULT_COLOR 0x07 // ライトグレー文字(7) / 黒背景(0)

static inline uint16_t vga_entry(unsigned char uc, uint8_t color) {
    return (uint16_t)uc | ((uint16_t)color << 8);
}

static void vga_clear(volatile uint16_t *buf, uint8_t color) {
    const uint16_t blank = vga_entry(' ', color);
    for (size_t y = 0; y < VGA_HEIGHT; y++) {
        for (size_t x = 0; x < VGA_WIDTH; x++) {
            buf[y * VGA_WIDTH + x] = blank;
        }
    }
}

static void vga_scroll(volatile uint16_t *buf, uint8_t color) {
    for (size_t y = 1; y < VGA_HEIGHT; y++) {
        for (size_t x = 0; x < VGA_WIDTH; x++) {
            buf[(y - 1) * VGA_WIDTH + x] = buf[y * VGA_WIDTH + x];
        }
    }
    const uint16_t blank = vga_entry(' ', color);
    for (size_t x = 0; x < VGA_WIDTH; x++) {
        buf[(VGA_HEIGHT - 1) * VGA_WIDTH + x] = blank;
    }
}

static void vga_putc(vga_ctx_t *ctx, volatile uint16_t *buf, char c) {
    if (c == '\r') {
        ctx->column = 0;
        return;
    }
    if (c == '\n') {
        ctx->column = 0;
        if (++ctx->row >= VGA_HEIGHT) {
            vga_scroll(buf, ctx->color);
            ctx->row = VGA_HEIGHT - 1;
        }
        return;
    }

    buf[ctx->row * VGA_WIDTH + ctx->column] = vga_entry((unsigned char)c, ctx->color);

    if (++ctx->column >= VGA_WIDTH) {
        ctx->column = 0;
        if (++ctx->row >= VGA_HEIGHT) {
            vga_scroll(buf, ctx->color);
            ctx->row = VGA_HEIGHT - 1;
        }
    }
}

__attribute__((section(".text.rx_entry"), used))
nov_vga_result_t nov_vga_write(void *raw_ctx, const char *buf, size_t len) {
    nov_vga_result_t res;
    res.status = NOV_OK;
    res._pad = 0;
    res.bytes_written = 0;

    if (!raw_ctx || (!buf && len > 0)) {
        res.status = NOV_ERR_INVALID_ARG;
        return res;
    }

    vga_ctx_t *ctx = (vga_ctx_t *)raw_ctx;
    uintptr_t base = ctx->mmio_base ? ctx->mmio_base : (uintptr_t)VGA_DEFAULT_MMIO;
    volatile uint16_t *vga_buf = (volatile uint16_t *)base;

    if (!ctx->initialized) {
        ctx->mmio_base = base;
        if (ctx->color == 0) {
            ctx->color = VGA_DEFAULT_COLOR;
        }
        ctx->row = 0;
        ctx->column = 0;
        vga_clear(vga_buf, ctx->color);
        ctx->initialized = 1;
    }

    for (size_t i = 0; i < len; i++) {
        vga_putc(ctx, vga_buf, buf[i]);
        res.bytes_written++;
    }

    return res;
}

__attribute__((section(".nov_header"), used))
const nov_drv_header_t __nov_drv_hdr = {
    .magic       = NOV_DRV_MAGIC,
    .abi_version = NOV_ABI_VERSION,
    .category    = NOV_CAT_DISPLAY,
    .tier        = NOV_TIER_OFFICIAL,
    .code_size   = 0,
    .rx_offset   = 0,
    .ctx_size    = sizeof(vga_ctx_t),
    .device_uid  = 0x00000000000B8000ULL,
    .name        = "x86-vga-text"
};

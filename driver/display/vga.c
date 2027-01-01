#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_driver_fmt.h"
#include "nov_display.h"

#define VGA_DEFAULT_COLOR 0x07 // ライトグレー文字(7) / 黒背景(0)

static inline uint16_t vga_entry(unsigned char uc, uint8_t color) {
    return (uint16_t)uc | ((uint16_t)color << 8);
}

// BDAからWIDTH/HEIGHTを自動検出（不正な値の場合はデフォルトにフォールバック）
static void vga_detect_size(size_t *out_w, size_t *out_h) {
    *out_w = VGA_WIDTH;
    *out_h = VGA_HEIGHT;
}

static void vga_clear(vga_ctx_t *ctx, volatile uint16_t *buf, uint8_t color) {
    const uint16_t blank = vga_entry(' ', color);
    for (size_t y = 0; y < ctx->height; y++) {
        for (size_t x = 0; x < ctx->width; x++) {
            buf[y * ctx->width + x] = blank;
        }
    }
}

static void vga_scroll(vga_ctx_t *ctx, volatile uint16_t *buf, uint8_t color) {
    for (size_t y = 1; y < ctx->height; y++) {
        for (size_t x = 0; x < ctx->width; x++) {
            buf[(y - 1) * ctx->width + x] = buf[y * ctx->width + x];
        }
    }
    const uint16_t blank = vga_entry(' ', color);
    for (size_t x = 0; x < ctx->width; x++) {
        buf[(ctx->height - 1) * ctx->width + x] = blank;
    }
}

static void vga_putc(vga_ctx_t *ctx, volatile uint16_t *buf, char c) {
    if (c == '\r') {
        ctx->column = 0;
        return;
    }
    if (c == '\n') {
        ctx->column = 0;
        if (++ctx->row >= ctx->height) {
            vga_scroll(ctx, buf, ctx->color);
            ctx->row = ctx->height - 1;
        }
        return;
    }

    buf[ctx->row * ctx->width + ctx->column] = vga_entry((unsigned char)c, ctx->color);

    if (++ctx->column >= ctx->width) {
        ctx->column = 0;
        if (++ctx->row >= ctx->height) {
            vga_scroll(ctx, buf, ctx->color);
            ctx->row = ctx->height - 1;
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
    if (base < VGA_DEFAULT_MMIO || base > VGA_DEFAULT_MMIO + 4096ULL) {
        res.status = NOV_ERR_INVALID_ARG;
        return res;
    }
    volatile uint16_t *vga_buf = (volatile uint16_t *)base;

    if (!ctx->initialized) {
        ctx->mmio_base = base;
        if (ctx->color == 0) {
            ctx->color = VGA_DEFAULT_COLOR;
        }
        // 未設定(0)の場合のみBDAから自動取得
        if (ctx->width == 0 || ctx->height == 0) {
            size_t auto_w, auto_h;
            vga_detect_size(&auto_w, &auto_h);
            if (ctx->width == 0)  ctx->width  = auto_w;
            if (ctx->height == 0) ctx->height = auto_h;
        }
        ctx->row = 0;
        ctx->column = 0;
        vga_clear(ctx, vga_buf, ctx->color);
        ctx->initialized = 1;
    }

    if (ctx->width == 0 || ctx->height == 0 ||
        ctx->width > VGA_WIDTH || ctx->height > VGA_HEIGHT ||
        ctx->row >= ctx->height || ctx->column >= ctx->width ||
        ctx->width * ctx->height > 2048ULL) {
        res.status = NOV_ERR_INVALID_ARG;
        return res;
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
    .tier        = NOV_TIER_NTESTED,
    .code_size   = 0,
    .rx_offset   = 0,
    .ctx_size    = sizeof(vga_ctx_t),
    .device_uid  = 0x00000000000B8000ULL,
    .name        = "x86-vga-text"
};

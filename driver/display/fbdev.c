#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_driver_fmt.h"
#include "nov_display.h"

#define DEFAULT_FB_WIDTH  1024
#define DEFAULT_FB_HEIGHT 768
#define DEFAULT_FB_BPP    32

static inline uint64_t fb_put_pixel(const nov_fb_ctx_t *ctx, volatile uint8_t *base,
                                    uint32_t x, uint32_t y, uint32_t color) {
    if (x >= ctx->width || y >= ctx->height) {
        return 0;
    }
    volatile uint32_t *pixel =
        (volatile uint32_t *)(base + (uint64_t)y * ctx->pitch + (uint64_t)x * 4);
    *pixel = color;
    return 1;
}

static uint64_t fb_fill_rect(const nov_fb_ctx_t *ctx, volatile uint8_t *base,
                             uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t color) {
    if (x >= ctx->width || y >= ctx->height) {
        return 0;
    }
    if (x + w > ctx->width)  w = ctx->width - x;
    if (y + h > ctx->height) h = ctx->height - y;

    uint64_t count = 0;
    for (uint32_t dy = 0; dy < h; dy++) {
        volatile uint32_t *row =
            (volatile uint32_t *)(base + (uint64_t)(y + dy) * ctx->pitch + (uint64_t)x * 4);
        for (uint32_t dx = 0; dx < w; dx++) {
            row[dx] = color;
        }
        count += w;
    }
    return count;
}

__attribute__((section(".text.rx_entry"), used))
nov_fb_result_t nov_fbdev_entry(void *raw_ctx, nov_fb_cmd_t cmd, const nov_fb_params_t *params) {
    nov_fb_result_t res;
    res.status = NOV_OK;
    res._pad = 0;
    res.pixels_written = 0;

    if (!raw_ctx) {
        res.status = NOV_ERR_INVALID_ARG;
        return res;
    }

    nov_fb_ctx_t *ctx = (nov_fb_ctx_t *)raw_ctx;

    if (!ctx->initialized) {
        if (ctx->fb_addr == 0) {
            res.status = NOV_ERR_INVALID_ARG;
            return res;
        }
        if (ctx->width  == 0) ctx->width  = DEFAULT_FB_WIDTH;
        if (ctx->height == 0) ctx->height = DEFAULT_FB_HEIGHT;
        if (ctx->bpp    == 0) ctx->bpp    = DEFAULT_FB_BPP;
        if (ctx->pitch  == 0) ctx->pitch  = ctx->width * (ctx->bpp / 8);
        ctx->initialized = 1;
    }

    volatile uint8_t *base = (volatile uint8_t *)(uintptr_t)ctx->fb_addr;

    if (cmd == NOV_FB_CMD_INIT) {
        return res;
    }

    if (cmd == NOV_FB_CMD_CLEAR) {
        uint32_t color = params ? params->color : 0x00000000;
        res.pixels_written = fb_fill_rect(ctx, base, 0, 0, ctx->width, ctx->height, color);
        return res;
    }

    if (cmd == NOV_FB_CMD_PUT_PIXEL) {
        if (!params) {
            res.status = NOV_ERR_INVALID_ARG;
            return res;
        }
        res.pixels_written = fb_put_pixel(ctx, base, params->x, params->y, params->color);
        return res;
    }

    if (cmd == NOV_FB_CMD_FILL_RECT) {
        if (!params) {
            res.status = NOV_ERR_INVALID_ARG;
            return res;
        }
        res.pixels_written = fb_fill_rect(ctx, base, params->x, params->y,
                                          params->w, params->h, params->color);
        return res;
    }

    res.status = NOV_ERR_INVALID_ARG;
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
    .ctx_size    = sizeof(nov_fb_ctx_t),
    .device_uid  = 0x0000000046424456ULL,
    .name        = "fbdev-lfb-drv"
};

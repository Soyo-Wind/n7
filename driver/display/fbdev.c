// driver/display/fbdev.c
#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_driver_fmt.h"
#include "nov_fbdev.h"

// デフォルト値（ctx側が0の場合のフォールバック）
#define DEFAULT_FB_WIDTH  1024
#define DEFAULT_FB_HEIGHT 768
#define DEFAULT_FB_BPP    32

// --- 内部ヘルパー関数 (完全ステートレス) ---

static inline uint64_t fb_put_pixel(const nov_fb_ctx_t *ctx, uint32_t x, uint32_t y, uint32_t color) {
    if (x >= ctx->width || y >= ctx->height) {
        return 0;
    }
    uint32_t *pixel = (uint32_t *)(ctx->fb_addr + (uint64_t)y * ctx->pitch + (uint64_t)x * 4);
    *pixel = color;
    return 1;
}

static uint64_t fb_fill_rect(const nov_fb_ctx_t *ctx, uint32_t x, uint32_t y,
                             uint32_t w, uint32_t h, uint32_t color) {
    if (x >= ctx->width || y >= ctx->height) {
        return 0;
    }
    if (x + w > ctx->width)  w = ctx->width - x;
    if (y + h > ctx->height) h = ctx->height - y;

    uint64_t count = 0;
    for (uint32_t dy = 0; dy < h; dy++) {
        uint32_t *row = (uint32_t *)(ctx->fb_addr + (uint64_t)(y + dy) * ctx->pitch + (uint64_t)x * 4);
        for (uint32_t dx = 0; dx < w; dx++) {
            row[dx] = color;
        }
        count += w;
    }
    return count;
}

// --- エントリポイント (.text.rx_entry) ---

__attribute__((section(".text.rx_entry"), used))
nov_fb_result_t nov_fbdev_entry(void *raw_ctx, nov_fb_cmd_t cmd, const nov_fb_params_t *params) {
    nov_fb_result_t res = {
        .status         = NOV_OK,
        ._pad           = 0,
        .pixels_written = 0
    };

    if (!raw_ctx) {
        res.status = NOV_ERR_INVALID_ARG;
        return res;
    }

    nov_fb_ctx_t *ctx = (nov_fb_ctx_t *)raw_ctx;

    // 遅延初期化 (Lazy Initialization)
    if (!ctx->initialized) {
        if (ctx->fb_addr == 0) {
            // フレームバッファアドレスが未指定の場合はエラー
            res.status = NOV_ERR_INVALID_ARG;
            return res;
        }
        if (ctx->width  == 0) ctx->width  = DEFAULT_FB_WIDTH;
        if (ctx->height == 0) ctx->height = DEFAULT_FB_HEIGHT;
        if (ctx->bpp    == 0) ctx->bpp    = DEFAULT_FB_BPP;
        if (ctx->pitch  == 0) ctx->pitch  = ctx->width * (ctx->bpp / 8);

        ctx->initialized = 1;
    }

    // 描画コマンドの実行
    switch (cmd) {
        case NOV_FB_CMD_INIT:
            // 初期化完了のみ
            break;

        case NOV_FB_CMD_CLEAR: {
            uint32_t color = params ? params->color : 0x00000000;
            res.pixels_written = fb_fill_rect(ctx, 0, 0, ctx->width, ctx->height, color);
            break;
        }

        case NOV_FB_CMD_PUT_PIXEL:
            if (!params) {
                res.status = NOV_ERR_INVALID_ARG;
                break;
            }
            res.pixels_written = fb_put_pixel(ctx, params->x, params->y, params->color);
            break;

        case NOV_FB_CMD_FILL_RECT:
            if (!params) {
                res.status = NOV_ERR_INVALID_ARG;
                break;
            }
            res.pixels_written = fb_fill_rect(ctx, params->x, params->y, params->w, params->h, params->color);
            break;

        default:
            res.status = NOV_ERR_INVALID_ARG;
            break;
    }

    return res;
}

// --- 64バイト固定ヘッダ (.nov_header) ---

__attribute__((section(".nov_header"), used))
const nov_drv_header_t __nov_drv_hdr = {
    .magic       = NOV_DRV_MAGIC,
    .abi_version = NOV_ABI_VERSION,
    .category    = NOV_CAT_DISPLAY,
    .tier        = NOV_TIER_NTESTED,
    .code_size   = 0,                       // pack_nov.py が自動計算
    .rx_offset   = 0,                       // pack_nov.py が自動設定
    .ctx_size    = sizeof(nov_fb_ctx_t),
    .device_uid  = 0x0000000046424456ULL,   // "FBDV" (任意の64bit一意ID)
    .name        = "fbdev-lfb-drv"          // 23文字以内 + NULL終端
};

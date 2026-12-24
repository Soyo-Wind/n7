#pragma once
#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"

// ===== VGA ===== //

#define VGA_WIDTH  80
#define VGA_HEIGHT 25
#define VGA_DEFAULT_MMIO 0xB8000ULL

// ペイロード側が RW- 領域に確保して渡すコンテキスト (serial_ctx_t と同等の設計)
typedef struct {
    uintptr_t mmio_base;   // 0 の場合は 0xB8000 を使用
    size_t    row;
    size_t    column;
    uint8_t   color;       // 未設定(0)時はデフォルト(黒背景・白/灰文字)を使用
    uint8_t   initialized; // 初回呼び出し時に画面クリア＆初期化を行うフラグ
    uint8_t   _pad[6];
} vga_ctx_t;

// 戻り値構造体 (nov_debug_result_t と同等の設計)
typedef struct {
    nov_status_t status;
    uint32_t     _pad;
    size_t       bytes_written;
} nov_vga_result_t;

// エントリポイント関数型 (dev->rx をこれにキャストして呼ぶ)
typedef nov_vga_result_t (*nov_vga_write_fn)(void *raw_ctx, const char *buf, size_t len);

// ===== fbdev ===== //

// 描画コマンド定義
typedef enum {
    NOV_FB_CMD_INIT       = 0, // 遅延初期化のみ行う
    NOV_FB_CMD_CLEAR      = 1, // 画面全体を color で塗りつぶす
    NOV_FB_CMD_PUT_PIXEL  = 2, // (x, y) に color を描画
    NOV_FB_CMD_FILL_RECT  = 3, // (x, y, w, h) を color で塗りつぶす
} nov_fb_cmd_t;

// 呼び出し側がRW領域に確保して渡すコンテキスト構造体
typedef struct {
    uint64_t fb_addr;     // フレームバッファ物理/仮想先頭アドレス (MMIO)
    uint32_t width;       // 横解像度 (px)
    uint32_t height;      // 縦解像度 (px)
    uint32_t pitch;       // 1行あたりのバイト数 (line_length)
    uint32_t bpp;         // ビット深度 (32前提)
    uint8_t  initialized; // 遅延初期化フラグ (0=未初期化, 1=完了)
    uint8_t  _pad[7];
} nov_fb_ctx_t;

// コマンドパラメータ用構造体
typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
    uint32_t color;       // 0xAARRGGBB / 0x00RRGGBB
    uint32_t _pad;
} nov_fb_params_t;

// 戻り値構造体
typedef struct {
    nov_status_t status;
    uint32_t     _pad;
    uint64_t     pixels_written; // 書き込んだピクセル数
} nov_fb_result_t;

// エントリポイント関数ポインタ型 (第1引数は必ず void *raw_ctx)
typedef nov_fb_result_t (*nov_fb_fn)(void *raw_ctx, nov_fb_cmd_t cmd, const nov_fb_params_t *params);

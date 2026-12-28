#pragma once
#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"

#define VGA_WIDTH  80
#define VGA_HEIGHT 25
#define VGA_DEFAULT_MMIO 0xB8000ULL

// ペイロード側が RW- 領域に確保して渡すコンテキスト (serial_ctx_t と同等の設計)
typedef struct {
    uintptr_t mmio_base;   // 0 の場合は 0xB8000 を使用
    size_t    row;
    size_t    column;
    size_t width;
    size_t height;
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

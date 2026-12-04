#pragma once
#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"

#define NOV_DRV_MAGIC 0x4E4F5644525601ULL /* "NOVDRV\x01" */
#define NOV_PAGE_SIZE 4096ULL

// カテゴリ識別子 (nov_table_t の各フィールドに対応)
typedef enum {
    NOV_CAT_GRAPHIC       = 1,
    NOV_CAT_ENDE          = 2,
    NOV_CAT_NEURAL        = 3,
    NOV_CAT_FPGA          = 4,
    NOV_CAT_SIMD          = 5,
    NOV_CAT_OTHER_ACCEL   = 6,

    NOV_CAT_NVME_SSD      = 7,
    NOV_CAT_SATA_SSD      = 8,
    NOV_CAT_HDD           = 9,
    NOV_CAT_OTHER_STORAGE = 10,

    NOV_CAT_ETHERNET      = 11,
    NOV_CAT_WIFI          = 12,
    NOV_CAT_BLUETOOTH     = 13,
    NOV_CAT_OTHER_NETWORK = 14,

    NOV_CAT_KEYBOARD      = 15,
    NOV_CAT_MOUSE         = 16,
    NOV_CAT_TOUCH         = 17,
    NOV_CAT_MIDI          = 18,
    NOV_CAT_RECORD        = 19,
    NOV_CAT_OTHER_INPUT   = 20,

    NOV_CAT_DISPLAY       = 21,
    NOV_CAT_AUDIO         = 22,
    NOV_CAT_PRINTER       = 23,
    NOV_CAT_PRINTER_3D    = 24,
    NOV_CAT_OTHER_OUTPUT  = 25,

    NOV_CAT_IRQ           = 26,
    NOV_CAT_POWER         = 27,
    NOV_CAT_LAPTOP        = 28,
    NOV_CAT_DEBUG         = 29,
    NOV_CAT_CONNECT       = 30,

    NOV_CAT_USER          = 31,
    NOV_CAT_MAX           = 32
} nov_category_t;

// ストレージ上のドライババイナリ先頭ヘッダ (64 bytes, 固定長)
// この直後に純粋な PIC マシンコード (.text + .rodata) が続く。
// グローバル変数 (.data / .bss) は仕様上存在しない。
typedef struct __attribute__((packed)) {
    uint64_t magic;          /* NOV_DRV_MAGIC */
    uint32_t abi_version;    /* NOV_ABI_VERSION */
    uint32_t category;       /* nov_category_t */
    uint32_t tier;           /* nov_tier_t (署名検証後にローダーが上書き確定も可) */
    uint32_t code_size;      /* PICコード(.text+.rodata)のバイトサイズ (bssは0強制) */
    uint32_t rx_offset;      /* コード先頭から rx 関数テーブル/エントリまでのオフセット */
    uint32_t ctx_size;       /* ペイロード側が RW- 領域に確保すべき状態サイズ */
    uint64_t device_uid;     /* 対象デバイスUID */
    char     name[24];       /* ドライバ識別名 (NUL終端必須) */
} nov_drv_header_t;

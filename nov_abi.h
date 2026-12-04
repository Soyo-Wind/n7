#include <stdint.h>
#include <stddef.h>
#pragma once
#define NOV_TABLE_MAGIC 0x4E4F5654424C02ULL /* "NOVTBL\x02" */
#define NOV_ABI_VERSION 0

typedef enum {
    NOV_OK = 0,
    NOV_ERR_INVALID_ARG = -1,
    NOV_ERR_BUSY = -2,
    NOV_ERR_TIMEOUT = -3,
    NOV_ERR_IO = -4,
    NOV_ERR_UNSUPPORTED = -5,
} nov_status_t;

// 検証ステータス (Verification Tier)
typedef enum {
    NOV_TIER_OFFICIAL = 1, /* official: 公式にテスト済み */
    NOV_TIER_EDUSER = 2, /* eduser:   ユーザーによってテスト済み */
    NOV_TIER_NTESTED = 3, /* ntested:  未テスト */
} nov_tier_t;

// ドライバごとに1つ割り当てられるデバイス・ドライバ記述子 (R-- 領域)
typedef struct {
    nov_meta_t  meta;          // ドライバ単位のメタデータ(tier, device_uid, name)
    const void *rx;            // R-X 領域に配置された関数ポインタテーブル(またはディスパッチ関数)
    uintptr_t   mmio_base;     // 割り当てられたMMIOベースアドレス(不要なら0)
    size_t      mmio_size;     // MMIO領域のサイズ
    size_t      ctx_size;      // 呼び出し側(OS)がRW領域に確保すべき状態コンテキストのサイズ
} nov_raw_dev_t;

// 共通メタデータ (R: 読み取り専用)
// すべての規格配列 [0], [1], ... の先頭フィールドに配置される。
// 末尾番兵要素は rx == NULL で判定する。
typedef struct {
    uint32_t tier;       /* nov_tier_t (official / eduser / ntested) */
    uint32_t _pad;
    uint64_t device_uid; /* 同一物理デバイス由来の束を紐づけるID */
    const char *name;       /* R: 個体・ドライバ識別名 */
} nov_meta_t;

/* 1. 演算・アクセラレータ系 */
typedef struct { const nov_raw_dev_t *raw; } nov_graphic_t;
typedef struct { const nov_raw_dev_t *raw; } nov_ende_t;
typedef struct { const nov_raw_dev_t *raw; } nov_neural_t;
typedef struct { const nov_raw_dev_t *raw; } nov_fpga_t;
typedef struct { const nov_raw_dev_t *raw; } nov_simd_t;
typedef struct { const nov_raw_dev_t *raw; } nov_other_accel_t;

/* 2. ストレージ系 */
typedef struct { const nov_raw_dev_t *raw; } nov_nvme_ssd_t;
typedef struct { const nov_raw_dev_t *raw; } nov_sata_ssd_t;
typedef struct { const nov_raw_dev_t *raw; } nov_hdd_t;
typedef struct { const nov_raw_dev_t *raw; } nov_other_storage_t;

/* 3. ネットワーク系 */
typedef struct { const nov_raw_dev_t *raw; } nov_ethernet_t;
typedef struct { const nov_raw_dev_t *raw; } nov_wifi_t;
typedef struct { const nov_raw_dev_t *raw; } nov_bluetooth_t;
typedef struct { const nov_raw_dev_t *raw; } nov_other_network_t;

/* 4. 入力系 */
typedef struct { const nov_raw_dev_t *raw; } nov_keyboard_t;
typedef struct { const nov_raw_dev_t *raw; } nov_mouse_t;
typedef struct { const nov_raw_dev_t *raw; } nov_touch_t;
typedef struct { const nov_raw_dev_t *raw; } nov_midi_t;
typedef struct { const nov_raw_dev_t *raw; } nov_record_t;
typedef struct { const nov_raw_dev_t *raw; } nov_other_input_t;

/* 5. 出力系  */
typedef struct { const nov_raw_dev_t *raw; } nov_display_t;
typedef struct { const nov_raw_dev_t *raw; } nov_audio_t;
typedef struct { const nov_raw_dev_t *raw; } nov_printer_t;
typedef struct { const nov_raw_dev_t *raw; } nov_printer_3d_t;
typedef struct { const nov_raw_dev_t *raw; } nov_other_output_t;

/* 6. システム制御・基盤系 */
typedef struct { const nov_raw_dev_t *raw; } nov_irq_t;
typedef struct { const nov_raw_dev_t *raw; } nov_debug_t;
typedef struct { const nov_raw_dev_t *raw; } nov_power_t;
typedef struct { const nov_raw_dev_t *raw; } nov_laptop_t;
typedef struct { const nov_raw_dev_t *raw; } nov_connect_t;

/* 7. ユーザー定義 */
typedef struct { const nov_raw_dev_t *raw; } nov_user_t;

// 6. ルートポインタテーブル (第2引数レジスタ rsi / a1 が指す場所)
typedef struct {
    uint64_t magic;   /* NOV_TABLE_MAGIC */
    uint32_t version; /* NOV_ABI_VERSION */
    uint32_t _pad;

    /* 1. 演算・アクセラレータ系 */
    const nov_graphic_t *graphic;
    const nov_ende_t *ende;
    const nov_neural_t *neural;
    const nov_fpga_t *fpga;
    const nov_simd_t *simd;
    const nov_other_accel_t *other_accel;

    /* 2. ストレージ系 */
    const nov_nvme_ssd_t *nvme_ssd;
    const nov_sata_ssd_t *sata_ssd;
    const nov_hdd_t *hdd;
    const nov_other_storage_t *other_storage;

    /* 3. ネットワーク系 */
    const nov_ethernet_t *ethernet;
    const nov_wifi_t *wifi;
    const nov_bluetooth_t *bluetooth;
    const nov_other_network_t *other_network;

    /* 4. 入力系 */
    const nov_keyboard_t *keyboard;
    const nov_mouse_t *mouse;
    const nov_touch_t *touch;
    const nov_midi_t *midi;
    const nov_record_t *record;
    const nov_other_input_t *other_input;

    /* 5. 出力系 */
    const nov_display_t *display;
    const nov_audio_t *audio;
    const nov_printer_t *printer;
    const nov_printer_3d_t *printer_3d;
    const nov_other_output_t *other_output;

    /* 6. システム制御・基盤系 */
    const nov_irq_t *irq;
    const nov_power_t *power;
    const nov_laptop_t *laptop;
    const nov_debug_t *debug;
    const nov_connect_t *connect;

    /* 7. ユーザー定義 */
    const nov_user_t *user;
} nov_table_t;

// 7. ペイロードのエントリポイント契約（レジスタ2本のみ）
// 第1引数 (rdi / a0): nov_mem_end (Nov領域の終端アドレス)
// 第2引数 (rsi / a1): nov         (ポインタテーブルのベースアドレス)
typedef void (*nov_entry_fn)(uintptr_t nov_mem_end, const nov_table_t *nov);

#pragma once
#include "nov_driver_fmt.h"

// ドライバの先頭ヘッダを .nov_header セクションに埋め込むマクロ
// rx_symbol には公開する関数（または関数テーブル）のシンボルを渡す
#define NOV_DEFINE_DRIVER(cat_id, dev_uid, drv_name, required_ctx_sz, rx_symbol) \
    __attribute__((section(".nov_header"), used)) \
    const nov_drv_header_t __nov_drv_hdr = { \
        .magic       = NOV_DRV_MAGIC, \
        .abi_version = NOV_ABI_VERSION, \
        .category    = (cat_id), \
        .tier        = NOV_TIER_NTESTED, \
        .code_size   = 0, /* ビルド後に objcopy / パッチスクリプトで実サイズを埋める */ \
        .rx_offset   = 0, /* ビルド後にシンボルオフセットを埋める */ \
        .ctx_size    = (required_ctx_sz), \
        .device_uid  = (dev_uid), \
        .name        = (drv_name), \
    };

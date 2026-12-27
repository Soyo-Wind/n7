#pragma once
#include <stdint.h>
#include "nov_abi.h"

// pci //
/* 次のPCIデバイスを検索 */
#define NOV_PCI_CMD_FIND_NEXT  0U

/* PCI Configuration Space 32bit読み取り */
#define NOV_PCI_CMD_READ       1U

/* PCI Configuration Space 32bit書き込み */
#define NOV_PCI_CMD_WRITE      2U

/* BAR情報取得（読み取り専用） */
#define NOV_PCI_CMD_GET_BAR    3U

/* BARサイズ測定・実装状態判定 */
#define NOV_PCI_CMD_PROBE_BAR  4U

#define NOV_PCI_BAR_UNUSED       0U
#define NOV_PCI_BAR_IO           1U
#define NOV_PCI_BAR_MEM32        2U
#define NOV_PCI_BAR_MEM64        3U
#define NOV_PCI_BAR_UNSUPPORTED  4U

/* BARの実装状態が未確認 */
#define NOV_PCI_BAR_UNKNOWN  0U

/* BARが実装されている */
#define NOV_PCI_BAR_PRESENT  1U

/* BARが実装されていない */
#define NOV_PCI_BAR_ABSENT   2U

/* サイズ未測定 */
#define NOV_PCI_BAR_SIZE_UNKNOWN  0U

/* サイズとマスクが正常 */
#define NOV_PCI_BAR_SIZE_VALID    1U

/* サイズまたはマスクが不正 */
#define NOV_PCI_BAR_SIZE_INVALID  2U

/*
 * コンテキストはペイロード側のRWメモリに確保する。
 *
 * ドライバ自体はRX-onlyなので、
 * 書き換え可能なグローバル変数を持たない。
 *
 * initialized:
 *   0 = 未初期化
 *   1 = 初期化済み
 *
 * bus/device/function:
 *   PCI列挙時の現在位置
 *
 * reserved:
 *   0 = 列挙継続可能
 *   1 = 列挙終了
 */
typedef struct {
    uint8_t initialized;

    uint8_t bus;
    uint8_t device;
    uint8_t function;

    uint32_t reserved;
} nov_pci_ctx_t;

/*
 * すべてのコマンドはこの構造体を返す。
 *
 * status:
 *   NOV_OK
 *   NOV_ERR_INVALID_ARG
 *
 * value:
 *   READコマンドの32bit読み取り結果
 *
 * vendor_id/device_id:
 *   FIND_NEXTで取得したPCI ID
 *
 * bar_base:
 *   BARのベースアドレス
 *
 * bar_size:
 *   PROBE_BARで取得したBARサイズ
 *
 * bar_slots:
 *   1 = 通常BAR
 *   2 = 64bit BAR
 */
typedef struct {
    nov_status_t status;

    uint32_t value;

    uint16_t vendor_id;
    uint16_t device_id;

    uint8_t bus;
    uint8_t device;
    uint8_t function;

    uint8_t class_code;
    uint8_t subclass;
    uint8_t prog_if;

    uint8_t header_type;

    uint64_t bar_base;
    uint64_t bar_size;

    uint8_t bar_index;
    uint8_t bar_type;
    uint8_t bar_prefetchable;
    uint8_t bar_slots;

    uint8_t bar_presence;
    uint8_t bar_size_valid;

} nov_pci_result_t;

/*
 * Nov PCI Driver Entry
 *
 * raw_ctx:
 *   ペイロード側で確保したnov_pci_ctx_t
 *
 * command:
 *   NOV_PCI_CMD_*
 *
 * address:
 *   PCI Configuration Address
 *
 *   bit 23:16 = Bus
 *   bit 15:11 = Device
 *   bit 10:8  = Function
 *   bit 7:0   = Register Offset
 *
 * value:
 *   WRITE:
 *     書き込む32bit値
 *
 *   GET_BAR / PROBE_BAR:
 *     BAR index (0〜5)
 *
 *   FIND_NEXT / READ:
 *     未使用
 */
typedef nov_pci_result_t (*nov_pci_fn)(
    void *raw_ctx,
    uint32_t command,
    uint32_t address,
    uint32_t value
);

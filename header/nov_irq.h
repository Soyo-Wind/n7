#pragma once
#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_driver_fmt.h"

typedef enum {
    NOV_TIMER_NOW_NS     = 1, /* 単調増加時刻をナノ秒(ns)で取得 */
    NOV_TIMER_READ_TICKS = 2, /* 生のTSCティック数を取得 */
    NOV_TIMER_GET_FREQ   = 3, /* 確定したTSC周波数(Hz)を取得 */
} nov_timer_action_t;

/* ペイロード側(RW領域)に確保するコンテキスト */
typedef struct {
    uint8_t  initialized;
    uint8_t  invariant;     /* Invariant TSC フラグ (1: 安定, 0: 変動の可能性あり) */
    uint8_t  shift;         /* 固定小数点シフト量 */
    uint8_t  _pad;
    uint32_t mult;          /* 固定小数点乗数: ns = (ticks * mult) >> shift */
    uint64_t freq_hz;       /* キャリブレーション済み周波数 (Hz) */
    uint64_t base_ticks;    /* 初期化時点の基準TSC値 */
} nov_timer_ctx_t;

typedef struct {
    nov_status_t status;
    uint32_t     _pad;
    uint64_t     value;
} nov_timer_result_t;

typedef nov_timer_result_t (*nov_timer_fn)(void *raw_ctx, nov_timer_action_t action);

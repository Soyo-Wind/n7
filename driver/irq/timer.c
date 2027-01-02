#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_driver_fmt.h"
#include "nov_patch.h"
#include "nov_irq.h"

extern uint8_t arch_port_inb(uint16_t port);
extern void arch_port_outb(uint16_t port, uint8_t val);

/* --- CPUID ヘルパー --- */

static inline void cpuid(uint32_t leaf, uint32_t subleaf,
                         uint32_t *eax, uint32_t *ebx, uint32_t *ecx, uint32_t *edx) {
    __asm__ volatile("cpuid"
                     : "=a"(*eax), "=b"(*ebx), "=c"(*ecx), "=d"(*edx)
                     : "a"(leaf), "c"(subleaf));
}

/* --- JII バイナリパッチ対象：TSC 読み取り関数 --- */
/*
 * デフォルト (x86-64-v1): lfence + rdtsc でシリアライズして読み取る。
 * x86-64-v2 以上: JIIロード時に rdtscp を使う高速版へ機械語レベルでパッチされる。
 * 64バイトスロット (NOV_PATCH_SLOT_SIZE) 内に完全に収まるサイズにする。
 */
NOV_PATCHABLE __attribute__((noinline))
uint64_t nov_tsc_read_hw(void) {
    uint32_t lo, hi;
#if defined(NOV_TARGET_V2)
    uint32_t aux;
    __asm__ volatile("rdtscp"
                     : "=a"(lo), "=d"(hi), "=c"(aux)
                     :
                     : "memory");
    __asm__ volatile("lfence" ::: "memory");
#else
    __asm__ volatile("lfence\n\t"
                     "rdtsc"
                     : "=a"(lo), "=d"(hi)
                     :
                     : "memory");
#endif
    return ((uint64_t)hi << 32) | lo;
}

/* --- 周波数検出（CPUID Leaf 0x15/0x16 優先 -> PIT 8254 フォールバック） --- */

static uint64_t detect_freq_cpuid(uint32_t max_basic_leaf) {
    uint32_t eax, ebx, ecx, edx;

    if (max_basic_leaf >= 0x15) {
        cpuid(0x15, 0, &eax, &ebx, &ecx, &edx);
        if (eax != 0 && ebx != 0 && ecx != 0) {
            return ((uint64_t)ecx * (uint64_t)ebx) / (uint64_t)eax;
        }
    }

    if (max_basic_leaf >= 0x16) {
        cpuid(0x16, 0, &eax, &ebx, &ecx, &edx);
        uint32_t base_mhz = eax & 0xFFFF;
        if (base_mhz != 0) {
            return (uint64_t)base_mhz * 1000000ULL;
        }
    }

    return 0;
}

static uint64_t calibrate_freq_pit(void) {
    const uint32_t pit_hz = 1193182;
    const uint16_t target_ticks = 11932; /* 約 10ms */
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");

    uint8_t port61 = arch_port_inb(0x61);
    arch_port_outb(0x61, (port61 & ~0x03));
    arch_port_outb(0x43, 0xB0);
    arch_port_outb(0x42, (uint8_t)(target_ticks & 0xFF));
    arch_port_outb(0x42, (uint8_t)((target_ticks >> 8) & 0xFF));
    arch_port_outb(0x61, (port61 & ~0x02) | 0x01);

    uint64_t start = nov_tsc_read_hw();

    uint32_t timeout = 1000000;
    while (((arch_port_inb(0x61) & 0x20) == 0) && timeout--) {
        __asm__ volatile("pause");
    }
    if (timeout == 0) {
        arch_port_outb(0x61, port61);
        __asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
        return 0;
    }

    uint64_t end = nov_tsc_read_hw();

    arch_port_outb(0x61, port61);

    uint64_t elapsed_tsc = (end > start) ? (end - start) : 1;
    uint64_t freq = (elapsed_tsc * (uint64_t)pit_hz) / (uint64_t)target_ticks;
    __asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
    return freq;
}

/* --- 固定小数点乗数計算 --- */

static void calc_mult_shift(uint64_t freq_hz, uint32_t *out_mult, uint8_t *out_shift) {
    if (freq_hz == 0) {
        *out_mult = 1;
        *out_shift = 0;
        return;
    }

    for (uint8_t s = 32; s > 0; s--) {
        uint64_t numerator = 1000000000ULL << s;
        uint64_t m = (numerator + freq_hz / 2) / freq_hz;
        if (m <= 0xFFFFFFFFULL && m > 0) {
            *out_mult = (uint32_t)m;
            *out_shift = s;
            return;
        }
    }

    *out_mult = (uint32_t)(1000000000ULL / freq_hz);
    *out_shift = 0;
}

static inline uint64_t ticks_to_ns(uint64_t ticks, uint32_t mult, uint8_t shift) {
    unsigned __int128 prod = (unsigned __int128)ticks * (unsigned __int128)mult;
    uint64_t lo = (uint64_t)prod;
    uint64_t hi = (uint64_t)(prod >> 64);
    if (shift == 0) return lo;
    if (shift >= 64) return hi >> (shift - 64);
    return (lo >> shift) | (hi << (64 - shift));
}

/* --- 環境判定・初期化 --- */

static nov_status_t timer_init(nov_timer_ctx_t *ctx) {
    uint32_t eax, ebx, ecx, edx;

    cpuid(0, 0, &eax, &ebx, &ecx, &edx);
    uint32_t max_basic = eax;

    /* TSC の存在確認 (CPUID Leaf 1: EDX bit 4) */
    if (max_basic >= 1) {
        cpuid(1, 0, &eax, &ebx, &ecx, &edx);
        if ((edx & (1U << 4)) == 0) {
            return NOV_ERR_UNSUPPORTED;
        }
    } else {
        return NOV_ERR_UNSUPPORTED;
    }

    /* Invariant TSC の有無確認 (CPUID 0x80000007: EDX bit 8) */
    cpuid(0x80000000U, 0, &eax, &ebx, &ecx, &edx);
    uint32_t max_ext = eax;
    ctx->invariant = 0;
    if (max_ext >= 0x80000007U) {
        cpuid(0x80000007U, 0, &eax, &ebx, &ecx, &edx);
        if (edx & (1U << 8)) {
            ctx->invariant = 1;
        }
    }

    /* 周波数確定 (CPUID Leaf 0x15/0x16 優先 -> PIT 8254 実測フォールバック) */
    uint64_t freq = detect_freq_cpuid(max_basic);
    if (freq == 0) {
        freq = calibrate_freq_pit();
    }
    if (freq == 0) {
        return NOV_ERR_IO;
    }

    ctx->freq_hz = freq;
    calc_mult_shift(freq, &ctx->mult, &ctx->shift);
    ctx->base_ticks = nov_tsc_read_hw();
    ctx->initialized = 1;

    return NOV_OK;
}

/* --- RX エントリポイント --- */

__attribute__((section(".text.rx_entry"), used))
nov_timer_result_t nov_timer_control(void *raw_ctx, nov_timer_action_t action) {
    nov_timer_result_t res;
    res.status = NOV_OK;
    res._pad   = 0;
    res.value  = 0;

    if (!raw_ctx) {
        res.status = NOV_ERR_INVALID_ARG;
        return res;
    }

    nov_timer_ctx_t *ctx = (nov_timer_ctx_t *)raw_ctx;

    if (!ctx->initialized) {
        static uint32_t timer_init_lock;
        uint64_t flags;
        __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
        while (__atomic_exchange_n(&timer_init_lock, 1, __ATOMIC_ACQUIRE) != 0) {
            __asm__ volatile("pause");
        }
        if (!ctx->initialized) {
        nov_status_t st = timer_init(ctx);
        if (st != NOV_OK) {
            __atomic_store_n(&timer_init_lock, 0, __ATOMIC_RELEASE);
            __asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
            res.status = st;
            return res;
        }
        }
        __atomic_store_n(&timer_init_lock, 0, __ATOMIC_RELEASE);
        __asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
    }

    switch (action) {
    case NOV_TIMER_NOW_NS: {
        uint64_t now = nov_tsc_read_hw();
        uint64_t delta = (now >= ctx->base_ticks) ? (now - ctx->base_ticks) : 0;
        res.value = ticks_to_ns(delta, ctx->mult, ctx->shift);
        return res;
    }
    case NOV_TIMER_READ_TICKS:
        res.value = nov_tsc_read_hw();
        return res;
    case NOV_TIMER_GET_FREQ:
        res.value = ctx->freq_hz;
        return res;
    default:
        res.status = NOV_ERR_UNSUPPORTED;
        return res;
    }
}

/* --- Nov ドライバヘッダ --- */

__attribute__((section(".nov_header"), used))
const nov_drv_header_t __nov_drv_hdr = {
    .magic       = NOV_DRV_MAGIC,
    .abi_version = NOV_ABI_VERSION,
    .category    = NOV_CAT_IRQ,
    .tier        = NOV_TIER_NTESTED,
    .code_size   = 0,
    .rx_offset   = 0,
    .ctx_size    = sizeof(nov_timer_ctx_t),
    .device_uid  = 0x0000000000000010ULL,
    .name        = "x86-tsc-timer"
};

#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_debug.h"
#include "nov_driver_fmt.h"
#include "cpu.h"
#include "io.h"

#define COM1_PORT 0x3F8
#define UART_TX_TIMEOUT 1000000u

extern uint64_t arch_read_cycles(void);
extern void arch_cpu_relax(void);
extern uint8_t arch_port_inb(uint16_t port);
extern void arch_port_outb(uint16_t port, uint8_t val);

static uint64_t calc_elapsed_cycles(uint64_t start, uint64_t end) {
    return (end >= start) ? (end - start) : 0;
}

static int uart_port_exists(uint16_t port) {
    return arch_port_inb(port + 5) != 0xFF;
}

static int uart_init(uint16_t port) {
    if (!uart_port_exists(port))
        return -1;
    arch_port_outb(port + 1, 0x00); // disable all UART interrupts
    arch_port_outb(port + 3, 0x80); // enable DLAB
    arch_port_outb(port + 0, 0x01); // set 115200 bps (low byte)
    arch_port_outb(port + 1, 0x00); // set 115200 bps (high byte)
    arch_port_outb(port + 3, 0x03); // 8N1, disable DLAB
    arch_port_outb(port + 2, 0xC7); // enable FIFO, clear FIFO, 14-byte trigger
    arch_port_outb(port + 4, 0x03); // MCR: set DTR and RTS (OUT2/IRQ disabled)
    return 0;
}

// return value: 0 = Success, -1 = Timeout or not Detected device
static int uart_putc(uint16_t port, uint8_t ch) {
    uint32_t timeout = UART_TX_TIMEOUT;
    uint8_t lsr;

    while (timeout--) {
        lsr = arch_port_inb(port + 5);
        if (lsr == 0xFF) {
            return -1; // not exist port
        }
        if (lsr & 0x20) {
            arch_port_outb(port, ch);
            return 0;
        }
        arch_cpu_relax();
    }
    return -1; // timeout
}

__attribute__((section(".text.rx_entry"), used))
nov_debug_result_t nov_serial_write(void *raw_ctx, const char *buf, size_t len) {
    uint64_t start_cycles = arch_read_cycles();
    nov_debug_result_t res;

    res.status = NOV_OK;
    res.bytes_written = 0;
    res.elapsed_cycles = 0;

    if (!raw_ctx || (!buf && len > 0)) {
        res.status = NOV_ERR_INVALID_ARG;
        res.elapsed_cycles = calc_elapsed_cycles(start_cycles, arch_read_cycles());
        return res;
    }

    serial_ctx_t *ctx = (serial_ctx_t *)raw_ctx;
    uint16_t port = ctx->port ? ctx->port : COM1_PORT;
    static uint32_t serial_lock;
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
    uint32_t lock_timeout = UART_TX_TIMEOUT;
    while (__atomic_exchange_n(&serial_lock, 1, __ATOMIC_ACQUIRE) != 0 &&
           lock_timeout--) {
        arch_cpu_relax();
    }
    if (lock_timeout == 0) {
        __asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
        res.status = NOV_ERR_TIMEOUT;
        res.elapsed_cycles = calc_elapsed_cycles(start_cycles, arch_read_cycles());
        return res;
    }

    // 0: not init, 1: in progress, 2: inited
    uint8_t state = __atomic_load_n(&ctx->initialized, __ATOMIC_ACQUIRE);
    if (state > 2) {
        __atomic_store_n(&ctx->initialized, 0, __ATOMIC_RELEASE);
        state = 0;
    }
    if (state == 0) {
        uint8_t expected = 0;
        if (__atomic_compare_exchange_n(&ctx->initialized, &expected, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            if (uart_init(port) == 0) {
                ctx->port = port;
                __atomic_store_n(&ctx->initialized, 2, __ATOMIC_RELEASE);
            } else {
                __atomic_store_n(&ctx->initialized, 3, __ATOMIC_RELEASE);
            }
        } else {
            uint32_t wait_timeout = UART_TX_TIMEOUT;
            while (__atomic_load_n(&ctx->initialized, __ATOMIC_ACQUIRE) == 1 &&
                   wait_timeout--) {
                arch_cpu_relax();
            }
            state = __atomic_load_n(&ctx->initialized, __ATOMIC_ACQUIRE);
        }
    }
    state = __atomic_load_n(&ctx->initialized, __ATOMIC_ACQUIRE);
    if (state != 2) {
        __atomic_store_n(&serial_lock, 0, __ATOMIC_RELEASE);
        __asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
        res.status = NOV_ERR_IO;
        res.elapsed_cycles = calc_elapsed_cycles(start_cycles, arch_read_cycles());
        return res;
    }
    port = ctx->port;

    for (size_t i = 0; i < len; i++) {
        if (buf[i] == '\n') {
            if (uart_putc(port, '\r') != 0) {
                res.status = NOV_ERR_TIMEOUT;
                break;
            }
        }
        if (uart_putc(port, (uint8_t)buf[i]) != 0) {
            res.status = NOV_ERR_TIMEOUT;
            break;
        }
        res.bytes_written++;
    }
    __atomic_store_n(&serial_lock, 0, __ATOMIC_RELEASE);
    __asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");

    res.elapsed_cycles = calc_elapsed_cycles(start_cycles, arch_read_cycles());
    return res;
}

__attribute__((section(".nov_header"), used))
const nov_drv_header_t __nov_drv_hdr = {
    .magic       = NOV_DRV_MAGIC,
    .abi_version = NOV_ABI_VERSION,
    .category    = NOV_CAT_DEBUG,
    .tier        = NOV_TIER_OFFICIAL,
    .code_size   = 0,
    .rx_offset   = 0,
    .ctx_size    = sizeof(serial_ctx_t),
    .device_uid  = 0x00000000000003F8ULL,
    .name        = "x86-com1-debug"
};

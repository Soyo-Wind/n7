#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_driver_fmt.h"
#include "arch/amd64/cpu.h"
#include "arch/amd64/io.h"

#define COM1_PORT 0x3F8

typedef struct {
    nov_status_t status;
    uint32_t     _pad;
    uint64_t     bytes_written;
    uint64_t     elapsed_cycles;
} nov_debug_result_t;

typedef struct {
    uint16_t port;
    uint8_t  initialized;
    uint8_t  _pad[5];
} serial_ctx_t;

static void uart_init(uint16_t port) {
    arch_port_out8(port + 1, 0x00); // 割り込み無効化
    arch_port_out8(port + 3, 0x80); // DLAB有効化
    arch_port_out8(port + 0, 0x01); // 115200 bps (下位)
    arch_port_out8(port + 1, 0x00); // 115200 bps (上位)
    arch_port_out8(port + 3, 0x03); // 8N1
    arch_port_out8(port + 2, 0xC7); // FIFO有効化
}

static void uart_putc(uint16_t port, uint8_t ch) {
    while ((arch_port_in8(port + 5) & 0x20) == 0) {
        arch_cpu_relax();
    }
    arch_port_out8(port, ch);
}

__attribute__((section(".text.rx_entry"), used))
nov_debug_result_t nov_serial_write(void *raw_ctx, const char *buf, size_t len) {
    uint64_t start_cycles = arch_read_cycles();
    nov_debug_result_t res = {
        .status         = NOV_OK,
        .bytes_written  = 0,
        .elapsed_cycles = 0
    };

    if (!raw_ctx || (!buf && len > 0)) {
        res.status = NOV_ERR_INVALID_ARG;
        res.elapsed_cycles = arch_read_cycles() - start_cycles;
        return res;
    }

    serial_ctx_t *ctx = (serial_ctx_t *)raw_ctx;
    uint16_t port = ctx->port ? ctx->port : COM1_PORT;

    if (!ctx->initialized) {
        uart_init(port);
        ctx->port = port;
        ctx->initialized = 1;
    }

    for (size_t i = 0; i < len; i++) {
        if (buf[i] == '\n') {
            uart_putc(port, '\r');
        }
        uart_putc(port, (uint8_t)buf[i]);
        res.bytes_written++;
    }

    res.elapsed_cycles = arch_read_cycles() - start_cycles;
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

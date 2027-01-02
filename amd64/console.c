#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "nov_abi.h"
#include "plat.h"

extern uint8_t arch_port_inb(uint16_t port);
extern void arch_port_outb(uint16_t port, uint8_t val);
extern void arch_pause(void);

static void serial_init_once(void) {
    static bool initialized = false;
    if (initialized) return;
    initialized = true;

    const uint16_t COM1 = 0x3F8;
    arch_port_outb(COM1 + 1, 0x00); // 割り込み無効
    arch_port_outb(COM1 + 3, 0x80); // DLAB有効 (ボーレート設定)
    arch_port_outb(COM1 + 0, 0x01); // 115200 bps (divisor = 1)
    arch_port_outb(COM1 + 1, 0x00);
    arch_port_outb(COM1 + 3, 0x03); // 8bit, パリティなし, 1ストップビット
    arch_port_outb(COM1 + 2, 0xC7); // FIFO有効・クリア
    arch_port_outb(COM1 + 4, 0x0B); // IRQs有効, RTS/DSRセット
}

void plat_serial_putc(char c) {
    serial_init_once();

    const uint16_t COM1 = 0x3F8;
    while ((arch_port_inb(COM1 + 5) & 0x20) == 0) {
        arch_pause();
    }
    arch_port_outb(COM1, (uint8_t)c);
}

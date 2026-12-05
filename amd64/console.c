#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "nov_abi.h"
#include "plat.h"

static inline uint8_t serial_inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void serial_outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static void serial_init_once(void) {
    static bool initialized = false;
    if (initialized) return;
    initialized = true;

    const uint16_t COM1 = 0x3F8;
    serial_outb(COM1 + 1, 0x00); // 割り込み無効
    serial_outb(COM1 + 3, 0x80); // DLAB有効 (ボーレート設定)
    serial_outb(COM1 + 0, 0x01); // 115200 bps (divisor = 1)
    serial_outb(COM1 + 1, 0x00);
    serial_outb(COM1 + 3, 0x03); // 8bit, パリティなし, 1ストップビット
    serial_outb(COM1 + 2, 0xC7); // FIFO有効・クリア
    serial_outb(COM1 + 4, 0x0B); // IRQs有効, RTS/DSRセット
}

void plat_serial_putc(char c) {
    serial_init_once();

    const uint16_t COM1 = 0x3F8;
    while ((serial_inb(COM1 + 5) & 0x20) == 0) {
        __asm__ volatile ("pause");
    }
    serial_outb(COM1, (uint8_t)c);
}

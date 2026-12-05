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

/* ★ static を外して外部ファイル (nov_load.c) からリンク可能にする */
void plat_serial_putc(char c) {
    const uint16_t COM1 = 0x3F8;
    /* 送信保持レジスタが空(bit 5 == 1)になるまで待機 */
    while ((serial_inb(COM1 + 5) & 0x20) == 0) {
        __asm__ volatile ("pause");
    }
    serial_outb(COM1, (uint8_t)c);
}

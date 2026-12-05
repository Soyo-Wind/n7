#include "plat.h"

void plat_serial_putc(char c) {
    while ((inb(0x3F8 + 5) & 0x20) == 0); // 送信バッファ空き待ち
    outb(0x3F8, (uint8_t)c);
}

#pragma once
/* プラットフォーム依存関数 */
extern bool      plat_map_pages(uintptr_t addr, size_t size, uint32_t perm_flags);
extern bool      plat_verify_signature(const void *file_buf, size_t file_size, nov_tier_t *out_tier);
extern void      plat_memcpy(void *dst, const void *src, size_t n);
extern void      plat_memset(void *dst, int val, size_t n);
extern uintptr_t plat_assign_mmio(uint64_t device_uid, size_t *out_mmio_size);
extern void      plat_serial_putc(char c);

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

static void serial_puts(const char *s) {
    if (!s) return;
    while (*s) {
        if (*s == '\n') plat_serial_putc('\r');
        plat_serial_putc(*s++);
    }
}

static void serial_put_hex(uint64_t val) {
    static const char hex_chars[] = "0123456789ABCDEF";
    serial_puts("0x");
    bool started = false;
    for (int i = 60; i >= 0; i -= 4) {
        uint8_t nibble = (val >> i) & 0xF;
        if (nibble != 0 || started || i == 0) {
            plat_serial_putc(hex_chars[nibble]);
            started = true;
        }
    }
}

static void serial_put_dec(uint64_t val) {
    char buf[21];
    int idx = 0;
    if (val == 0) { plat_serial_putc('0'); return; }
    while (val > 0) { buf[idx++] = '0' + (val % 10); val /= 10; }
    while (idx > 0) plat_serial_putc(buf[--idx]);
}

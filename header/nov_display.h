#pragma once
#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"

#define VGA_WIDTH  80
#define VGA_HEIGHT 25
#define VGA_DEFAULT_MMIO 0xB8000ULL

typedef struct {
    size_t   row;
    size_t   column;
    uint8_t  color;
    uint8_t  _pad[7];
    uintptr_t mmio_base; // dev->mmio_base (通常 0xB8000) をセット
} nov_vga_ctx_t;

typedef struct {
    void         (*init)(nov_vga_ctx_t *ctx, uintptr_t mmio_base, uint8_t fg, uint8_t bg);
    void         (*set_color)(nov_vga_ctx_t *ctx, uint8_t fg, uint8_t bg);
    void         (*putentryat)(nov_vga_ctx_t *ctx, char c, uint8_t color, size_t x, size_t y);
    void         (*putc)(nov_vga_ctx_t *ctx, char c);
} nov_vga_rx_t;

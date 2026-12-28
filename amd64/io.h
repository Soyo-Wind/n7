#pragma once
#include <stdint.h>

// Port IO
static inline uint8_t arch_port_inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void arch_port_outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint16_t arch_port_inw(uint16_t port) {
    uint16_t val;
    __asm__ volatile("inw %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static inline void arch_port_outw(uint16_t port, uint16_t val) {
    __asm__ volatile("outw %0, %1" : : "a"(val), "Nd"(port));
}

static inline void arch_port_outl(uint16_t port, uint32_t value) {
    __asm__ volatile("outl %0, %1" : : "a"(value), "Nd"(port) : "memory");
}

static inline uint32_t arch_port_inl(uint16_t port) {
    uint32_t val;
    __asm__ volatile("inl %1, %0" : "=a"(val) : "Nd"(port) : "memory");
    return val;
}

// MMIO
static inline void arch_mmio_write32(uintptr_t addr, uint32_t val) {
    *(volatile uint32_t *)addr = val;
}

static inline uint32_t arch_mmio_read32(uintptr_t addr) {
    return *(const volatile uint32_t *)addr;
}

static inline void arch_mmio_write64(uintptr_t addr, uint64_t val) {
    *(volatile uint64_t *)addr = val;
}

static inline uint64_t arch_mmio_read64(uintptr_t addr) {
    return *(const volatile uint64_t *)addr;
}

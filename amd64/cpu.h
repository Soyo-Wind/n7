#pragma once
#include <stdint.h>
#include <stdbool.h>

static inline uint16_t arch_port_in16(uint16_t port) {
    uint16_t val;
    __asm__ volatile("inw %1, %0" : "=a"(val) : "Nd"(port));
    return val;
}

static inline void arch_port_out16(uint16_t port, uint16_t val) {
    __asm__ volatile("outw %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint64_t arch_read_cycles(void) {
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

static inline void arch_cpu_relax(void) {
    __asm__ volatile("pause" ::: "memory");
}

static inline void arch_memory_barrier(void) {
    __asm__ volatile("" ::: "memory");
}

__attribute__((noreturn)) static inline void arch_halt_forever(void) {
    __asm__ volatile("cli");
    while(1) __asm__ volatile("hlt");
    __builtin_unreachable();
}

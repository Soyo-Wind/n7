#pragma once
#include <stdint.h>
#include <stdbool.h>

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

static inline void arch_pause(void) {
    __asm__ volatile ("pause");
}

__attribute__((noreturn)) static inline void arch_halt_forever(void) {
    __asm__ volatile("cli");
    while(1) __asm__ volatile("hlt");
    __builtin_unreachable();
}

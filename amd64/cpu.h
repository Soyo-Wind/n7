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

__attribute__((noreturn)) static inline void arch_halt_forever(void) {
    while(1) __asm__ volatile("hlt");
}

static inline void cpuid(uint32_t leaf, uint32_t *eax, uint32_t *ebx, uint32_t *ecx, uint32_t *edx) {
    __asm__ volatile (
        "cpuid"
        : "=a"(*eax), "=b"(*ebx), "=c"(*ecx), "=d"(*edx)
        : "a"(leaf), "c"(0)
    );
}

bool is_sse_supported_by_cpu(void) {
    uint32_t eax, ebx, ecx, edx;
    cpuid(1, &eax, &ebx, &ecx, &edx);
    return (edx & (1 << 25)) != 0; // SSE1 のチェック
}

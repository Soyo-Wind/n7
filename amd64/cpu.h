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

static inline bool is_sse_active(void) {
    uint64_t cr0, cr4;
    __asm__ volatile ("mov %%cr0, %0" : "=r"(cr0));
    __asm__ volatile ("mov %%cr4, %0" : "=r"(cr4));
    // CR0.EM == 0 && CR4.OSFXSR == 1
    return ((cr0 & (1ULL << 2)) == 0) && ((cr4 & (1ULL << 9)) != 0);
}

static inline bool is_avx_active(void) {
    uint64_t cr4;
    __asm__ volatile ("mov %%cr4, %0" : "=r"(cr4));
    if ((cr4 & (1ULL << 18)) == 0) { // CR4.OSXSAVE が 0 なら無効
        return false;
    }

    uint32_t eax, edx;
    __asm__ volatile ("xgetbv" : "=a"(eax), "=d"(edx) : "c"(0));
    // XCR0のbit 1(SSE)とbit 2(AVX)が立っているか
    return (eax & 0x6) == 0x6;
}

#pragma once
#include <stdint.h>

extern uint64_t arch_read_cycles(void);
extern void arch_cpu_relax(void);
extern void arch_memory_barrier(void);
extern void arch_pause(void);
__attribute__((noreturn)) extern void arch_halt_forever(void);

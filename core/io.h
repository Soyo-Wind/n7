#pragma once
#include <stdint.h>

// Port IO
extern uint8_t arch_port_inb(uint16_t port);
extern void arch_port_outb(uint16_t port, uint8_t val);
extern uint16_t arch_port_inw(uint16_t port);
extern void arch_port_outw(uint16_t port, uint16_t val);
extern void arch_port_outl(uint16_t port, uint32_t value);
extern uint32_t arch_port_inl(uint16_t port);

// MMIO
extern void arch_mmio_write32(uintptr_t addr, uint32_t val);
extern uint32_t arch_mmio_read32(uintptr_t addr);
extern void arch_mmio_write64(uintptr_t addr, uint64_t val);
extern uint64_t arch_mmio_read64(uintptr_t addr);

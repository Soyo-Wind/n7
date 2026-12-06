#include <stdint.h>
#include "nov_abi.h"
#include "nov_power.h"
#include "io.h"

#define QEMU_DEBUG_EXIT_PORT 0xF4

static inline void cpu_halt_forever(void) {
    __asm__ volatile("cli");
    for (;;) {
        __asm__ volatile("hlt");
    }
}

static void power_off(void) {
    /* ACPI PM1a control: SLP_EN | SLP_TYP(S5), QEMU/PC-compatible fallback. */
    arch_port_out8(0x604, 0x00);
    __asm__ volatile("outw %0, %1" : : "a"((uint16_t)0x2000), "Nd"((uint16_t)0x604));

    /* Bochs/QEMU legacy shutdown port, used if ACPI did not stop the VM. */
    __asm__ volatile("outw %0, %1" : : "a"((uint16_t)0x2000), "Nd"((uint16_t)0xB004));

    /* Test harness fallback: isa-debug-exit makes QEMU exit instead of timing out. */
    __asm__ volatile("outl %0, %1" : : "a"((uint32_t)0x10), "Nd"((uint16_t)QEMU_DEBUG_EXIT_PORT));
    cpu_halt_forever();
}

static void reboot(void) {
    /* Reset via the common PCI 0xCF9 reset-control register. */
    arch_port_out8(0xCF9, 0x02);
    for (volatile unsigned i = 0; i < 10000; ++i) {
        __asm__ volatile("pause");
    }
    arch_port_out8(0xCF9, 0x06);

    /* Legacy 8042 reset fallback. */
    arch_port_out8(0x64, 0xFE);
    cpu_halt_forever();
}

__attribute__((section(".text.rx_entry"), used))
nov_status_t nov_power_control(void *ctx, nov_power_action_t action) {
    (void)ctx;
    switch (action) {
    case NOV_POWER_SHUTDOWN:
        power_off();
    case NOV_POWER_REBOOT:
        reboot();
    default:
        return NOV_ERR_UNSUPPORTED;
    }
}

__attribute__((section(".nov_header"), used))
const nov_drv_header_t __nov_drv_hdr = {
    .magic       = NOV_DRV_MAGIC,
    .abi_version = NOV_ABI_VERSION,
    .category    = NOV_CAT_POWER,
    .tier        = NOV_TIER_OFFICIAL,
    .code_size   = 0,
    .rx_offset   = 0,
    .ctx_size    = 0,
    .device_uid  = 0x0000000000000604ULL,
    .name        = "amd64-power"
};

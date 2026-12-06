#include <stdint.h>
#include "nov_abi.h"
#include "nov_power.h"
#include "nov_driver_fmt.h"
#include "io.h"

// QEMU
#define EXIT_PORT 0xF4

static inline void cpu_halt_forever(void) {
    __asm__ volatile("cli");
    for (;;) {
        __asm__ volatile("hlt");
    }
}

__attribute__((noreturn)) static void power_off(void) {
    /* QEMU ACPI S5 shutdown (0x604, i440fx). */
    __asm__ volatile("outw %0, %1" : : "a"((uint16_t)0x2000), "Nd"((uint16_t)0x604));

    /* Bochs/QEMU legacy shutdown fallback. */
    __asm__ volatile("outw %0, %1" : : "a"((uint16_t)0x2000), "Nd"((uint16_t)0xB004));

    /* isa-debug-exit: clean GitHub Actions completion. */
    __asm__ volatile("outl %0, %1" : : "a"((uint32_t)0x10), "Nd"((uint16_t)EXIT_PORT));
    cpu_halt_forever();
    __builtin_unreachable();
}

__attribute__((noreturn)) static void reboot(void) {
    arch_port_out8(0xCF9, 0x02);
    for (volatile unsigned i = 0; i < 10000; ++i) {
        __asm__ volatile("pause");
    }
    arch_port_out8(0xCF9, 0x06);

    arch_port_out8(0x64, 0xFE);
    cpu_halt_forever();
    __builtin_unreachable();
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

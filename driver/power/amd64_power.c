#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_power.h"
#include "nov_driver_fmt.h"
#include "acpi.h"

#define QEMU_PORT 0xF4

extern uint8_t arch_port_inb(uint16_t port);
extern void arch_port_outb(uint16_t port, uint8_t val);
extern uint16_t arch_port_inw(uint16_t port);
extern void arch_port_outw(uint16_t port, uint16_t val);
extern void arch_port_outl(uint16_t port, uint32_t value);
extern uint32_t arch_port_inl(uint16_t port);
extern void arch_pause(void);
__attribute__((noreturn)) extern void arch_halt_forever(void);

static int running_in_hypervisor(void) {
    uint32_t eax, ebx, ecx, edx;
    __asm__ volatile("cpuid"
                     : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                     : "a"(1), "c"(0));
    return (ecx & (1U << 31)) != 0;
}

static void acpi_hardware_poweroff(void) {
    const acpi_rsdp_t *rsdp = acpi_find_rsdp();
    if (!rsdp) return;
    const acpi_fadt_t *fadt = (const acpi_fadt_t *)acpi_find_table(rsdp, "FACP");
    if (!fadt) return;

    // DSDT アドレスの解決 (ACPI 2.0+ の X_DSDT を優先)
    uint64_t dsdt_phys = 0;
    if (fadt->header.revision >= 2 &&
        fadt->header.length >= offsetof(acpi_fadt_t, x_dsdt) + sizeof(uint64_t) &&
        fadt->x_dsdt != 0) {
        dsdt_phys = fadt->x_dsdt;
    } else {
        dsdt_phys = fadt->dsdt;
    }
    if (dsdt_phys == 0) return;

    const acpi_sdt_header_t *dsdt = (const acpi_sdt_header_t *)PHYS_TO_VIRT(dsdt_phys);
    uint16_t slp_typa = 0, slp_typb = 0;
    if (acpi_parse_s5_from_aml(dsdt, &slp_typa, &slp_typb) != 0) return;

    // PM1a_CNT_BLK / PM1b_CNT_BLK の解決 (System I/O 空間)
    uint16_t pm1a_cnt = (uint16_t)fadt->pm1a_control_block;
    uint16_t pm1b_cnt = (uint16_t)fadt->pm1b_control_block;

    if (fadt->header.revision >= 2 &&
        fadt->header.length >= offsetof(acpi_fadt_t, x_pm1b_control_block) + sizeof(acpi_gas_t)) {
        if (fadt->x_pm1a_control_block.address_space_id == 1 && fadt->x_pm1a_control_block.address != 0) {
            pm1a_cnt = (uint16_t)fadt->x_pm1a_control_block.address;
        }
        if (fadt->x_pm1b_control_block.address_space_id == 1 && fadt->x_pm1b_control_block.address != 0) {
            pm1b_cnt = (uint16_t)fadt->x_pm1b_control_block.address;
        }
    }
    if (pm1a_cnt == 0) return;

    // レガシーモードなら ACPI モードを有効化 (SCI_EN = bit 0)
    if (fadt->smi_command_port != 0 && fadt->acpi_enable != 0) {
        if ((arch_port_inw(pm1a_cnt) & 1) == 0) {
            arch_port_outb((uint16_t)fadt->smi_command_port, fadt->acpi_enable);
            for (volatile unsigned i = 0; i < 1000000; ++i) {
                if ((arch_port_inw(pm1a_cnt) & 1) != 0) break;
                __asm__ volatile("pause");
            }
        }
    }

    // 割り込みを禁止して S5 ステートへ移行
    __asm__ volatile("cli");
    uint16_t pm1a_value = arch_port_inw(pm1a_cnt);
    pm1a_value &= (uint16_t)~((0x7U << 10) | ACPI_SLP_EN);
    pm1a_value |= (uint16_t)(((slp_typa & 0x7) << 10) | ACPI_SLP_EN);
    arch_port_outw(pm1a_cnt, pm1a_value);
    if (pm1b_cnt != 0) {
        uint16_t pm1b_value = arch_port_inw(pm1b_cnt);
        pm1b_value &= (uint16_t)~((0x7U << 10) | ACPI_SLP_EN);
        pm1b_value |= (uint16_t)(((slp_typb & 0x7) << 10) | ACPI_SLP_EN);
        arch_port_outw(pm1b_cnt, pm1b_value);
    }

    for (volatile unsigned i = 0; i < 1000000; ++i) {
        arch_pause();
    }
}

static void acpi_hardware_reboot(void) {
    const acpi_rsdp_t *rsdp = acpi_find_rsdp();
    if (!rsdp) return;
    const acpi_fadt_t *fadt = (const acpi_fadt_t *)acpi_find_table(rsdp, "FACP");
    if (!fadt) return;

    if ((fadt->flags & ACPI_FADT_RESET_REG_SUP) &&
        fadt->header.length >= offsetof(acpi_fadt_t, reset_value) + sizeof(uint8_t) &&
        fadt->reset_reg.address != 0) {
        if (fadt->reset_reg.address_space_id == 1) {
            arch_port_outb((uint16_t)fadt->reset_reg.address, fadt->reset_value);
        } else if (fadt->reset_reg.address_space_id == 0) {
            *(volatile uint8_t *)(uintptr_t)fadt->reset_reg.address = fadt->reset_value;
        } else if (fadt->reset_reg.address_space_id == 2) {
            uint64_t addr = fadt->reset_reg.address;
            uint8_t bus = (uint8_t)((addr >> 16) & 0xFF);
            uint8_t device = (uint8_t)((addr >> 11) & 0x1F);
            uint8_t function = (uint8_t)((addr >> 8) & 0x07);
            uint8_t offset = (uint8_t)(addr & 0xFC);
            uint32_t cfg = 0x80000000U | ((uint32_t)bus << 16) |
                           ((uint32_t)device << 11) | ((uint32_t)function << 8) | offset;
            arch_port_outl(0xCF8, cfg);
            arch_port_outl(0xCFC, fadt->reset_value);
        }
        for (volatile unsigned i = 0; i < 100000; ++i) {
            arch_pause();
        }
    }
}

__attribute__((noreturn)) static void power_off(void) {
    /* 1. 実機 & ACPI準拠エミュレータ向けシャットダウン */
    acpi_hardware_poweroff();

    if (running_in_hypervisor()) {
        /* 2. QEMU ACPI S5 shutdown fallback (0x604, i440fx). */
        arch_port_outw(0x604, 0x2000);

        /* 3. Bochs/QEMU legacy shutdown fallback. */
        arch_port_outw(0xB004, 0x2000);

        /* 4. isa-debug-exit: clean GitHub Actions completion. */
        __asm__ volatile("outl %0, %1" : : "a"((uint32_t)0x10), "Nd"((uint16_t)QEMU_PORT));
    }
    arch_halt_forever();
}

__attribute__((noreturn)) static void reboot(void) {
    __asm__ volatile("cli");
    /* 1. 実機向け ACPI Reset Register */
    acpi_hardware_reboot();

    /* 2. PCI Reset Control Register (0xCF9) */
    arch_port_outb(0xCF9, 0x02);
    for (volatile unsigned i = 0; i < 10000; ++i) {
        arch_pause();
    }
    arch_port_outb(0xCF9, 0x06);

    /* 3. 8042 Keyboard Controller Reset (0x64) */
    for (uint32_t i = 0; i < 1000000U; i++) {
        if ((arch_port_inb(0x64) & 0x02) == 0)
            break;
        arch_pause();
    }
    arch_port_outb(0x64, 0xFE);
    arch_halt_forever();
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
    .tier        = NOV_TIER_NTESTED,
    .code_size   = 0,
    .rx_offset   = 0,
    .ctx_size    = 0,
    .device_uid  = 0x0000000000000604ULL,
    .name        = "amd64-power"
};

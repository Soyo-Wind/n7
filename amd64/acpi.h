#include <stdint.h>
#include <stddef.h>
#pragma once

#ifndef PHYS_TO_VIRT
#define PHYS_TO_VIRT(phys) ((void *)(uintptr_t)(phys))
#endif

#ifndef EXPLICIT_RSDP_PHYS
#define EXPLICIT_RSDP_PHYS 0ULL
#endif

typedef struct __attribute__((packed)) {
    char     signature[8];
    uint8_t  checksum;
    char     oem_id[6];
    uint8_t  revision;
    uint32_t rsdt_address;
    // ACPI 2.0+ (revision >= 2)
    uint32_t length;
    uint64_t xsdt_address;
    uint8_t  extended_checksum;
    uint8_t  reserved[3];
} acpi_rsdp_t;

typedef struct __attribute__((packed)) {
    char     signature[4];
    uint32_t length;
    uint8_t  revision;
    uint8_t  checksum;
    char     oem_id[6];
    char     oem_table_id[8];
    uint32_t oem_revision;
    uint32_t creator_id;
    uint32_t creator_revision;
} acpi_sdt_header_t;

typedef struct __attribute__((packed)) {
    uint8_t  address_space_id; // 0: System Memory, 1: System I/O
    uint8_t  register_bit_width;
    uint8_t  register_bit_offset;
    uint8_t  access_size;
    uint64_t address;
} acpi_gas_t;

typedef struct __attribute__((packed)) {
    acpi_sdt_header_t header;
    uint32_t firmware_ctrl;
    uint32_t dsdt;
    uint8_t  reserved;
    uint8_t  preferred_pm_profile;
    uint16_t sci_interrupt;
    uint32_t smi_command_port;
    uint8_t  acpi_enable;
    uint8_t  acpi_disable;
    uint8_t  s4bios_req;
    uint8_t  pstate_control;
    uint32_t pm1a_event_block;
    uint32_t pm1b_event_block;
    uint32_t pm1a_control_block;
    uint32_t pm1b_control_block;
    uint32_t pm2_control_block;
    uint32_t pm_timer_block;
    uint32_t gpe0_block;
    uint32_t gpe1_block;
    uint8_t  pm1_event_length;
    uint8_t  pm1_control_length;
    uint8_t  pm2_control_length;
    uint8_t  pm_timer_length;
    uint8_t  gpe0_length;
    uint8_t  gpe1_length;
    uint8_t  gpe1_base;
    uint8_t  cstate_control;
    uint16_t worst_c2_latency;
    uint16_t worst_c3_latency;
    uint16_t flush_size;
    uint16_t flush_stride;
    uint8_t  duty_offset;
    uint8_t  duty_width;
    uint8_t  day_alarm;
    uint8_t  month_alarm;
    uint8_t  century;
    uint16_t boot_architecture_flags;
    uint8_t  reserved2;
    uint32_t flags;
    acpi_gas_t reset_reg;
    uint8_t  reset_value;
    uint16_t arm_boot_arch;
    uint8_t  fadt_minor_version;
    // ACPI 2.0+ 拡張64ビットフィールド
    uint64_t x_firmware_ctrl;
    uint64_t x_dsdt;
    acpi_gas_t x_pm1a_event_block;
    acpi_gas_t x_pm1b_event_block;
    acpi_gas_t x_pm1a_control_block;
    acpi_gas_t x_pm1b_control_block;
} acpi_fadt_t;

// FADT フラグ定数
#define ACPI_FADT_RESET_REG_SUP (1U << 10)
#define ACPI_SLP_EN             (1U << 13)

static inline int acpi_mem_eq4(const char *a, const char *b) {
    return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3];
}

static inline int acpi_checksum_ok(const void *ptr, size_t len) {
    const uint8_t *p = (const uint8_t *)ptr;
    uint8_t sum = 0;
    for (size_t i = 0; i < len; i++) {
        sum = (uint8_t)(sum + p[i]);
    }
    return sum == 0;
}

static inline const acpi_rsdp_t *acpi_scan_rsdp_range(uintptr_t start_phys, uintptr_t end_phys) {
    for (uintptr_t addr = start_phys; addr < end_phys; addr += 16) {
        const acpi_rsdp_t *rsdp = (const acpi_rsdp_t *)PHYS_TO_VIRT(addr);
        if (rsdp->signature[0] == 'R' && rsdp->signature[1] == 'S' &&
            rsdp->signature[2] == 'D' && rsdp->signature[3] == ' ' &&
            rsdp->signature[4] == 'P' && rsdp->signature[5] == 'T' &&
            rsdp->signature[6] == 'R' && rsdp->signature[7] == ' ') {
            if (!acpi_checksum_ok(rsdp, 20)) continue;
            if (rsdp->revision >= 2 && rsdp->length >= sizeof(acpi_rsdp_t)) {
                if (!acpi_checksum_ok(rsdp, rsdp->length)) continue;
            }
            return rsdp;
        }
    }
    return NULL;
}

static inline const acpi_rsdp_t *acpi_find_rsdp(void) {
    if (EXPLICIT_RSDP_PHYS != 0ULL) {
        return (const acpi_rsdp_t *)PHYS_TO_VIRT(EXPLICIT_RSDP_PHYS);
    }

    // 1. EBDA (Extended BIOS Data Area) の先頭 1KB を探索
    uint16_t ebda_seg = *(const uint16_t *)PHYS_TO_VIRT(0x040E);
    uintptr_t ebda_phys = ((uintptr_t)ebda_seg) << 4;
    if (ebda_phys >= 0x80000 && ebda_phys < 0xA0000) {
        const acpi_rsdp_t *rsdp = acpi_scan_rsdp_range(ebda_phys, ebda_phys + 0x400);
        if (rsdp) return rsdp;
    }

    // 2. メインBIOS領域 (0xE0000 - 0xFFFFF) を探索
    return acpi_scan_rsdp_range(0x000E0000, 0x00100000);
}

static inline const acpi_sdt_header_t *acpi_find_table(const acpi_rsdp_t *rsdp, const char sig[4]) {
    if (!rsdp) return NULL;

    if (rsdp->revision >= 2 && rsdp->xsdt_address != 0) {
        const acpi_sdt_header_t *xsdt = (const acpi_sdt_header_t *)PHYS_TO_VIRT(rsdp->xsdt_address);
        if (xsdt && acpi_mem_eq4(xsdt->signature, "XSDT") && acpi_checksum_ok(xsdt, xsdt->length)) {
            size_t entries = (xsdt->length - sizeof(acpi_sdt_header_t)) / sizeof(uint64_t);
            const uint64_t *ptrs = (const uint64_t *)((const uint8_t *)xsdt + sizeof(acpi_sdt_header_t));
            for (size_t i = 0; i < entries; i++) {
                if (ptrs[i] == 0) continue;
                const acpi_sdt_header_t *tbl = (const acpi_sdt_header_t *)PHYS_TO_VIRT(ptrs[i]);
                if (tbl && acpi_mem_eq4(tbl->signature, sig) && acpi_checksum_ok(tbl, tbl->length)) {
                    return tbl;
                }
            }
        }
    }

    if (rsdp->rsdt_address != 0) {
        const acpi_sdt_header_t *rsdt = (const acpi_sdt_header_t *)PHYS_TO_VIRT(rsdp->rsdt_address);
        if (rsdt && acpi_mem_eq4(rsdt->signature, "RSDT") && acpi_checksum_ok(rsdt, rsdt->length)) {
            size_t entries = (rsdt->length - sizeof(acpi_sdt_header_t)) / sizeof(uint32_t);
            const uint32_t *ptrs = (const uint32_t *)((const uint8_t *)rsdt + sizeof(acpi_sdt_header_t));
            for (size_t i = 0; i < entries; i++) {
                if (ptrs[i] == 0) continue;
                const acpi_sdt_header_t *tbl = (const acpi_sdt_header_t *)PHYS_TO_VIRT(ptrs[i]);
                if (tbl && acpi_mem_eq4(tbl->signature, sig) && acpi_checksum_ok(tbl, tbl->length)) {
                    return tbl;
                }
            }
        }
    }
    return NULL;
}

static inline int acpi_parse_s5_from_aml(const acpi_sdt_header_t *table, uint16_t *slp_typa, uint16_t *slp_typb) {
    if (!table || table->length <= sizeof(acpi_sdt_header_t) + 8) return -1;

    const uint8_t *data = (const uint8_t *)table;
    uint32_t len = table->length;

    for (uint32_t i = sizeof(acpi_sdt_header_t); i < len - 8; i++) {
        if (acpi_mem_eq4((const char *)&data[i], "_S5_")) {
            int valid_prefix = (data[i - 1] == 0x08) ||
                               (i >= 2 && data[i - 2] == 0x08 && data[i - 1] == '\\');
            if (!valid_prefix) continue;

            const uint8_t *pkg = &data[i + 4];
            const uint8_t *end = data + len;

            if (pkg >= end || *pkg != 0x12) continue; // PackageOp (0x12)
            pkg++;

            if (pkg >= end) continue;
            uint8_t pkg_len_bytes = (*pkg >> 6) + 1;
            pkg += pkg_len_bytes;

            if (pkg >= end) continue;
            pkg++; // NumElements

            if (pkg < end && *pkg == 0x0A) pkg++; // BytePrefix
            if (pkg >= end) continue;
            *slp_typa = *pkg++;

            if (pkg < end && *pkg == 0x0A) pkg++; // BytePrefix
            if (pkg >= end) continue;
            *slp_typb = *pkg;

            return 0;
        }
    }
    return -1;
}

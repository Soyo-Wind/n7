#include <stdint.h>
#include <stddef.h>

#include "nov_abi.h"
#include "nov_driver_fmt.h"
#include "nov_connect.h"

#define PCI_CONFIG_ADDRESS 0xCF8
#define PCI_CONFIG_DATA    0xCFC

extern uint16_t arch_port_inw(uint16_t port);
extern void arch_port_outw(uint16_t port, uint16_t val);
extern void arch_port_outl(uint16_t port, uint32_t value);
extern uint32_t arch_port_inl(uint16_t port);

static uint32_t pci_spinlock;

static inline uint64_t pci_lock(void) {
    uint64_t flags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
    while (__atomic_exchange_n(&pci_spinlock, 1, __ATOMIC_ACQUIRE) != 0) {
        __asm__ volatile("pause");
    }
    return flags;
}

static inline void pci_unlock(uint64_t flags) {
    __atomic_store_n(&pci_spinlock, 0, __ATOMIC_RELEASE);
    __asm__ volatile("pushq %0; popfq" :: "r"(flags) : "memory", "cc");
}

static inline uint32_t pci_config_address(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
) {
    return 0x80000000U |
        ((uint32_t)bus << 16) |
        ((uint32_t)device << 11) |
        ((uint32_t)function << 8) |
        ((uint32_t)offset & 0xFCU);
}
        
static uint16_t pci_read16(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
) {
    uint64_t flags = pci_lock();
    uint32_t address = pci_config_address(
        bus, device, function, offset
    );

    arch_port_outl(PCI_CONFIG_ADDRESS, address);

    uint16_t value = arch_port_inw(
        PCI_CONFIG_DATA + (offset & 2U)
    );
    pci_unlock(flags);
    return value;
}

static void pci_write16(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset,
    uint16_t value
) {
    uint64_t flags = pci_lock();
    uint32_t address = pci_config_address(
        bus, device, function, offset
    );

    arch_port_outl(PCI_CONFIG_ADDRESS, address);

    arch_port_outw(
        PCI_CONFIG_DATA + (offset & 2U),
        value
    );
    pci_unlock(flags);
}

static uint32_t pci_read32(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
) {
    uint64_t flags = pci_lock();
    uint32_t address = pci_config_address(
        bus, device, function, offset
    );

    arch_port_outl(PCI_CONFIG_ADDRESS, address);

    uint32_t value = arch_port_inl(PCI_CONFIG_DATA);
    pci_unlock(flags);
    return value;
}

static void pci_write32(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset,
    uint32_t value
) {
    uint64_t flags = pci_lock();
    uint32_t address = pci_config_address(
        bus, device, function, offset
    );

    arch_port_outl(PCI_CONFIG_ADDRESS, address);
    arch_port_outl(PCI_CONFIG_DATA, value);
    pci_unlock(flags);
}

static void pci_fill_result(
    nov_pci_result_t *res,
    uint8_t bus,
    uint8_t device,
    uint8_t function
) {
    uint32_t id = pci_read32(
        bus, device, function, 0x00
    );

    uint32_t class_reg = pci_read32(
        bus, device, function, 0x08
    );

    uint32_t header = pci_read32(
        bus, device, function, 0x0C
    );

    res->vendor_id = (uint16_t)(id & 0xFFFFU);
    res->device_id = (uint16_t)(id >> 16);

    res->bus = bus;
    res->device = device;
    res->function = function;

    res->class_code = (uint8_t)(class_reg >> 24);
    res->subclass = (uint8_t)(class_reg >> 16);
    res->prog_if = (uint8_t)(class_reg >> 8);

    res->header_type = (uint8_t)(header >> 16);
}

static int pci_find_next(
    nov_pci_ctx_t *ctx,
    nov_pci_result_t *res
) {
    uint32_t start =
        ((uint32_t)ctx->bus * 256U) +
        ((uint32_t)ctx->device * 8U) +
        ctx->function;

    for (uint32_t index = start; index < 65536U; index++) {
        uint8_t bus = (uint8_t)(index >> 8);
        uint8_t device = (uint8_t)((index >> 3) & 31U);
        uint8_t function = (uint8_t)(index & 7U);

        if (function != 0) {
            uint32_t function0_id = pci_read32(
                bus, device, 0, 0x00
            );
            if ((function0_id & 0xFFFFU) == 0xFFFFU)
                continue;
            uint32_t header = pci_read32(
                bus, device, 0, 0x0C
            );

            if (((header >> 16) & 0x80U) == 0)
                continue;
        }

        uint32_t id = pci_read32(
            bus, device, function, 0x00
        );

        if ((id & 0xFFFFU) == 0xFFFFU)
            continue;

        pci_fill_result(
            res, bus, device, function
        );

        uint32_t next = index + 1U;

        ctx->bus = (uint8_t)(next >> 8);
        ctx->device = (uint8_t)((next >> 3) & 31U);
        ctx->function = (uint8_t)(next & 7U);

        if (next >= 65536U)
            ctx->reserved = 1;

        return 1;
    }

    ctx->reserved = 1;
    return 0;
}

static int pci_is_power_of_two(uint64_t value) {
    if (value == 0)
        return 0;

    return (value & (value - 1ULL)) == 0;
}

static int pci_validate_bar_size(
    uint64_t mask,
    uint8_t width,
    uint64_t min_size,
    uint64_t *size_out
) {
    if (!size_out)
        return 0;

    *size_out = 0;

    if (width != 16 && width != 32 && width != 64)
        return 0;

    if (mask == 0)
        return 0;

    uint64_t size;

    if (width == 16) {
        uint16_t mask16 = (uint16_t)mask;
        size = (uint64_t)((uint16_t)(~mask16 + 1U));
    } else if (width == 32) {
        uint32_t mask32 = (uint32_t)mask;

        size = (uint64_t)(
            (uint32_t)(~mask32 + 1U)
        );
    } else {
        size = ~mask + 1ULL;
    }

    if (size < min_size)
        return 0;

    if (!pci_is_power_of_two(size))
        return 0;

    if (width == 16) {
        uint16_t expected =
            (uint16_t)(~((uint16_t)size - 1U));
        if ((uint16_t)mask != expected)
            return 0;
    } else if (width == 32) {
        uint32_t expected =
            (uint32_t)(~((uint32_t)size - 1U));

        if ((uint32_t)mask != expected)
            return 0;
    } else {
        uint64_t expected = ~(size - 1ULL);

        if (mask != expected)
            return 0;
    }

    *size_out = size;
    return 1;
}

static int pci_get_bar(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t index,
    nov_pci_result_t *res
) {
    if (index >= 6)
        return 0;

    uint32_t id = pci_read32(bus, device, function, 0x00);
    if ((id & 0xFFFFU) == 0xFFFFU)
        return 0;

    uint32_t header = pci_read32(
        bus, device, function, 0x0C
    );

    uint8_t header_type =
        (uint8_t)((header >> 16) & 0x7FU);

    uint8_t bar_count = 0;

    if (header_type == 0)
        bar_count = 6;
    else if (header_type == 1)
        bar_count = 2;
    else
        return 0;

    if (index >= bar_count)
        return 0;

    /*
     * Reject upper half of a 64-bit BAR.
     */
    for (uint8_t i = 0; i < index; i++) {
        uint8_t prev_offset =
            (uint8_t)(0x10 + i * 4);

        uint32_t prev = pci_read32(
            bus, device, function, prev_offset
        );

        if (!(prev & 1U) &&
            ((prev >> 1) & 3U) == 2U) {

            if (i + 1 == index)
                return 0;

            i++;
        }
    }

    uint8_t offset =
        (uint8_t)(0x10 + index * 4);

    uint32_t low = pci_read32(
        bus, device, function, offset
    );

    res->bar_index = index;
    res->bar_base = 0;
    res->bar_size = 0;
    res->bar_prefetchable = 0;
    res->bar_slots = 1;
    res->bar_type = NOV_PCI_BAR_UNUSED;
    res->bar_presence = NOV_PCI_BAR_UNKNOWN;
    res->bar_size_valid = NOV_PCI_BAR_SIZE_UNKNOWN;

    if (low & 1U) {
        res->bar_type = NOV_PCI_BAR_IO;
        res->bar_base =
            (uint64_t)(low & ~3U);

        return 1;
    }

    uint8_t mem_type =
        (uint8_t)((low >> 1) & 3U);

    res->bar_prefetchable =
        (uint8_t)((low >> 3) & 1U);

    if (mem_type == 0) {
        res->bar_type = NOV_PCI_BAR_MEM32;
        res->bar_base =
            (uint64_t)(low & ~15U);

        return 1;
    }

    if (mem_type == 2) {
        if (index + 1 >= bar_count)
            return 0;

        uint32_t high = pci_read32(
            bus, device, function,
            (uint8_t)(offset + 4)
        );

        res->bar_type = NOV_PCI_BAR_MEM64;
        res->bar_slots = 2;

        res->bar_base =
            ((uint64_t)high << 32) |
            (uint64_t)(low & ~15U);

        return 1;
    }

    res->bar_type = NOV_PCI_BAR_UNSUPPORTED;
    return 1;
}

static int pci_probe_bar(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t index,
    nov_pci_result_t *res
) {
    if (!pci_get_bar(
        bus, device, function, index, res
    ))
        return 0;

    if (res->bar_type == NOV_PCI_BAR_UNSUPPORTED)
        return 0;

    uint8_t offset =
        (uint8_t)(0x10 + index * 4);

    uint32_t original_low = pci_read32(
        bus, device, function, offset
    );

    uint32_t original_high = 0;

    if (res->bar_type == NOV_PCI_BAR_MEM64) {
        original_high = pci_read32(
            bus, device, function,
            (uint8_t)(offset + 4)
        );
    }

    /*
     * PCI Command Register is 16-bit.
     *
     * bit 0: I/O Space Enable
     * bit 1: Memory Space Enable
     * bit 2: Bus Master Enable
     */
    uint16_t original_command = pci_read16(
        bus, device, function, 0x04
    );

    uint64_t probe_flags = pci_lock();
    __asm__ volatile("cli");
    uint16_t disabled_command =
        (uint16_t)(original_command & ~0x0004U);

    pci_write16(
        bus, device, function,
        0x04,
        disabled_command
    );

    /*
     * Probe BAR size.
     */
    pci_write32(
        bus, device, function,
        offset,
        0xFFFFFFFFU
    );

    uint32_t mask_low = 0;
    uint32_t mask_high = 0;

    if (res->bar_type == NOV_PCI_BAR_MEM64) {
        pci_write32(
            bus, device, function,
            (uint8_t)(offset + 4),
            0xFFFFFFFFU
        );

        mask_high = pci_read32(
            bus, device, function,
            (uint8_t)(offset + 4)
        );
    }

    mask_low = pci_read32(
        bus, device, function, offset
    );

    /*
     * Restore original BAR.
     */
    if (res->bar_type == NOV_PCI_BAR_MEM64) {
        pci_write32(
            bus, device, function,
            (uint8_t)(offset + 4),
            original_high
        );
    }

    pci_write32(
        bus, device, function,
        offset,
        original_low
    );

    /*
     * Restore PCI Command Register using 16-bit write.
     */
    pci_write16(
        bus, device, function,
        0x04,
        original_command
    );
    pci_unlock(probe_flags);

    res->bar_size = 0;
    res->bar_size_valid = NOV_PCI_BAR_SIZE_UNKNOWN;
    res->bar_presence = NOV_PCI_BAR_UNKNOWN;

    uint64_t mask = 0;
    uint8_t width = 0;
    uint64_t min_size = 0;

    if (res->bar_type == NOV_PCI_BAR_IO) {
        mask = (uint64_t)(mask_low & ~3U);
        width = 16;
        min_size = 4;
    }
    else if (res->bar_type == NOV_PCI_BAR_MEM32) {
        mask = (uint64_t)(mask_low & ~15U);
        width = 32;
        min_size = 16;
    }
    else if (res->bar_type == NOV_PCI_BAR_MEM64) {
        mask =
            ((uint64_t)mask_high << 32) |
            (uint64_t)(mask_low & ~15U);

        width = 64;
        min_size = 16;
    }
    else {
        return 0;
    }

    /*
     * BAR not implemented.
     */
    if (mask == 0) {
        res->bar_type = NOV_PCI_BAR_UNUSED;
        res->bar_presence = NOV_PCI_BAR_ABSENT;
        res->bar_base = 0;
        res->bar_prefetchable = 0;
        return 1;
    }

    /*
     * Validate BAR size.
     */
    uint64_t validated_size = 0;

    if (!pci_validate_bar_size(
        mask,
        width,
        min_size,
        &validated_size
    )) {
        res->bar_presence = NOV_PCI_BAR_PRESENT;
        res->bar_size_valid = NOV_PCI_BAR_SIZE_INVALID;
        return 1;
    }

    res->bar_size = validated_size;
    res->bar_presence = NOV_PCI_BAR_PRESENT;
    res->bar_size_valid = NOV_PCI_BAR_SIZE_VALID;

    return 1;
}

__attribute__((section(".text.rx_entry"), used))
nov_pci_result_t nov_pci_entry(
    void *raw_ctx,
    uint32_t command,
    uint32_t address,
    uint32_t value
) {
    nov_pci_result_t res;

    res.status = NOV_OK;
    res.value = 0;

    res.vendor_id = 0xFFFF;
    res.device_id = 0xFFFF;

    res.bus = 0;
    res.device = 0;
    res.function = 0;

    res.class_code = 0;
    res.subclass = 0;
    res.prog_if = 0;
    res.header_type = 0;

    res.bar_base = 0;
    res.bar_size = 0;
    res.bar_index = 0;
    res.bar_type = NOV_PCI_BAR_UNUSED;
    res.bar_prefetchable = 0;
    res.bar_slots = 0;
    res.bar_presence = NOV_PCI_BAR_UNKNOWN;
    res.bar_size_valid = NOV_PCI_BAR_SIZE_UNKNOWN;

    if (!raw_ctx) {
        res.status = NOV_ERR_INVALID_ARG;
        return res;
    }

    nov_pci_ctx_t *ctx = (nov_pci_ctx_t *)raw_ctx;

    /*
     * Lazy initialization.
     */
    if (!ctx->initialized) {
        ctx->bus = 0;
        ctx->device = 0;
        ctx->function = 0;
        ctx->reserved = 0;
        ctx->initialized = 1;
    }

    /*
     * Find next PCI device.
     */
    if (command == NOV_PCI_CMD_FIND_NEXT) {
        if (ctx->reserved) {
            res.status = NOV_ERR_INVALID_ARG;
            return res;
        }

        if (!pci_find_next(ctx, &res))
            res.status = NOV_ERR_INVALID_ARG;

        return res;
    }

    /*
     * PCI Configuration Read32.
     */
    if (command == NOV_PCI_CMD_READ) {
        uint8_t bus = (uint8_t)(address >> 16);
        uint8_t device =
            (uint8_t)((address >> 11) & 31U);
        uint8_t function =
            (uint8_t)((address >> 8) & 7U);
        uint8_t offset = (uint8_t)address;

        if (offset > 0xFC || (offset & 3U)) {
            res.status = NOV_ERR_INVALID_ARG;
            return res;
        }

        res.value = pci_read32(
            bus, device, function, offset
        );

        return res;
    }

    /*
     * PCI Configuration Write32.
     */
    if (command == NOV_PCI_CMD_WRITE) {
        uint8_t bus = (uint8_t)(address >> 16);
        uint8_t device =
            (uint8_t)((address >> 11) & 31U);
        uint8_t function =
            (uint8_t)((address >> 8) & 7U);
        uint8_t offset = (uint8_t)address;

        if (offset > 0xFC || (offset & 3U)) {
            res.status = NOV_ERR_INVALID_ARG;
            return res;
        }

        pci_write32(
            bus, device, function,
            offset, value
        );

        return res;
    }

    /*
     * BAR Get / Probe.
     */
    if (command == NOV_PCI_CMD_GET_BAR ||
        command == NOV_PCI_CMD_PROBE_BAR) {

        uint8_t bus = (uint8_t)(address >> 16);
        uint8_t device =
            (uint8_t)((address >> 11) & 31U);
        uint8_t function =
            (uint8_t)((address >> 8) & 7U);

        if (value >= 6U) {
            res.status = NOV_ERR_INVALID_ARG;
            return res;
        }

        uint8_t index = (uint8_t)value;

        int ok;

        if (command == NOV_PCI_CMD_GET_BAR) {
            ok = pci_get_bar(
                bus, device, function,
                index, &res
            );
        } else {
            ok = pci_probe_bar(
                bus, device, function,
                index, &res
            );
        }

        if (!ok)
            res.status = NOV_ERR_INVALID_ARG;

        return res;
    }

    res.status = NOV_ERR_INVALID_ARG;
    return res;
}

__attribute__((section(".nov_header"), used))
const nov_drv_header_t __nov_drv_hdr = {
    .magic = NOV_DRV_MAGIC,
    .abi_version = NOV_ABI_VERSION,
    .category = NOV_CAT_CONNECT,
    .tier = NOV_TIER_NTESTED,
    .code_size = 0,
    .rx_offset = 0,
    .ctx_size = sizeof(nov_pci_ctx_t),
    .device_uid = 0x0000000000000CF8ULL,
    .name = "amd64-pci"
};

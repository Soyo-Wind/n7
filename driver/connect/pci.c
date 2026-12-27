#include <stdint.h>
#include <stddef.h>

#include "nov_abi.h"
#include "nov_driver_fmt.h"
#include "nov_connect.h"

#define PCI_CONFIG_ADDRESS 0xCF8
#define PCI_CONFIG_DATA    0xCFC

static inline void pci_outl(
    uint16_t port,
    uint32_t value
) {
    __asm__ volatile(
        "outl %0, %1"
        :
        : "a"(value), "Nd"(port)
        : "memory"
    );
}

static inline uint32_t pci_inl(uint16_t port) {
    uint32_t value;

    __asm__ volatile(
        "inl %1, %0"
        : "=a"(value)
        : "Nd"(port)
        : "memory"
    );

    return value;
}

static inline void pci_outw(
    uint16_t port,
    uint16_t value
) {
    __asm__ volatile(
        "outw %0, %1"
        :
        : "a"(value), "Nd"(port)
        : "memory"
    );
}

static inline uint16_t pci_inw(uint16_t port) {
    uint16_t value;

    __asm__ volatile(
        "inw %1, %0"
        : "=a"(value)
        : "Nd"(port)
        : "memory"
    );

    return value;
}

static inline uint32_t pci_config_address(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
);

static uint16_t pci_read16(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
) {
    uint32_t address = pci_config_address(
        bus, device, function, offset
    );

    pci_outl(PCI_CONFIG_ADDRESS, address);

    return pci_inw(
        PCI_CONFIG_DATA + (offset & 2U)
    );
}

static void pci_write16(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset,
    uint16_t value
) {
    uint32_t address = pci_config_address(
        bus, device, function, offset
    );

    pci_outl(PCI_CONFIG_ADDRESS, address);

    pci_outw(
        PCI_CONFIG_DATA + (offset & 2U),
        value
    );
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
           ((uint32_t)offset & 0xFC);
}

static uint32_t pci_read32(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset
) {
    uint32_t address = pci_config_address(
        bus, device, function, offset
    );

    pci_outl(PCI_CONFIG_ADDRESS, address);

    return pci_inl(PCI_CONFIG_DATA);
}

static void pci_write32(
    uint8_t bus,
    uint8_t device,
    uint8_t function,
    uint8_t offset,
    uint32_t value
) {
    uint32_t address = pci_config_address(
        bus, device, function, offset
    );

    pci_outl(PCI_CONFIG_ADDRESS, address);
    pci_outl(PCI_CONFIG_DATA, value);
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

    res->vendor_id = (uint16_t)(id & 0xFFFF);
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

        /*
         * 最終デバイスの次を表現するため、
         * reservedを終了フラグとして使用。
         */
        if (next >= 65536U)
            ctx->reserved = 1;

        return 1;
    }

    ctx->reserved = 1;
    return 0;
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

    uint32_t header = pci_read32(
        bus, device, function, 0x0C
    );

    uint8_t header_type =
        (uint8_t)((header >> 16) & 0x7F);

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
     * 64bit BARの上位スロットを検出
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

    /*
     * low == 0 でも未実装と断定しない。
     * 0は未割り当てMEM32 BARの可能性がある。
     */

    if (low & 1U) {
        res->bar_type = NOV_PCI_BAR_IO;
        res->bar_base = (uint64_t)(low & ~3U);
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

    if (res->bar_type == NOV_PCI_BAR_UNUSED)
        return 1;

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
     * PCI Command Registerは16bit。
     *
     * bit 0: I/O Space Enable
     * bit 1: Memory Space Enable
     * bit 2: Bus Master Enable
     *
     * Status Registerには触れない。
     */
    uint16_t original_command = pci_read16(
        bus, device, function, 0x04
    );

    /*
     * BARサイズ測定中はI/OとMemory Decodeを無効化。
     *
     * Bus Masterも無効化する。
     */
    uint16_t disabled_command =
        (uint16_t)(original_command & ~0x0007U);

    pci_write16(
        bus, device, function,
        0x04,
        disabled_command
    );

    /*
     * BARへ全ビット1を書き込む。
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
     * BARを元に戻す。
     *
     * 64bit BARは上位32bitも復元する。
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
     * PCI Command Registerを復元。
     * 16bit書き込みなのでStatus Registerは変更しない。
     */
    pci_write16(
        bus, device, function,
        0x04,
        original_command
    );

    /*
     * BARサイズマスクから実装状態を判定する
     */

    res->bar_size = 0;
    res->bar_presence = NOV_PCI_BAR_UNKNOWN;

    if (res->bar_type == NOV_PCI_BAR_IO) {
        uint32_t mask = mask_low & ~3U;

        if (mask == 0) {
            res->bar_type = NOV_PCI_BAR_UNUSED;
            res->bar_presence = NOV_PCI_BAR_ABSENT;
            return 1;
        }

        res->bar_size = (uint64_t)(~mask + 1U);

        res->bar_presence = NOV_PCI_BAR_PRESENT;
        return 1;
}

if (res->bar_type == NOV_PCI_BAR_MEM32) {
    uint32_t mask = mask_low & ~15U;

    if (mask == 0) {
        res->bar_type = NOV_PCI_BAR_UNUSED;
        res->bar_presence = NOV_PCI_BAR_ABSENT;
        return 1;
    }

    res->bar_size =
        (uint64_t)(~mask + 1U);

    res->bar_presence = NOV_PCI_BAR_PRESENT;
    return 1;
}

if (res->bar_type == NOV_PCI_BAR_MEM64) {
    uint64_t mask =
        ((uint64_t)mask_high << 32) |
        (uint64_t)(mask_low & ~15U);

    if (mask == 0) {
        res->bar_type = NOV_PCI_BAR_UNUSED;
        res->bar_presence = NOV_PCI_BAR_ABSENT;
        return 1;
    }

    res->bar_size = ~mask + 1ULL;

    res->bar_presence = NOV_PCI_BAR_PRESENT;
    return 1;
}

return 0;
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

    if (!raw_ctx) {
        res.status = NOV_ERR_INVALID_ARG;
        return res;
    }

    nov_pci_ctx_t *ctx = (nov_pci_ctx_t *)raw_ctx;

    if (!ctx->initialized) {
        ctx->bus = 0;
        ctx->device = 0;
        ctx->function = 0;
        ctx->reserved = 0;
        ctx->initialized = 1;
    }

    if (command == NOV_PCI_CMD_FIND_NEXT) {
        if (ctx->reserved) {
            res.status = NOV_ERR_INVALID_ARG;
            return res;
        }

        if (!pci_find_next(ctx, &res))
            res.status = NOV_ERR_INVALID_ARG;

        return res;
    }

    if (command == NOV_PCI_CMD_READ) {
        uint8_t bus = (uint8_t)(address >> 16);
        uint8_t device = (uint8_t)(address >> 11);
        uint8_t function = (uint8_t)(address >> 8);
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

    if (command == NOV_PCI_CMD_WRITE) {
        uint8_t bus = (uint8_t)(address >> 16);
        uint8_t device = (uint8_t)(address >> 11);
        uint8_t function = (uint8_t)(address >> 8);
        uint8_t offset = (uint8_t)address;

        if (offset > 0xFC || (offset & 3U)) {
            res.status = NOV_ERR_INVALID_ARG;
            return res;
        }

        pci_write32(
            bus, device, function, offset, value
        );

        return res;
    }

    if (command == NOV_PCI_CMD_GET_BAR ||
    command == NOV_PCI_CMD_PROBE_BAR) {

        uint8_t bus = (uint8_t)(address >> 16);
        uint8_t device = (uint8_t)((address >> 11) & 31U);
        uint8_t function = (uint8_t)((address >> 8) & 7U);

        uint8_t index = (uint8_t)value;

        if (value >= 6U) {
            res.status = NOV_ERR_INVALID_ARG;
            return res;
        }

        int ok;

        if (command == NOV_PCI_CMD_GET_BAR) {
            ok = pci_get_bar(
                bus, device, function, index, &res
                );
        } else {
            ok = pci_probe_bar(
                bus, device, function, index, &res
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

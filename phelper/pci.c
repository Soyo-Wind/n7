#include "nov_pci.h"

void enumerate_pci(nov_pci_fn pci) {
    nov_pci_ctx_t ctx;

    ctx.initialized = 0;
    ctx.bus = 0;
    ctx.device = 0;
    ctx.function = 0;
    ctx.reserved = 0;

    for (;;) {
        nov_pci_result_t result = pci(
            &ctx,
            NOV_PCI_CMD_FIND_NEXT,
            0,
            0
        );

        if (result.status != NOV_OK)
            break;

        /*
         * result.bus
         * result.device
         * result.function
         * result.vendor_id
         * result.device_id
         * result.class_code
         *
         * ここでデバイス情報を処理する
         */
    }
}

void inspect_pci_bars(
    nov_pci_fn pci,
    uint8_t bus,
    uint8_t device,
    uint8_t function
) {
    nov_pci_ctx_t ctx;

    ctx.initialized = 0;

    uint32_t address =
        ((uint32_t)bus << 16) |
        ((uint32_t)device << 11) |
        ((uint32_t)function << 8);

    for (uint32_t i = 0; i < 6; i++) {
        nov_pci_result_t res = pci(
            &ctx,
            NOV_PCI_CMD_GET_BAR,
            address,
            i
        );

        if (res.status != NOV_OK)
            continue;

        /*
         * res.bar_type
         * res.bar_base
         * res.bar_prefetchable
         * res.bar_slots
         */

        if (res.bar_slots == 2)
            i++;
    }
}

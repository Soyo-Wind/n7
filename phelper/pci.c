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

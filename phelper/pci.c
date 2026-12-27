#include "nov_pci.h"

#include "nov_pci.h"

void pci_example(nov_pci_fn pci)
{
    nov_pci_ctx_t ctx;

    ctx.initialized = 0;
    ctx.bus = 0;
    ctx.device = 0;
    ctx.function = 0;
    ctx.reserved = 0;

    /*
     * PCIデバイスを1つ検索
     */
    nov_pci_result_t dev = pci(
        &ctx,
        NOV_PCI_CMD_FIND_NEXT,
        0,
        0
    );

    if (dev.status != NOV_OK)
        return;

    /*
     * デバイスのBAR0を取得
     */
    uint32_t address =
        ((uint32_t)dev.bus << 16) |
        ((uint32_t)dev.device << 11) |
        ((uint32_t)dev.function << 8);

    nov_pci_result_t bar = pci(
        &ctx,
        NOV_PCI_CMD_GET_BAR,
        address,
        0
    );

    if (bar.status != NOV_OK)
        return;

    /*
     * BAR情報
     *
     * bar.bar_type
     * bar.bar_base
     * bar.bar_prefetchable
     * bar.bar_slots
     */
}

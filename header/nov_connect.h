#pragma once
#include <stdint.h>
#include "nov_abi.h"

// pci //
#define NOV_PCI_CMD_FIND_NEXT  0
#define NOV_PCI_CMD_READ       1
#define NOV_PCI_CMD_WRITE      2
#define NOV_PCI_CMD_GET_BAR       3
#define NOV_PCI_CMD_PROBE_BAR     4

#define NOV_PCI_BAR_UNUSED       0
#define NOV_PCI_BAR_IO           1
#define NOV_PCI_BAR_MEM32        2
#define NOV_PCI_BAR_MEM64        3
#define NOV_PCI_BAR_UNSUPPORTED  4

#define NOV_PCI_BAR_UNKNOWN      0
#define NOV_PCI_BAR_PRESENT      1
#define NOV_PCI_BAR_ABSENT       2

typedef struct {
    uint8_t initialized;

    uint8_t bus;
    uint8_t device;
    uint8_t function;

    uint32_t reserved;
} nov_pci_ctx_t;

typedef struct {
    nov_status_t status;

    uint32_t value;

    uint16_t vendor_id;
    uint16_t device_id;

    uint8_t bus;
    uint8_t device;
    uint8_t function;

    uint8_t class_code;
    uint8_t subclass;
    uint8_t prog_if;

    uint8_t header_type;

    uint64_t bar_base;
    uint64_t bar_size;

    uint8_t bar_index;
    uint8_t bar_type;
    uint8_t bar_prefetchable;
    uint8_t bar_slots;
    uint8_t bar_presence;
} nov_pci_result_t;

typedef nov_pci_result_t (*nov_pci_fn)(
    void *raw_ctx,
    uint32_t command,
    uint32_t address,
    uint32_t value
);

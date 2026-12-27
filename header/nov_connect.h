#pragma once
#include <stdint.h>
#include "nov_abi.h"

// pci //
#define NOV_PCI_CMD_FIND_NEXT  0
#define NOV_PCI_CMD_READ       1
#define NOV_PCI_CMD_WRITE      2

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
} nov_pci_result_t;

typedef nov_pci_result_t (*nov_pci_fn)(
    void *raw_ctx,
    uint32_t command,
    uint32_t address,
    uint32_t value
);

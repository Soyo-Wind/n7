#pragma once
#include <stdint.h>
#include "nov_abi.h"

// pci //

#define PCI_OP_READ32  1
#define PCI_OP_WRITE32 2

typedef struct {
    uint8_t  bus;
    uint8_t  slot;
    uint8_t  func;
    uint8_t  reg_offset;
    uint8_t  initialized;
    uint8_t  _pad[3];
    uint32_t write_val;
} pci_ctx_t;

typedef struct {
    nov_status_t status;
    uint32_t     value;
} nov_pci_result_t;

typedef nov_pci_result_t (*nov_pci_fn)(void *raw_ctx, uint32_t op);

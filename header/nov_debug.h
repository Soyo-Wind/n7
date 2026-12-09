#include "nov_abi.h"
#pragma once

typedef struct {
    nov_status_t status;
    uint32_t     _pad;
    uint64_t     bytes_written;
    uint64_t     elapsed_cycles;
} nov_debug_result_t;

typedef struct {
    uint16_t port;
    uint8_t  initialized;
    uint8_t  _pad[5];
} serial_ctx_t;

typedef nov_debug_result_t (*nov_serial_write_fn)(void *, const char *, size_t);

#pragma once
#include <stddef.h>
#include "nov_abi.h"

typedef enum {
    NOV_POWER_SHUTDOWN = 1,
    NOV_POWER_REBOOT = 2
} nov_power_action_t;

typedef nov_status_t (*nov_power_control_fn)(void *ctx, nov_power_action_t action);

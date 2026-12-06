#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "nov_debug.h"
#include "cpu.h"

typedef nov_debug_result_t (*nov_serial_write_fn)(
    void *raw_ctx,
    const char *buf,
    size_t len
);

void kernel_main(uintptr_t nov_mem_end, const nov_table_t *nov) {
    (void)nov_mem_end;

    if (!nov || nov->magic != NOV_TABLE_MAGIC) {
        arch_halt_forever();
    }

    /* debugデバイスが登録されているか確認 */
    if (!nov->debug || !nov->debug[0].raw || !nov->debug[0].raw->rx) {
        arch_halt_forever();
    }

    /* 0初期化すると、ドライバーがCOM1 (0x3F8) を使います */
    serial_ctx_t ctx = {0};
    static const char message[] = "Hello from NOV payload!\n";

    nov_serial_write_fn write =
        (nov_serial_write_fn)nov->debug[0].raw->rx;

    nov_debug_result_t result =
        write(&ctx, message, sizeof(message) - 1);

    if (result.status != NOV_OK) {
        arch_halt_forever();
    }

    arch_halt_forever();
}
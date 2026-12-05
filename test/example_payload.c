#include <stdint.h>
#include <stddef.h>
#include "nov_abi.h"
#include "arch/amd64/cpu.h"

typedef struct {
    nov_status_t status;
    uint32_t     _pad;
    uint64_t     bytes_written;
    uint64_t     elapsed_cycles;
} nov_debug_result_t;

typedef nov_debug_result_t (*nov_debug_write_fn)(void *ctx, const char *buf, size_t len);

static void write_u64_dec(nov_debug_write_fn fn, void *ctx, uint64_t val) {
    char buf[24];
    int i = 23;
    buf[i] = '\0';
    if (val == 0) {
        fn(ctx, "0", 1);
        return;
    }
    while (val > 0 && i > 0) {
        buf[--i] = (char)('0' + (val % 10));
        val /= 10;
    }
    fn(ctx, &buf[i], (size_t)(23 - i));
}

void kernel_main(uintptr_t nov_mem_end, const nov_table_t *nov) {
    (void)nov_mem_end;
    if (nov->magic != NOV_TABLE_MAGIC) {
        arch_halt_forever();
    }

    const nov_raw_dev_t *dbg = nov->debug[0].raw;
    if (dbg != NULL && dbg->rx != NULL) {
        uint8_t dbg_ctx[64] = {0};
        nov_debug_write_fn write_fn = (nov_debug_write_fn)dbg->rx;

        const char msg1[] = "[NOV PAYLOAD] Booted cleanly! Loader exited.\nDriver: ";
        nov_debug_result_t r = write_fn(dbg_ctx, msg1, sizeof(msg1) - 1);

        // メタデータからドライバ名を表示
        const char *name = dbg->meta.name;
        size_t name_len = 0;
        while (name[name_len]) name_len++;
        write_fn(dbg_ctx, name, name_len);

        const char msg2[] = "\nFirst call elapsed cycles: ";
        write_fn(dbg_ctx, msg2, sizeof(msg2) - 1);
        write_u64_dec(write_fn, dbg_ctx, r.elapsed_cycles);
        write_fn(dbg_ctx, "\n", 1);
    }

    arch_halt_forever();
}

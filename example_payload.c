#include "nov_abi.h"
// リンカスクリプトで定義されたカーネルA自身の開始・終了シンボル
extern char _kernel_a_start[];
extern char _kernel_a_end[];

void example_trigger_handover(const void *downloaded_kernel_b, size_t size) {
    uintptr_t target_addr = 0x200000; // カーネルBの配置先（2MB地点）
    uintptr_t b_bss_size  = 0x10000;  // カーネルBのBSSサイズ（64KB）
    uintptr_t b_stack_top = 0x400000; // カーネルB用の初期スタック（4MB地点から下へ伸びる）

    load_and_handover_kernel(
        downloaded_kernel_b,
        size,
        b_bss_size,
        target_addr,
        b_stack_top,
        (uintptr_t)_kernel_a_start,
        (uintptr_t)_kernel_a_end
    );
}

#include <stddef.h>
#include <stdint.h>
#include "nov_abi.h"
#pragma once

// ============================================================================
// 1. 引き継ぎ用の構造体定義（カーネルB側でも同じ定義を共有する）
// ============================================================================
typedef struct {
    uint64_t magic;                  // 引き継ぎ検証用マジックナンバー
    uint64_t old_kernel_phys_start;  // 破棄して再利用できるカーネルAの開始物理アドレス
    uint64_t old_kernel_phys_end;    // 破棄して再利用できるカーネルAの終了物理アドレス
    uint64_t free_mem_start;         // カーネルB以降の空きメモリ開始アドレス
} HandoverInfo;

#define HANDOVER_MAGIC 0x4B45524E454C4200ULL // "KERNELB\0"

// ============================================================================
// 2. Freestanding用 メモリ操作関数（標準ライブラリなし環境用）
// ============================================================================
static void *k_memcpy(void *dest, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dest;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; i++) {
        d[i] = s[i];
    }
    return dest;
}

static void *k_memset(void *s, int c, size_t n) {
    uint8_t *p = (uint8_t *)s;
    for (size_t i = 0; i < n; i++) {
        p[i] = (uint8_t)c;
    }
    return s;
}

// ============================================================================
// 3. カーネルBを書き込み、現在のカーネルを終了して引き継ぐ統合関数
// ============================================================================
// 引数:
//   src_bin           : 読み込んだカーネルBのバイナリデータ先頭ポインタ
//   src_size          : バイナリのバイトサイズ（.text + .data）
//   bss_size          : カーネルBが要求する .bss 領域のサイズ（不要なら 0）
//   target_phys_addr  : カーネルBのリンクアドレス（例: 0x200000）
//   kernel_b_stack_top: カーネルB用の新しいスタックの最上位アドレス
//   kernel_a_start    : 自分自身（カーネルA）の開始アドレス（B側で回収させるため）
//   kernel_a_end      : 自分自身（カーネルA）の終了アドレス
// ============================================================================
__attribute__((noreturn))
void load_and_handover_kernel(
    const void *src_bin,
    size_t src_size,
    size_t bss_size,
    uintptr_t target_phys_addr,
    uintptr_t kernel_b_stack_top,
    uintptr_t kernel_a_start,
    uintptr_t kernel_a_end
) {
    // ------------------------------------------------------------------------
    // Step 1: 割り込みを完全に無効化（書き込み中・移行中の割り込み事故を防止）
    // ------------------------------------------------------------------------
    asm volatile("cli" ::: "memory");

    // ------------------------------------------------------------------------
    // Step 2: メモリへの書き込み（バイナリの展開 と .bss のゼロクリア）
    // ※ ページングが有効な場合、target_phys_addr は RWX（またはRW後にRX変更）
    //    かつアイデンティティマッピング（仮想アドレス == 物理アドレス）されている前提
    // ------------------------------------------------------------------------
    uint8_t *dest = (uint8_t *)target_phys_addr;

    // 2-1. コードと初期値付きデータを配置
    k_memcpy(dest, src_bin, src_size);

    // 2-2. 未初期化データ領域 (.bss) をゼロクリア
    if (bss_size > 0) {
        k_memset(dest + src_size, 0, bss_size);
    }

    // ※ ARM64 / RISC-V の場合は、ここでデータキャッシュのフラッシュと
    //    命令キャッシュの無効化命令を入れる必要があります。

    // ------------------------------------------------------------------------
    // Step 3: カーネルBへ渡す引き継ぎ情報を安全な場所に配置
    // （カーネルAのスタックは破棄されるため、スタック上のローカル変数は渡さない）
    // ------------------------------------------------------------------------
    uintptr_t total_b_size = src_size + bss_size;
    // カーネルBの末尾直後（16バイトアライメント）に HandoverInfo を配置する例
    uintptr_t info_addr = (target_phys_addr + total_b_size + 15) & ~((uintptr_t)15);

    HandoverInfo *info = (HandoverInfo *)info_addr;
    info->magic                 = HANDOVER_MAGIC;
    info->old_kernel_phys_start = kernel_a_start;
    info->old_kernel_phys_end   = kernel_a_end;
    info->free_mem_start        = info_addr + sizeof(HandoverInfo);

    // ------------------------------------------------------------------------
    // Step 4: スタックを切り替え、カーネルBの先頭アドレスへ片道ジャンプ
    // ------------------------------------------------------------------------
    asm volatile(
        "mov %0, %%rsp\n\t"    // スタックポインタ(RSP)をカーネルBのスタックへ切替
        "xor %%rbp, %%rbp\n\t" // フレームポインタをクリア
        "mov %1, %%rdi\n\t"    // 第1引数(RDI)に HandoverInfo のアドレスをセット
        "jmp *%2\n\t"          // カーネルBのエントリポイントへジャンプ（二度と戻らない）
        :
        : "r"(kernel_b_stack_top),
          "r"(info_addr),
          "r"(target_phys_addr)
        : "memory"
    );

    __builtin_unreachable();
}

// ============================================================================
// 4. 呼び出し例（カーネルA側のメイン処理など）
// ============================================================================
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
```

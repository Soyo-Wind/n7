.intel_syntax noprefix
.section .text
.global nov_trampoline_x86_64

// void nov_trampoline_x86_64(
//     uintptr_t nov_mem_end,      // rdi: ペイロード第1引数
//     const nov_table_t *table,   // rsi: ペイロード第2引数
//     uintptr_t payload_entry,    // rdx: ジャンプ先アドレス
//     uintptr_t payload_stack     // rcx: 新しいスタックトップ (16B aligned)
// );
nov_trampoline:
    cli                         // 割り込み完全禁止（ペイロードがIDT構築するまで安全に保つ）
    cld                         // ディレクションフラグをクリア（ABI要件）

    // ペイロード用スタックへ切り替え
    and rcx, -16                // 念のため16バイト境界に切り下げ
    mov rsp, rcx
    xor rbp, rbp                // フレームポインタをゼロクリア

    // System V AMD64 ABI 準拠：call命令で飛んだ時と同じスタック状態（rsp % 16 == 8）を作る
    // 万が一ペイロードが return しても NULL 参照で即座に停止する
    push 0

    // ジャンプ先をスクラッチレジスタに退避し、全汎用レジスタをゼロクリア
    mov rax, rdx

    xor rbx, rbx
    xor rcx, rcx
    xor rdx, rdx
    xor r8,  r8
    xor r9,  r9
    xor r10, r10
    xor r11, r11
    xor r12, r12
    xor r13, r13
    xor r14, r14
    xor r15, r15

    jmp rax

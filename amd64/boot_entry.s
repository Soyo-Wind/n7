.intel_syntax noprefix

/* Multiboot1 ヘッダ (QEMU -kernel 直起動用) */
.section .multiboot, "a"
.align 4
    .long 0x1BADB002              /* magic */
    .long 0x00000003              /* flags: align + meminfo */
    .long -(0x1BADB002 + 0x00000003)

.section .bss
.align 4096
boot_pml4: .skip 4096
boot_pdpt: .skip 4096
boot_pd:   .skip 4096
.align 16
boot_stack_bottom: .skip 16384
boot_stack_top:

.section .rodata
.align 8
gdt64:
    .quad 0x0000000000000000      /* Null */
    .quad 0x00AF9A000000FFFF      /* 64-bit Code (RX) */
    .quad 0x00CF92000000FFFF      /* 64-bit Data (RW) */
gdt64_ptr:
    .word . - gdt64 - 1
    .quad gdt64

/* ビルド済み serial_debug.nov をストレージ上のファイルとして模擬同梱 */
.global embedded_serial_nov_start
.global embedded_serial_nov_end
.align 16
embedded_serial_nov_start:
    .incbin "build/serial_debug.nov"
embedded_serial_nov_end:

.section .text
.code32
.global _start
_start:
    cli
    mov esp, offset boot_stack_top

    /* 初期アイデンティティマップ (先頭 1GB を 2MB ページでマップ) */
    mov eax, offset boot_pdpt
    or eax, 0x3
    mov [boot_pml4], eax

    mov eax, offset boot_pd
    or eax, 0x3
    mov [boot_pdpt], eax

    xor ecx, ecx
.map_pd:
    mov eax, 0x200000
    mul ecx
    or eax, 0x83                  /* Present | Write | PageSize(2MB) */
    mov [boot_pd + ecx * 8], eax
    inc ecx
    cmp ecx, 512
    jne .map_pd

    /* PAE 有効化 */
    mov eax, cr4
    or eax, (1 << 5)
    mov cr4, eax

    /* CR3 に PML4 をロード */
    mov eax, offset boot_pml4
    mov cr3, eax

    /* EFER.LME (Bit 8) と EFER.NXE (Bit 11: W^X用) を有効化 */
    mov ecx, 0xC0000080
    rdmsr
    or eax, (1 << 8) | (1 << 11)
    wrmsr

    /* ページング有効化 (CR0.PG) */
    mov eax, cr0
    or eax, (1 << 31)
    mov cr0, eax

    lgdt [gdt64_ptr]
    ljmp 0x08, offset long_mode_entry

.code64
long_mode_entry:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov rsp, offset boot_stack_top

    /* =====================================================================
     * 1. FPU & SSE (XMM0-XMM15) の有効化
     * ===================================================================== */
    mov rax, cr0
    and ax, 0xFFFB                /* CR0.EM (Bit 2) クリア: FPUエミュレーション無効 */
    or  ax, 0x0002                /* CR0.MP (Bit 1) セット: Monitor Coprocessor */
    mov cr0, rax

    mov rax, cr4
    or  rax, (1 << 9) | (1 << 10) /* CR4.OSFXSR (Bit 9) | CR4.OSXMMEXCPT (Bit 10) */
    mov cr4, rax

    fninit                        /* x87 FPU 状態初期化 */

    /* =====================================================================
     * 2. AVX / AVX2 (YMM0-YMM15) の有効化 (CPUID で対応確認後)
     * ===================================================================== */
    mov eax, 1
    cpuid
    /* ECX Bit 26 (XSAVE) と Bit 28 (AVX) の両方が 1 か確認 */
    and ecx, (1 << 26) | (1 << 28)
    cmp ecx, (1 << 26) | (1 << 28)
    jne .skip_avx

    /* CR4.OSXSAVE (Bit 18) を有効化 (xgetbv / xsetbv 実行に必須) */
    mov rax, cr4
    or  rax, (1 << 18)
    mov cr4, rax

    /* XCR0 レジスタを設定: x87(Bit 0) | SSE(Bit 1) | AVX(Bit 2) */
    xor ecx, ecx                  /* XCR0 を指定 (ECX = 0) */
    xgetbv                        /* 現在の XCR0 を EDX:EAX に取得 */
    or  eax, (1 << 0) | (1 << 1) | (1 << 2)
    xsetbv                        /* XCR0 に書き戻して YMM を有効化 */

.skip_avx:
    call amd64_boot_start
1:  hlt
    jmp 1b

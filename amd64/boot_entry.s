.intel_syntax noprefix

/* Multiboot1 header (QEMU -kernel direct boot). */
.section .multiboot, "a"
.align 4
    .long 0x1BADB002
    .long 0x00000003
    .long -(0x1BADB002 + 0x00000003)

.section .bss
.align 4096
boot_pml4: .skip 4096
boot_pdpt: .skip 4096
boot_pd:   .skip 4096
.align 16
boot_stack_bottom: .skip 16384
boot_stack_top:

/* ドライバのバイナリ埋め込みとテーブル登録を同時に行うマクロ */
.macro EMBED_DRIVER path
    .section .rodata
    .align 16
1:  .incbin "\path"
2:
    .section .rodata.drivers, "a"
    .quad 1b          /* buf  (開始アドレス) */
    .quad 2b - 1b     /* size (アセンブラがビルド時に計算) */
.endm

.section .rodata
.align 8
gdt64:
    .quad 0x0000000000000000
    .quad 0x00AF9A000000FFFF
    .quad 0x00CF92000000FFFF
gdt64_ptr:
    .word . - gdt64 - 1
    .quad gdt64

/* 組み込みドライバの登録（追加・削除はここだけで完結） */
.section .rodata.drivers, "a"
.align 8
.global embedded_drivers_start
.global embedded_drivers_end
embedded_drivers_start:

EMBED_DRIVER "build/serial_debug.nov"
EMBED_DRIVER "build/power.nov"
EMBED_DRIVER "build/vga.nov"
EMBED_DRIVER "build/timer.nov"

embedded_drivers_end:

.section .text
.code32
.global _start
_start:
    cli
    mov esp, offset boot_stack_top

    /* PML4とPDPTの初期設定 */
    mov eax, offset boot_pdpt + 0x3
    mov [boot_pml4], eax
    mov eax, offset boot_pd + 0x3
    mov [boot_pdpt], eax

    /* Identity-map 1 GiB (mul命令を廃止し高速化) */
    mov edi, offset boot_pd
    mov eax, 0x83               /* Present | RW | PageSize(2MB) */
    mov ecx, 512
.map_pd:
    mov [edi], eax
    mov dword ptr [edi + 4], 0  /* 上位32bitを確実にゼロクリア */
    add eax, 0x200000
    add edi, 8
    dec ecx
    jnz .map_pd

    /* PAE有効化 & CR3ロード */
    mov eax, cr4
    or eax, (1 << 5)
    mov cr4, eax
    mov eax, offset boot_pml4
    mov cr3, eax

    /* Long Mode有効化 (EFER.LME | EFER.NXE) */
    mov ecx, 0xC0000080
    rdmsr
    or eax, (1 << 8) | (1 << 11)
    wrmsr

    /* Paging有効化 */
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

    /* FPU / SSE の有効化 */
    mov rax, cr0
    and ax, 0xFFFB              /* CR0.EM クリア */
    or ax, 0x0002               /* CR0.MP セット */
    mov cr0, rax
    mov rax, cr4
    or rax, (1 << 9) | (1 << 10)/* OSFXSR | OSXMMEXCPT */
    mov cr4, rax
    fninit

    /* AVX のチェックと有効化 */
    mov eax, 1
    cpuid
    not ecx
    test ecx, (1 << 26) | (1 << 28) /* XSAVE(26) と AVX(28) が両方1なら0になる */
    jnz .skip_avx

    mov rax, cr4
    or rax, (1 << 18)           /* OSXSAVE */
    mov cr4, rax
    xor ecx, ecx
    xgetbv
    or eax, 0x7                 /* x87(0) | SSE(1) | AVX(2) */
    xsetbv

.skip_avx:
    /* System V ABIに従い16バイトアライメントを確保してC関数を呼び出し */
    and rsp, -16
    call amd64_boot_start
1:  hlt
    jmp 1b

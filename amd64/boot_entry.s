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
    call amd64_boot_start
1:  hlt
    jmp 1b

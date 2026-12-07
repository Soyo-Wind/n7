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

.section .rodata
.align 8
gdt64:
    .quad 0x0000000000000000
    .quad 0x00AF9A000000FFFF
    .quad 0x00CF92000000FFFF
gdt64_ptr:
    .word . - gdt64 - 1
    .quad gdt64

/* Embedded driver images. */
.global embedded_serial_nov_start
.global embedded_serial_nov_end
.align 16
embedded_serial_nov_start:
    .incbin "build/serial_debug.nov"
embedded_serial_nov_end:

.global embedded_power_nov_start
.global embedded_power_nov_end
.align 16
embedded_power_nov_start:
    .incbin "build/power.nov"
embedded_power_nov_end:

.global embedded_display_nov_start
.global embedded_display_nov_end
.align 16
embedded_display_nov_start:
    .incbin "build/vga.nov"
embedded_display_nov_end:

.section .text
.code32
.global _start
_start:
    cli
    mov esp, offset boot_stack_top

    /* Identity-map the first 1 GiB with 2 MiB pages. */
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
    or eax, 0x83
    mov [boot_pd + ecx * 8], eax
    inc ecx
    cmp ecx, 512
    jne .map_pd

    mov eax, cr4
    or eax, (1 << 5)
    mov cr4, eax
    mov eax, offset boot_pml4
    mov cr3, eax

    mov ecx, 0xC0000080
    rdmsr
    or eax, (1 << 8) | (1 << 11)
    wrmsr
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

    mov rax, cr0
    and ax, 0xFFFB
    or ax, 0x0002
    mov cr0, rax
    mov rax, cr4
    or rax, (1 << 9) | (1 << 10)
    mov cr4, rax
    fninit

    mov eax, 1
    cpuid
    and ecx, (1 << 26) | (1 << 28)
    cmp ecx, (1 << 26) | (1 << 28)
    jne .skip_avx
    mov rax, cr4
    or rax, (1 << 18)
    mov cr4, rax
    xor ecx, ecx
    xgetbv
    or eax, (1 << 0) | (1 << 1) | (1 << 2)
    xsetbv

.skip_avx:
    call amd64_boot_start
1:  hlt
    jmp 1b

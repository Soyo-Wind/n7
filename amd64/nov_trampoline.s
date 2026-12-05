.intel_syntax noprefix
.section .text
.global arch_trampoline_jump

arch_trampoline_jump:
    cli
    cld
    and rcx, -16
    mov rsp, rcx
    xor rbp, rbp
    push 0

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

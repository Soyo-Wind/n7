ENTRY(_start)
OUTPUT_FORMAT("elf64-x86-64")

SECTIONS
{
    /* ローダー領域 (8MB地点) */
    . = 0x00800000;

    .boot : {
        KEEP(*(.multiboot))
        build/boot_entry.o(.text*)
        build/mmu.o(.text*)
        build/nov_loader.o(.text*)
        build/nov_trampoline.o(.text*)
    }

    .rodata : ALIGN(4096) {
        build/boot_entry.o(.rodata*)
        build/mmu.o(.rodata*)
        build/nov_loader.o(.rodata*)
    }

    .data : ALIGN(4096) {
        build/mmu.o(.data*)
        build/nov_loader.o(.data*)
    }

    .bss : ALIGN(4096) {
        build/boot_entry.o(.bss*)
        build/mmu.o(.bss*)
        build/nov_loader.o(.bss*)
    }

    /* ペイロード領域 (16MB地点) */
    . = 0x01000000;
    .payload : ALIGN(4096) {
        build/kernel_main.o(.text* .rodata* .data* .bss*)
    }
}

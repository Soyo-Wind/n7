ENTRY(_start)
OUTPUT_FORMAT("elf64-x86-64")

SECTIONS
{
    /* Loader at 8 MiB. */
    . = 0x00800000;

    .boot : {
        KEEP(*(.multiboot))
        build/boot_entry.o(.text*)
        build/boot.o(.text*)
        build/mmu.o(.text*)
        build/nov_load.o(.text*)
        build/nov_trampoline.o(.text*)
    }

    .rodata : ALIGN(4096) {
        build/boot_entry.o(.rodata*)
        build/boot.o(.rodata*)
        build/mmu.o(.rodata*)
        build/nov_load.o(.rodata*)
    }

    .data : ALIGN(4096) {
        build/boot.o(.data*)
        build/mmu.o(.data*)
        build/nov_load.o(.data*)
    }

    .bss : ALIGN(4096) {
        build/boot_entry.o(.bss*)
        build/boot.o(.bss*)
        build/mmu.o(.bss*)
        build/nov_load.o(.bss*)
    }

    /* Payload at 16 MiB. */
    . = 0x01000000;
    .payload : ALIGN(4096) {
        build/payload.o(.text* .rodata* .data* .bss*)
    }
}

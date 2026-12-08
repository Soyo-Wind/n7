OUTPUT_FORMAT("elf64-x86-64")

SECTIONS
{
    . = 0;

    .nov_header 0x0 : {
        KEEP(*(.nov_header))
    }

    . = 0x40;

    .text : {
        *(.text.rx_entry)
        . = ALIGN(64);
        *(.text.nov_patchable)
        *(.text.nov_patchable.*)
        FILL(0x90)
        . = ALIGN(64);
        *(.text*)
    }

    .rodata : {
        *(.rodata*)
    }

    .data : {
        *(.data*)
    }

    .bss (NOLOAD) : {
        *(.bss*)
        *(COMMON)
    }

    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
        *(.got*)
        *(.plt*)
        *(.dynamic)
        *(.dynsym)
        *(.dynstr)
        *(.gnu.hash)
        *(.hash)
        *(.interp)
        *(.rela*)
        *(.rel*)
    }
}

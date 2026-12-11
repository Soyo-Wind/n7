OUTPUT_FORMAT("elf64-x86-64")

SECTIONS
{
    . = 0;

    .nov_header 0x0 : {
        KEEP(*(.nov_header))
    }

    . = 0x40;

    .text.nov_patchable : {
        FILL(0x90)
        KEEP(*(.text.nov_patchable))
        KEEP(*(.text.nov_patchable.*))
        . = ALIGN(64);
    }

    .text : {
        *(.text.rx_entry)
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

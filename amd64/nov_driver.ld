OUTPUT_FORMAT("elf64-x86-64")

SECTIONS
{
    . = 0;

    .nov_header 0x0 : {
        KEEP(*(.nov_header))
    }

    . = 0x40;

    .text : {
        FILL(0x90)
        *(.text.rx_entry)
        /* Keep patch slots at the same file offset for every CPU build.
           Leave a bounded area for rx_entry, whose size may vary by -march. */
        . = 0x800;
        __nov_patchable_start = .;
        KEEP(*(.text.nov_patchable))
        KEEP(*(.text.nov_patchable.*))
        . = ALIGN(64);
        __nov_patchable_end = .;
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

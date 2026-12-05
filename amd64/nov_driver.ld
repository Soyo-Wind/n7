OUTPUT_FORMAT("elf64-x86-64")
ENTRY(nov_serial_write)

SECTIONS
{
    . = 0x0;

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

    .bss : {
        *(.bss*)
        *(COMMON)
    }

    .nov_header (NOLOAD) : {
        KEEP(*(.nov_header))
    }

    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}

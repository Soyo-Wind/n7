OUTPUT_FORMAT("elf64-x86-64")
ENTRY(nov_serial_write)

SECTIONS
{
    . = 0x0;

    .text : {
        /* 通常の関数 (uart_init, uart_putc) を先に配置し、
           nov_serial_write のオフセットが 0 にならないようにする */
        *(.text)
        *(.text.*)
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

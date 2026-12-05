OUTPUT_FORMAT("elf64-x86-64")
ENTRY(nov_serial_write)

SECTIONS
{
    . = 0x0;

    /* 1. 先頭 64 バイト (0x00 〜 0x3F) にヘッダを配置 */
    .nov_header : {
        KEEP(*(.nov_header))
        . = 64; /* 64バイト境界までパディングを保証 */
    }

    /* 2. 64バイト目 (0x40) 以降にコードとデータを配置 */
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

    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}

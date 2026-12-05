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

    /* pack_nov.py が ELF から読み取って .nov ファイルのヘッダに埋めるため、
       最終的な .raw バイナリ（コード本体）からは除外（または末尾配置） */
    /DISCARD/ : {
        *(.nov_header)
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}

OUTPUT_FORMAT("elf64-x86-64")
ENTRY(nov_serial_write)

SECTIONS
{
    . = 0x0;

    .text : {
        BYTE(0x90);          /* ★追加: オフセット0回避用の1バイトNOP */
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

OUTPUT_FORMAT("elf64-x86-64")
OUTPUT_ARCH(i386:x86-64)

SECTIONS
{
    /* PIC前提 */
    . = 0x0;

    /* 1. ファイル先頭: 64バイト固定長の nov_drv_header_t */
    .header : {
        KEEP(*(.nov_header))
    }

    /* ヘッダサイズ保証 */
    ASSERT(SIZEOF(.header) == 64, "ERROR: .nov_header must be strictly 64 bytes!");

    /* 2. .textと.rodataのみを連続配置 */
    /*    この塊がそのままDRAMのRXページへコピーされる */
    .text : ALIGN(16) {
        *(.text .text.*)
        *(.rodata .rodata.*)
    }

    /* 3. グローバル変数・静的変数・リロケーションテーブルの完全禁止 */
    .forbidden : {
        *(.data .data.*)
        *(.bss .bss.*)
        *(COMMON)
        *(.got .got.*)
        *(.plt .plt.*)
        *(.rela.*)
    }

    /* 混入時リンクを失敗させる */
    ASSERT(SIZEOF(.forbidden) == 0, "ERROR: Global/static variables (.data/.bss) and GOT/PLT relocations are strictly forbidden in Nov drivers!");

    /* デバッグ情報や不要なセクションを破棄 */
    /DISCARD/ : {
        *(.comment)
        *(.note.*)
        *(.eh_frame*)
    }
}

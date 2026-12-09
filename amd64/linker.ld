ENTRY(_start)
OUTPUT_FORMAT("elf64-x86-64")

LOADER_OBJS = build/boot_entry.o build/boot.o build/mmu.o build/nov_load.o build/nov_trampoline.o;

SECTIONS
{
    /* Loader at 8 MiB. */
    . = 0x00800000;

    .boot : ALIGN(4096) {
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
        build/nov_trampoline.o(.rodata*)
    }

    .data : ALIGN(4096) {
        build/boot_entry.o(.data*)
        build/boot.o(.data*)
        build/mmu.o(.data*)
        build/nov_load.o(.data*)
        build/nov_trampoline.o(.data*)
    }

    .bss : ALIGN(4096) {
        __bss_start = .;
        build/boot_entry.o(.bss* COMMON)
        build/boot.o(.bss* COMMON)
        build/mmu.o(.bss* COMMON)
        build/nov_load.o(.bss* COMMON)
        build/nov_trampoline.o(.bss* COMMON)
        __bss_end = .;
    }

    /* ローダーが16MiBのペイロード領域に食い込んでいないかビルド時に自動チェック */
    ASSERT(. <= 0x01000000, "Error: Loader exceeds 8 MiB limit and overlaps with .payload!")

    /* Payload at 16 MiB. */
    . = 0x01000000;
    .payload : ALIGN(4096) {
        build/payload.o(.text* .rodata* .data*)
    }

    /* ペイロードのBSSを分離し、ファイルサイズ肥大化を防止 */
    .payload.bss (NOLOAD) : ALIGN(4096) {
        build/payload.o(.bss* COMMON)
    }

    /* 不要なデバッグ・メタデータセクションの破棄 */
    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}

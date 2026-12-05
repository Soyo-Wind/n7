#!/usr/bin/env bash
set -euo pipefail

# --- ツールチェーン・環境変数（必要に応じて環境変数で上書き可能） ---
CC="${CC:-gcc}"
LD="${LD:-ld}"
OBJCOPY="${OBJCOPY:-objcopy}"
PYTHON="${PYTHON:-python3}"
QEMU="${QEMU:-qemu-system-x86_64}"

BUILD_DIR="build"

CFLAGS_COMMON=(
    -std=c99
    -ffreestanding
    -fno-builtin
    -fno-stack-protector
    -mno-red-zone
    -fno-asynchronous-unwind-tables
    -O2
    -Wall
    -Wextra
    -Iheader
)

# ドライバ専用フラグ: 完全PIC、GOT/PLT禁止
CFLAGS_DRV=("${CFLAGS_COMMON[@]}" -fPIC -fno-plt)

# ローダー・ペイロード用フラグ
CFLAGS_BOOT=("${CFLAGS_COMMON[@]}" -mcmodel=kernel -fno-pic)

adjust() {
    find . \( -name "*.h" -o -name "*.c" \) -exec sed -i 's/\xC2\xA0/ /g' {} +
}

clean() {
    echo "[CLEAN] Removing ${BUILD_DIR}/"
    rm -rf "${BUILD_DIR}"
}

build() {
    mkdir -p "${BUILD_DIR}"

    echo "[1/3] Building driver: serial_debug.nov"
    "${CC}" "${CFLAGS_DRV[@]}" -c driver/debug/serial_debug.c -o "${BUILD_DIR}/serial_debug.o"
    "${LD}" -T linker/nov_driver.ld -nostdlib --no-dynamic-linker \
        "${BUILD_DIR}/serial_debug.o" -o "${BUILD_DIR}/serial_debug.elf"
    "${OBJCOPY}" -O binary "${BUILD_DIR}/serial_debug.elf" "${BUILD_DIR}/serial_debug.raw"
    "${PYTHON}" script/pack_nov.py \
        "${BUILD_DIR}/serial_debug.elf" \
        "${BUILD_DIR}/serial_debug.raw" \
        "${BUILD_DIR}/serial_debug.nov"

    echo "[2/3] Compiling loader & payload objects"
    "${CC}" "${CFLAGS_BOOT[@]}" -c amd64/boot_entry.S     -o "${BUILD_DIR}/boot_entry.o"
    "${CC}" "${CFLAGS_BOOT[@]}" -c amd64/nov_trampoline.S -o "${BUILD_DIR}/nov_trampoline.o"
    "${CC}" "${CFLAGS_BOOT[@]}" -c amd64/mmu.c            -o "${BUILD_DIR}/mmu.o"
    "${CC}" "${CFLAGS_BOOT[@]}" -c core/nov_load.c         -o "${BUILD_DIR}/nov_load.o"
    "${CC}" "${CFLAGS_BOOT[@]}" -c payload/main.c       -o "${BUILD_DIR}/payload.o"

    echo "[3/3] Linking final image: ${BUILD_DIR}/nov_boot.elf"
    "${LD}" -T linker/boot.ld -nostdlib \
        "${BUILD_DIR}/boot_entry.o" \
        "${BUILD_DIR}/nov_trampoline.o" \
        "${BUILD_DIR}/mmu.o" \
        "${BUILD_DIR}/nov_load.o" \
        "${BUILD_DIR}/payload.o" \
        -o "${BUILD_DIR}/nov_boot.elf"

    echo "[OK] Build complete: ${BUILD_DIR}/nov_boot.elf"
}

run() {
    build
    echo "[RUN] Checking ${BUILD_DIR}"
    ls ${BUILD_DIR}
    echo "[RUN] Converse ELF-Type ${BUILD_DIR}/nov_boot.elf"
    objcopy -O elf32-i386 ${BUILD_DIR}/nov_boot.elf ${BUILD_DIR}/nov_boot32.elf
    echo "[QEMU] Booting ${BUILD_DIR}/nov_boot32.elf..."
    exec "${QEMU}" -kernel "${BUILD_DIR}/nov_boot32.elf" -serial stdio -display none -no-reboot
}

adjust

case "${1:-build}" in
    build)
        build
        ;;
    run)
        run
        ;;
    clean)
        clean
        ;;
    *)
        echo "Usage: $0 [build|run|clean]" >&2
        exit 1
        ;;
esac

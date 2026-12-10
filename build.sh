#!/usr/bin/env bash
set -euo pipefail

CC="${CC:-clang}"
LD="${LD:-ld.lld}"
OBJCOPY="${OBJCOPY:-llvm-objcopy}"
PYTHON="${PYTHON:-python3}"
QEMU="${QEMU:-qemu-system-x86_64}"
ARCH="${ARCH:-amd64}"
BUILD_DIR="build"
QEMUARGS="${2:--cpu qemu64}"

TARGET="x86_64-none-elf"

ASFLAGS_COMMON=(
    --target="${TARGET}"
    -std=c99
    -Wall -Wextra
    -Iheader -I"$ARCH"
)
CFLAGS_COMMON=(
    --target="${TARGET}"
    -std=c99 -ffreestanding -fno-builtin -fno-stack-protector
    -mno-red-zone -fno-asynchronous-unwind-tables -Wall -Wextra
    -Icore -Iheader -I"$ARCH"
)
# Give the generic build an explicit baseline so the per-level substitutions
# below actually produce distinct v2/v3/v4 driver objects.
CFLAGS_DRV=("${CFLAGS_COMMON[@]}" -O3 -flto=thin -DNDEBUG -march=x86-64 -fPIC -fno-plt)
CFLAGS_DRV_V2=("${CFLAGS_DRV[@]/-march=x86-64/-march=x86-64-v2}")
CFLAGS_DRV_V3=("${CFLAGS_DRV[@]/-march=x86-64/-march=x86-64-v3}")
CFLAGS_DRV_V4=("${CFLAGS_DRV[@]/-march=x86-64/-march=x86-64-v4}")
ASFLAGS_BOOT=("${ASFLAGS_COMMON[@]}" -march=x86-64 -fno-pic)
CFLAGS_BOOT=("${CFLAGS_COMMON[@]}" -march=x86-64 -Oz -flto -ffunction-sections -fdata-sections -mcmodel=small -fno-pic)

adjust() {
    echo "[ADJUST] Removing non-breaking spaces from source files..."
    "${PYTHON}" -c '
import glob
for filepath in glob.glob("**/*.h", recursive=True) + glob.glob("**/*.c", recursive=True):
    with open(filepath, "rb") as f:
        content = f.read()
    new_content = content.replace(b"\xC2\xA0", b" ")
    if content != new_content:
        with open(filepath, "wb") as f:
            f.write(new_content)
        print(f"  Fixed: {filepath}")
'
}

clean() {
    echo "[CLEAN] Removing ${BUILD_DIR}/"
    rm -rf "${BUILD_DIR}"
}

build() {
    mkdir -p "${BUILD_DIR}"

    echo "[1/3] Building driver images"
    for col in $(cat drvlist); do
        type=$(echo ${col} | cut -d ':' -f 1)
        place=driver/$(echo ${col} | cut -d ':' -f 2)
        label=$(echo ${col} | cut -d ':' -f 3)
        tag=$(echo ${col} | cut -d ':' -f 4)
        echo "[BUILD] Building ${place}"
        if [ $type = 'c' ]; then
            "${CC}" "${CFLAGS_DRV[@]}" -c "${place}" -o "${BUILD_DIR}/${label}_base.o"
            "${CC}" "${CFLAGS_DRV_V2[@]}" -c "${place}" -o "${BUILD_DIR}/${label}_v2.o"
            "${CC}" "${CFLAGS_DRV_V3[@]}" -c "${place}" -o "${BUILD_DIR}/${label}_v3.o"
            "${CC}" "${CFLAGS_DRV_V4[@]}" -c "${place}" -o "${BUILD_DIR}/${label}_v4.o"
        fi

        "${LD}" -e 0 -T amd64/nov_driver.ld -nostdlib --no-dynamic-linker "${BUILD_DIR}/${label}_base.o" -o "${BUILD_DIR}/${label}_base.elf"
        "${OBJCOPY}" -O binary "${BUILD_DIR}/${label}_base.elf" "${BUILD_DIR}/${label}_base.raw"

        for level in v2 v3 v4; do
            "${LD}" -e 0 -T amd64/nov_driver.ld -nostdlib --no-dynamic-linker "${BUILD_DIR}/${label}_${level}.o" -o "${BUILD_DIR}/${label}_${level}.elf"
            "${OBJCOPY}" -O binary "${BUILD_DIR}/${label}_${level}.elf" "${BUILD_DIR}/${label}_${level}.raw"
        done

        "${PYTHON}" script/pack_nov.py \
            "${BUILD_DIR}/${label}_base.elf" "${BUILD_DIR}/${label}_base.raw" \
            "${BUILD_DIR}/${label}_v2.elf" "${BUILD_DIR}/${label}_v2.raw" \
            "${BUILD_DIR}/${label}_v3.elf" "${BUILD_DIR}/${label}_v3.raw" \
            "${BUILD_DIR}/${label}_v4.elf" "${BUILD_DIR}/${label}_v4.raw" \
            "${BUILD_DIR}/${label}.nov" "${tag}" 64
    done

    echo "[2/3] Compiling loader and payload objects"
    "${CC}" "${ASFLAGS_BOOT[@]}" -c ${ARCH}/boot_entry.s -o "${BUILD_DIR}/boot_entry.o"
    "${CC}" "${ASFLAGS_BOOT[@]}" -c ${ARCH}/nov_trampoline.s -o "${BUILD_DIR}/nov_trampoline.o"
    "${CC}" "${CFLAGS_BOOT[@]}" -c ${ARCH}/boot.c -o "${BUILD_DIR}/boot.o"
    "${CC}" "${CFLAGS_BOOT[@]}" -c ${ARCH}/mmu.c -o "${BUILD_DIR}/mmu.o"
    "${CC}" "${CFLAGS_BOOT[@]}" -c ${ARCH}/console.c -o "${BUILD_DIR}/console.o"
    "${CC}" "${CFLAGS_BOOT[@]}" -c core/nov_load.c -o "${BUILD_DIR}/nov_load.o"
    "${CC}" "${CFLAGS_BOOT[@]}" -c payload/main.c -o "${BUILD_DIR}/payload.o"

    echo "[3/3] Linking final image: ${BUILD_DIR}/nov_boot.elf"
    "${LD}" --gc-sections -T amd64/linker.ld -nostdlib \
        "${BUILD_DIR}/boot_entry.o" \
        "${BUILD_DIR}/nov_trampoline.o" \
        "${BUILD_DIR}/mmu.o" \
        "${BUILD_DIR}/console.o" \
        "${BUILD_DIR}/nov_load.o" \
        "${BUILD_DIR}/boot.o" \
        "${BUILD_DIR}/payload.o" \
        -o "${BUILD_DIR}/nov_boot.elf"

    echo "[OK] Build complete: ${BUILD_DIR}/nov_boot.elf (size: $(ls -lh "${BUILD_DIR}/nov_boot.elf" | cut -d ' ' -f 5)($(ls -l "${BUILD_DIR}/nov_boot.elf" | cut -d ' ' -f 5)))"
}

run() {
    echo "[RUN] Converse ELF-Type ${BUILD_DIR}/nov_boot.elf"
    "${OBJCOPY}" -O elf32-i386 "${BUILD_DIR}/nov_boot.elf" "${BUILD_DIR}/nov_boot32.elf"
    echo "[RUN] Booting QEMU; expected shutdown exits with status 0 or 33"
    set +e
    timeout 10s "${QEMU}" \
        -kernel "${BUILD_DIR}/nov_boot32.elf" \
        -serial stdio \
        -display none \
        -device isa-debug-exit,iobase=0xf4,iosize=0x04 \
        $QEMUARGS \
        -no-reboot
    status=$?
    set -e

    if [[ ${status} -eq 0 || ${status} -eq 33 ]]; then
        echo "[OK] Guest powered off (QEMU exit status ${status})"
        return 0
    fi
    echo "[ERROR] QEMU exited with status ${status}" >&2
    return "${status}"
}

adjust

case "${1:-build}" in
    build) build ;;
    run) run ;;
    clean) clean ;;
    *) echo "Usage: $0 [build|run|clean]" >&2; exit 1 ;;
esac

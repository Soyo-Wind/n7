#!/usr/bin/env bash
set -euo pipefail

: "${CC:=clang}"
: "${LD:=ld.lld}"
: "${OBJCOPY:=llvm-objcopy}"
: "${OBJDUMP:=llvm-objdump-22}"
: "${PYTHON:=python3}"
: "${QEMU:=qemu-system-x86_64}"
: "${ARCH:=amd64}"
export OBJDUMP

BUILD_DIR="build"
BUILD_DRV="${BUILD_DIR}/driver"
QEMUARGS="${2:--cpu qemu64}"
TARGET="x86_64-none-elf"
DRV_LD="${ARCH}/nov_driver.ld"

ASFLAGS_COMMON=(--target="${TARGET}" -std=c99 -Wall -Wextra -Iheader -I"${ARCH}")
CFLAGS_COMMON=("${ASFLAGS_COMMON[@]}" -ffreestanding -fno-builtin -fno-stack-protector -mno-red-zone -fno-asynchronous-unwind-tables -Icore)

CFLAGS_DRV_BASE=("${CFLAGS_COMMON[@]}" -O2 -flto=thin -DNDEBUG -march=x86-64 -fPIC -fno-plt)
CFLAGS_DRV_V2=("${CFLAGS_DRV_BASE[@]/-march=x86-64/-march=x86-64-v2}" -DNOV_TARGET_V2)
CFLAGS_DRV_V3=("${CFLAGS_DRV_BASE[@]/-march=x86-64/-march=x86-64-v3}" -DNOV_TARGET_V2)
CFLAGS_DRV_V4=("${CFLAGS_DRV_BASE[@]/-march=x86-64/-march=x86-64-v4}" -DNOV_TARGET_V2)

ASFLAGS_BOOT=("${ASFLAGS_COMMON[@]}" -march=x86-64 -fno-pic)
CFLAGS_BOOT=("${CFLAGS_COMMON[@]}" -march=x86-64 -Oz -flto -ffunction-sections -fdata-sections -mcmodel=small -fno-pic)

adjust() {
    echo "[ADJUST] Removing non-breaking spaces from source files..."
    "${PYTHON}" - <<'EOF'
import glob

for path in glob.glob("**/*.[ch]", recursive=True):
    with open(path, "rb") as f:
        data = f.read()
    fixed = data.replace(b"\xC2\xA0", b" ")
    if fixed != data:
        with open(path, "wb") as f:
            f.write(fixed)
        print(f"  Fixed: {path}")
EOF
}

clean() {
    echo "[CLEAN] Removing ${BUILD_DIR}/"
    rm -rf "${BUILD_DIR}"
}

link_driver_variant() {
    local obj="$1" base_out="$2"
    "${LD}" -e 0 -T "${DRV_LD}" -nostdlib --no-dynamic-linker \
        --build-id=none \
        "${obj}" -o "${base_out}.elf"
    "${OBJCOPY}" -O binary "${base_out}.elf" "${base_out}.raw"
}

build_drivers() {
    mkdir -p "${BUILD_DRV}"
    echo "[1/3] Building driver images"
    while IFS=: read -r type src label tag; do
        [[ -z "${type}" || "${type}" == \#* ]] && continue
        local place="driver/${src}"
        echo "[BUILD] Building ${place}"

        if [[ "${type}" == "c" ]]; then
            "${CC}" "${CFLAGS_DRV_BASE[@]}" -c "${place}" -o "${BUILD_DRV}/${label}_base.o"
            "${CC}" "${CFLAGS_DRV_V2[@]}"   -c "${place}" -o "${BUILD_DRV}/${label}_v2.o"
            "${CC}" "${CFLAGS_DRV_V3[@]}" -c "${place}" -o "${BUILD_DRV}/${label}_v3.o"
            "${CC}" "${CFLAGS_DRV_V4[@]}" -c "${place}" -o "${BUILD_DRV}/${label}_v4.o"
        fi

        local pack_args=()
        for level in base v2 v3 v4; do
            local base_prefix="${BUILD_DRV}/${label}_${level}"
            local prefix="${base_prefix}.npack"
            link_driver_variant "${base_prefix}.o" "${base_prefix}"
            pack_args+=("${base_prefix}.elf" "${base_prefix}.raw")
        done

        "${PYTHON}" script/pack_nov.py "${pack_args[@]}" "${BUILD_DRV}/${label}.nov" "${tag}"
    done < drvlist
    rm -f "${BUILD_DRV}/*.raw" "${BUILD_DRV}/*.elf" "${BUILD_DRV}/*.o" "${BUILD_DRV}/*.npack"
}

build_loader_and_payload() {
    echo "[2/3] Compiling loader and payload objects"
    local asm_srcs=("${ARCH}/boot_entry.s" "${ARCH}/nov_trampoline.s")
    local c_srcs=("${ARCH}/boot.c" "${ARCH}/mmu.c" "${ARCH}/console.c" "core/nov_load.c" "payload/main.c")
    local objs=()

    for src in "${asm_srcs[@]}"; do
        local obj="${BUILD_DIR}/$(basename "${src%.s}.o")"
        "${CC}" "${ASFLAGS_BOOT[@]}" -c "${src}" -o "${obj}"
        objs+=("${obj}")
    done

    for src in "${c_srcs[@]}"; do
        local name
        name="$(basename "${src%.c}")"
        [[ "${name}" == "main" ]] && name="payload"
        local obj="${BUILD_DIR}/${name}.o"
        "${CC}" "${CFLAGS_BOOT[@]}" -c "${src}" -o "${obj}"
        objs+=("${obj}")
    done

    echo "[3/3] Linking final image: ${BUILD_DIR}/nov_boot.elf"
    "${LD}" --gc-sections -T "${ARCH}/linker.ld" -nostdlib "${objs[@]}" -o "${BUILD_DIR}/nov_boot.elf"

    local human_size byte_size
    human_size=$(ls -lh "${BUILD_DIR}/nov_boot.elf" | awk '{print $5}')
    byte_size=$(ls -l "${BUILD_DIR}/nov_boot.elf" | awk '{print $5}')
    echo "[OK] Build complete: ${BUILD_DIR}/nov_boot.elf (size: ${human_size}(${byte_size}))"
}

build() {
    mkdir -p "${BUILD_DIR}"
    build_drivers
    build_loader_and_payload
}

run() {
    local elf32="${BUILD_DIR}/nov_boot32.elf"
    echo "[RUN] Convert ELF-Type ${BUILD_DIR}/nov_boot.elf"
    "${OBJCOPY}" -O elf32-i386 "${BUILD_DIR}/nov_boot.elf" "${elf32}"

    echo "[RUN] Booting QEMU; expected shutdown exits with status 0 or 33"
    local status=0
    timeout 10s "${QEMU}" \
        -kernel "${elf32}" \
        -serial stdio \
        -display none \
        -device isa-debug-exit,iobase=0xf4,iosize=0x04 \
        ${QEMUARGS} \
        -no-reboot || status=$?

    if [[ "${status}" -eq 0 || "${status}" -eq 33 ]]; then
        echo "[OK] Guest powered off (QEMU exit status ${status})"
        return 0
    fi

    echo "[ERROR] QEMU exited with status ${status}" >&2
    return "${status}"
}

adjust

case "${1:-build}" in
    build) build ;;
    run)   run   ;;
    clean) clean ;;
    *)     echo "Usage: $0 [build|run|clean]" >&2; exit 1 ;;
esac

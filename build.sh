#!/usr/bin/env bash
set -euo pipefail

trans_arch_name() {
    if [ $1 == "amd64" ]; then
        echo "x86-64"
    else
        echo $1
    fi
}

: "${CC:=clang}"
: "${LD:=ld.lld}"
: "${OBJCOPY:=llvm-objcopy}"
: "${OBJDUMP:=llvm-objdump}"
: "${PYTHON:=python3}"
: "${QEMU:=qemu-system-x86_64}"
: "${QEMUARGS:=-cpu qemu64}"
: "${ARCH:=amd64}"
export OBJDUMP

ARCHT=$(trans_arch_name "${ARCH}")
BUILD_DIR="build"
BUILD_DRV="${BUILD_DIR}/driver"
BUILD_LOAD="${BUILD_DIR}/nov"
BUILD_PAYLOAD="${BUILD_DIR}/payload"
TARGET="x86_64-unknown-none-elf"
DRV_LD="${ARCH}/nov_driver.ld"
OBJS=()

ASFLAGS_COMMON=(--target="${TARGET}" -std=c99 -Wall -Wextra -Iheader -I"${ARCH}")
CFLAGS_COMMON=("${ASFLAGS_COMMON[@]}" -ffreestanding -fno-builtin -fno-stack-protector -mno-red-zone -fno-asynchronous-unwind-tables)

CFLAGS_DRV_BASE=("${CFLAGS_COMMON[@]}" -O2 -flto=thin -DNDEBUG -march=${ARCHT} -fPIC -fno-plt -Idriver)
CFLAGS_DRV_V2=("${CFLAGS_DRV_BASE[@]/-march=${ARCHT}/-march=${ARCHT}-v2}" -DNOV_TARGET_V2)
CFLAGS_DRV_V3=("${CFLAGS_DRV_BASE[@]/-march=${ARCHT}/-march=${ARCHT}-v3}" -DNOV_TARGET_V2)
CFLAGS_DRV_V4=("${CFLAGS_DRV_BASE[@]/-march=${ARCHT}/-march=${ARCHT}-v4}" -DNOV_TARGET_V2)

ASFLAGS_BOOT=("${ASFLAGS_COMMON[@]}" -march=${ARCHT} -fno-pic)
DATALAYOUT="e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
LLFLAGS_BOOT=(--target="${TARGET}" -Oz -fno-asynchronous-unwind-tables)
CFLAGS_BOOT=("${CFLAGS_COMMON[@]}" -march=${ARCHT} -Oz -flto -ffunction-sections -fdata-sections -mcmodel=small -fno-pic -Icore)

CFLAGS_PAYLOAD=("${CFLAGS_COMMON[@]}" -march=${ARCHT} -O3 -flto -ffunction-sections -fdata-sections -mcmodel=small -fno-pic)


adjust() {
    echo "Removing non-breaking spaces from source files..."
    "${PYTHON}" - <<'EOF'
import glob

for path in glob.glob("**/*.[ch]", recursive=True):
    with open(path, "rb") as f:
        data = f.read()
    fixed = data.replace(b"\xC2\xA0", b" ")
    if fixed != data:
        with open(path, "wb") as f:
            f.write(fixed)
        print(f"    Fixed {path}")
EOF
}

clean() {
    echo "Removing ${BUILD_DIR}/"
    rm -rf "${BUILD_DIR}"
}

link_driver_variant() {
    local obj="$1" base_out="$2"
    "${LD}" -e 0 -T "${DRV_LD}" -nostdlib --no-dynamic-linker \
        --build-id=none \
        "${obj}" "${BUILD_DRV}/io.o" "${BUILD_DRV}/cpu.o" -o "${base_out}.elf"
    "${OBJCOPY}" -O binary "${base_out}.elf" "${base_out}.raw"
}

build_drivers() {
    echo "[1/4] Compiling driver images"
    mkdir -p "${BUILD_DRV}"

    # ドライバリンク用の io.o / cpu.o を先にコンパイル（-fPIC）
    for src in "core/io" "core/cpu"; do
        local out_obj="${BUILD_DRV}/$(basename "${src}").o"
        echo "    Compiling ${src}.n21 (for driver)"
        n21c.py "${src}.n21" "${ARCH}-v1" | "${CC}" "${ASFLAGS_COMMON[@]}" -march=${ARCHT} -fPIC -x assembler -c - -o "${out_obj}"
    done

    while IFS=: read -r type src label tag; do
        [[ -z "${type}" || "${type}" == \#* ]] && continue
        local place="driver/${src}"
        echo "    Compiling ${place}"

        if [[ "${type}" == "c" ]]; then
            "${CC}" "${CFLAGS_DRV_BASE[@]}" -c "${place}" -o "${BUILD_DRV}/${label}_base.o"
            "${CC}" "${CFLAGS_DRV_V2[@]}"   -c "${place}" -o "${BUILD_DRV}/${label}_v2.o"
            "${CC}" "${CFLAGS_DRV_V3[@]}" -c "${place}" -o "${BUILD_DRV}/${label}_v3.o"
            "${CC}" "${CFLAGS_DRV_V4[@]}" -c "${place}" -o "${BUILD_DRV}/${label}_v4.o"
        fi

        local pack_args=()
        for level in base v2 v3 v4; do
            local prefix="${BUILD_DRV}/${label}_${level}"
            link_driver_variant "${prefix}.o" "${prefix}"
            pack_args+=("${prefix}.elf" "${prefix}.raw")
        done

        echo "    Packing ${place}"
        "${PYTHON}" script/pack_nov.py "${pack_args[@]}" "${BUILD_DRV}/${label}.nov" "${tag}"
        echo "EMBED_DRIVER \"build/driver/${label}.nov\"" >> drvlist-name
    done < drvlist
}

build_payload() {
    echo "[3/4] Compiling payload objects"
    mkdir -p "${BUILD_PAYLOAD}"
    local c_payload=("payload/main")

    for src in "${c_payload[@]}"; do
        local obj="${BUILD_PAYLOAD}/$(basename "${src}").o"
        echo "    Compiling ${src}.c"
        "${CC}" "${CFLAGS_PAYLOAD[@]}" -c "${src}.c" -o "${obj}"
        OBJS+=("${obj}")
    done
}

build_loader() {
    echo "[2/4] Compiling loader objects"
    mkdir -p "${BUILD_LOAD}"
    local n21_srcs=("core/boot_entry" "core/io" "core/cpu")
    local asm_srcs=("${ARCH}/nov_trampoline")
    local ll_srcs=("core/boot")
    local c_srcs=("${ARCH}/mmu" "${ARCH}/console" "core/nov_load")

    for src in "${n21_srcs[@]}"; do
        local obj="${BUILD_LOAD}/$(basename "${src}.o")"
        echo "    Compiling ${src}.n21"
        n21c.py "${src}.n21" "${ARCH}-v1" | "${CC}" "${ASFLAGS_BOOT[@]}" -x assembler -c - -o "${obj}"
        OBJS+=("${obj}")
    done

    for src in "${asm_srcs[@]}"; do
        local obj="${BUILD_LOAD}/$(basename "${src}.o")"
        echo "    Compiling ${src}.s"
        "${CC}" "${ASFLAGS_BOOT[@]}" -c "${src}.s" -o "${obj}"
        OBJS+=("${obj}")
    done

    for src in "${ll_srcs[@]}"; do
        local ll_in="${src}.ll"
        local ll_tmp="${BUILD_LOAD}/$(basename "${src}").configured.ll"
        local obj="${BUILD_LOAD}/$(basename "${src}").o"
        echo "    Compiling ${ll_in}"
        {
            echo "target datalayout = \"${DATALAYOUT}\""
            echo "target triple = \"${TARGET}\""
            cat "${ll_in}"
        } > "${ll_tmp}"
        "${CC}" "${LLFLAGS_BOOT[@]}" -c "${ll_tmp}" -o "${obj}"
        rm "${ll_tmp}"
        OBJS+=("${obj}")
    done

    for src in "${c_srcs[@]}"; do
        local obj="${BUILD_LOAD}/$(basename "${src}").o"
        echo "    Compiling ${src}.c"
        "${CC}" "${CFLAGS_BOOT[@]}" -c "${src}.c" -o "${obj}"
        OBJS+=("${obj}")
    done
}

link_image() {
    echo "[4/4] Linking final image: ${BUILD_DIR}/nov_boot.elf"
    "${LD}" --gc-sections -T "${ARCH}/linker.ld" -nostdlib "${OBJS[@]}" -o "${BUILD_DIR}/nov_boot.elf"
}

build() {
    mkdir -p "${BUILD_DIR}"
    build_drivers
    build_loader
    build_payload
    link_image

    local human_size byte_size
    human_size=$(ls -lh "${BUILD_DIR}/nov_boot.elf" | awk '{print $5}')
    byte_size=$(ls -l "${BUILD_DIR}/nov_boot.elf" | awk '{print $5}')
    echo "Build complete: ${BUILD_DIR}/nov_boot.elf (size: ${human_size}(${byte_size}))"
}

run() {
    local elf32="${BUILD_DIR}/nov_boot32.elf"
    "${OBJCOPY}" -O elf32-i386 "${BUILD_DIR}/nov_boot.elf" "${elf32}"

    local status=0
    timeout 10s "${QEMU}" \
        -kernel "${elf32}" \
        -serial stdio \
        -display none \
        -device isa-debug-exit,iobase=0xf4,iosize=0x04 \
        ${QEMUARGS} \
        -no-reboot || status=$?

    echo "QEMU exited with status ${status}" >&2
    return "${status}"
}

clean_art() {
    echo "Cleaning for artifacts"
    find "${BUILD_DRV}" -maxdepth 1 -type f ! -name "*.nov" -delete
    rm -rf "${BUILD_PAYLOAD}"
}

adjust

case "${1:-build}" in
    build) build ;;
    run)   run   ;;
    clean) clean ;;
    art)   clean_art ;;
    *)     echo "Usage $0 [build|run|clean|art]" >&2; exit 1 ;;
esac

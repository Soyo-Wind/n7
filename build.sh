#!/usr/bin/env bash
set -euo pipefail

trans_arch_name() {
    local arch="\${1:-}"
    if [[ "\${arch}" == "amd64" ]]; then
        echo "x86-64"
    else
        echo "\${arch}"
    fi
}

: "\${CC:=clang}"
: "\${LD:=ld.lld}"
: "\${OBJCOPY:=llvm-objcopy}"
: "\${OBJDUMP:=llvm-objdump}"
: "\${PYTHON:=python3}"
: "\${QEMU:=qemu-system-x86_64}"
: "\${QEMUARGS:=-cpu qemu64}"
: "\${ARCH:=amd64}"
export OBJDUMP

ARCHT="$(trans_arch_name "${ARCH}")"
BUILD_DIR="build"
BUILD_DRV="\${BUILD_DIR}/driver"
BUILD_LOAD="\${BUILD_DIR}/nov"
BUILD_PAYLOAD="\${BUILD_DIR}/payload"
DRVLIST_OUT="\${BUILD_DIR}/drvlist-name"
TARGET="x86_64-unknown-none-elf"
DRV_LD="\${ARCH}/nov_driver.ld"
OBJS=()

ASFLAGS_COMMON=(--target="${TARGET}" -std=c99 -Wall -Wextra -Iheader -I"${ARCH}")
CFLAGS_COMMON=("\${ASFLAGS_COMMON[@]}" -ffreestanding -fno-builtin -fno-stack-protector -mno-red-zone -fno-asynchronous-unwind-tables)

CFLAGS_DRV_BASE=("${CFLAGS_COMMON[@]}" -O2 -flto=thin -DNDEBUG -march="${ARCHT}" -fPIC -fno-plt -Idriver)
CFLAGS_DRV_V2=("\${CFLAGS_DRV_BASE[@]/-march=${ARCHT}/-march=${ARCHT}-v2}" -DNOV_TARGET_V2)
CFLAGS_DRV_V3=("\${CFLAGS_DRV_BASE[@]/-march=${ARCHT}/-march=${ARCHT}-v3}" -DNOV_TARGET_V3)
CFLAGS_DRV_V4=("\${CFLAGS_DRV_BASE[@]/-march=${ARCHT}/-march=${ARCHT}-v4}" -DNOV_TARGET_V4)

ASFLAGS_BOOT=("${ASFLAGS_COMMON[@]}" -march="${ARCHT}" -fno-pic)
DATALAYOUT="e-m:e-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-f80:128-n8:16:32:64-S128"
LLFLAGS_BOOT=(--target="\${TARGET}" -Oz -fno-asynchronous-unwind-tables)
CFLAGS_BOOT=("${CFLAGS_COMMON[@]}" -march="${ARCHT}" -Oz -flto -ffunction-sections -fdata-sections -mcmodel=small -fno-pic -Icore)

CFLAGS_PAYLOAD=("${CFLAGS_COMMON[@]}" -march="${ARCHT}" -O3 -flto -ffunction-sections -fdata-sections -mcmodel=small -fno-pic)

append_summary() {
    if [[ -n "\${GITHUB_STEP_SUMMARY:-}" ]]; then
        cat >> "\${GITHUB_STEP_SUMMARY}"
    else
        cat > /dev/null
    fi
}

mangle_name() {
    local p="\${1#./}"
    p="\${p%.*}"
    echo "\${p//\//_}"
}

adjust() {
    echo "Removing non-breaking spaces from source files..."
    "\${PYTHON}" - <<'EOF'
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
    echo "Removing \${BUILD_DIR}/"
    rm -rf "\${BUILD_DIR}"
}

link_driver_variant() {
    local obj="\$1"
    local base_out="\$2"
    "${LD}" -e 0 -T "${DRV_LD}" -nostdlib --no-dynamic-linker \
        --build-id=none \
        "${obj}" -o "${base_out}.elf"
    "\${OBJCOPY}" -O binary "${base_out}.elf" "${base_out}.raw"
}

build_drivers() {
    echo "[1/4] Compiling driver images"
    mkdir -p "\${BUILD_DRV}"
    : > "\${DRVLIST_OUT}"

    while IFS=: read -r type src label tag || [[ -n "\${type:-}" ]]; do
        type="${type#"${type%%[![:space:]]*}"}"
        type="${type\%"${type##*[![:space:]]}"}"
        [[ -z "${type}" \vert{}\vert{} "${type}" == \#* ]] && continue

        local place="driver/\${src}"
        echo "    Compiling \${place}"

        if [[ "\${type}" == "c" ]]; then
            "\${CC}" "${CFLAGS_DRV_BASE[@]}" -c "${place}" -o "${BUILD_DRV}/${label}_base.o"
            "\${CC}" "${CFLAGS_DRV_V2[@]}"   -c "${place}" -o "${BUILD_DRV}/${label}_v2.o"
            "\${CC}" "${CFLAGS_DRV_V3[@]}"   -c "${place}" -o "${BUILD_DRV}/${label}_v3.o"
            "\${CC}" "${CFLAGS_DRV_V4[@]}"   -c "${place}" -o "${BUILD_DRV}/${label}_v4.o"
        else
            echo "Unsupported driver type '${type}' for${place}" >&2
            return 1
        fi

        local pack_args=()
        local level
        for level in base v2 v3 v4; do
            local prefix="\${BUILD_DRV}/${label}_${level}"
            link_driver_variant "${prefix}.o" "${prefix}"
            pack_args+=("${prefix}.elf" "${prefix}.raw")
        done

        echo "    Packing \${place}"
        "\${PYTHON}" script/pack_nov.py "${pack_args[@]}" "${BUILD_DRV}/${label}.nov" "${tag}"
        printf 'EMBED_DRIVER "%s/%s.nov"\n' "\${BUILD_DRV}" "${label}" >> "${DRVLIST_OUT}"
    done < drvlist
}

build_loader() {
    echo "[2/4] Compiling loader objects"
    mkdir -p "\${BUILD_LOAD}"
    local asm_srcs=("${ARCH}/boot_entry" "${ARCH}/nov_trampoline")
    local ll_srcs=("core/boot")
    local c_srcs=("${ARCH}/mmu" "${ARCH}/console" "core/nov_load")

    local src mangled obj
    for src in "\${asm_srcs[@]}"; do
        mangled="$(mangle_name "${src}.s")"
        obj="${BUILD_LOAD}/${mangled}.o"
        echo "    Compiling \${src}.s"
        "${CC}" "${ASFLAGS_BOOT[@]}" -c "${src}.s" -o "${obj}"
        OBJS+=("\${obj}")
    done

    for src in "\${ll_srcs[@]}"; do
        local ll_in="\${src}.ll"
        mangled="$(mangle_name "${ll_in}")"
        local ll_tmp="${BUILD_LOAD}/${mangled}.configured.ll"
        obj="${BUILD_LOAD}/${mangled}.o"
        echo "    Compiling \${ll_in}"
        {
            printf 'target datalayout = "%s"\n' "\${DATALAYOUT}"
            printf 'target triple = "%s"\n' "\${TARGET}"
            cat "\${ll_in}"
        } > "\${ll_tmp}"
        "${CC}" "${LLFLAGS_BOOT[@]}" -c "${ll_tmp}" -o "${obj}"
        rm -f "\${ll_tmp}"
        OBJS+=("\${obj}")
    done

    for src in "\${c_srcs[@]}"; do
        mangled="$(mangle_name "${src}.c")"
        obj="${BUILD_LOAD}/${mangled}.o"
        echo "    Compiling \${src}.c"
        "${CC}" "${CFLAGS_BOOT[@]}" -c "${src}.c" -o "${obj}"
        OBJS+=("\${obj}")
    done
}

build_payload() {
    echo "[3/4] Compiling payload objects"
    mkdir -p "\${BUILD_PAYLOAD}"
    local c_payload=("payload/main")

    local src mangled obj
    for src in "\${c_payload[@]}"; do
        mangled="$(mangle_name "${src}.c")"
        obj="${BUILD_PAYLOAD}/${mangled}.o"
        echo "    Compiling \${src}.c"
        "${CC}" "${CFLAGS_PAYLOAD[@]}" -c "${src}.c" -o "${obj}"
        OBJS+=("\${obj}")
    done
}

link_image() {
    echo "[4/4] Linking final image: \${BUILD_DIR}/nov_boot.elf"
    "${LD}" --gc-sections -T "${ARCH}/linker.ld" -nostdlib "${OBJS[@]}" -o "${BUILD_DIR}/nov_boot.elf"
}

build() {
    adjust
    mkdir -p "\${BUILD_DIR}"
    build_drivers
    build_loader
    build_payload
    link_image

    local human_size byte_size
    human_size=$(ls -lh "${BUILD_DIR}/nov_boot.elf" | awk '{print \$5}')
    byte_size=$(ls -l "${BUILD_DIR}/nov_boot.elf" | awk '{print \$5}')
    echo "### Build complete: \${BUILD_DIR}/nov_boot.elf (size: ${human_size}(${byte_size}))" | tee -a /dev/stderr | append_summary
}

run() {
    local elf32="\${BUILD_DIR}/nov_boot32.elf"
    local log_file="\${BUILD_DIR}/qemu_run.log"
    mkdir -p "\${BUILD_DIR}"

    echo "Converting ELF-Type \${BUILD_DIR}/nov_boot.elf"
    "\${OBJCOPY}" -O elf32-i386 "${BUILD_DIR}/nov_boot.elf" "${elf32}"

    local qemu_extra=()
    if [[ -n "\${QEMUARGS}" ]]; then
        # スペース区切りのQEMUオプションを配列に展開
        read -r -a qemu_extra <<< "\${QEMUARGS}"
    fi

    echo "Booting QEMU; expected shutdown exits with status 0 or 33"
    local status=0
    set +e
    timeout 10s "\${QEMU}" \
        -kernel "\${elf32}" \
        -serial stdio \
        -display none \
        -device isa-debug-exit,iobase=0xf4,iosize=0x04 \
        "\${qemu_extra[@]}" \
        -no-reboot > "\${log_file}" 2>&1
    status=\$?
    set -e

    cat "\${log_file}"
    {
        echo "### QEMU_FLAGS: '\${QEMUARGS}'"
        echo '```text'
        cat "\${log_file}"
        echo '```'
    } | append_summary

    if [[ "${status}" -eq 0 || "${status}" -eq 33 ]]; then
        echo "Guest powered off (QEMU exit status ${status})"
        return 0
    fi

    echo "QEMU exited with status ${status}" >&2
    return "${status}"
}

clean_art() {
    echo "Cleaning for artifacts"
    if [[ -d "${BUILD_DRV}" ]]; then
        find "${BUILD_DRV}" -maxdepth 1 -type f ! -name "*.nov" -delete
    fi
    rm -rf "${BUILD_PAYLOAD}"
}

case "${1:-build}" in
    build)  build ;;
    run)    run   ;;
    clean)  clean ;;
    art)    clean_art ;;
    adjust) adjust ;;
    *)      echo "Usage: $0 [build|run|clean|art|adjust]" >&2; exit 1 ;;
esac

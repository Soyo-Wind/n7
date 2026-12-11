#!/usr/bin/env python3
from pathlib import Path
import struct
import subprocess
import sys

HEADER_SIZE = 64
NOV_PATCH_MAGIC = 0x4E4F56504E504348
NOV_PATCH_FORMAT_SHARED_CODE = 1

NOV_CAP_AVX2 = 1 << 0
NOV_CAP_BMI1 = 1 << 1
NOV_CAP_BMI2 = 1 << 2
NOV_CAP_FMA = 1 << 3
NOV_CAP_POPCNT = 1 << 4
NOV_CAP_X86_64_V2 = 1 << 6
NOV_CAP_X86_64_V3 = (
    NOV_CAP_AVX2 | NOV_CAP_BMI1 | NOV_CAP_BMI2 | NOV_CAP_FMA | NOV_CAP_POPCNT
)
NOV_CAP_X86_64_V4 = 1 << 7

CAP_V2 = NOV_CAP_X86_64_V2
CAP_V3 = CAP_V2 | NOV_CAP_X86_64_V3
CAP_V4 = CAP_V3 | NOV_CAP_X86_64_V4

LEVELS = (
    (CAP_V2, "x86-64-v2"),
    (CAP_V3, "x86-64-v3"),
    (CAP_V4, "x86-64-v4"),
)


def read_symbols(elf_path: Path) -> dict[str, tuple[int, int, str]]:
    output = subprocess.check_output(["objdump", "-t", str(elf_path)], text=True)
    symbols: dict[str, tuple[int, int, str]] = {}
    for line in output.splitlines():
        parts = line.split()
        if len(parts) >= 6 and "F" in parts[1:-3] and parts[-3].startswith(".text"):
            symbols[parts[-1]] = (
                int(parts[0], 16),
                int(parts[-2], 16),
                parts[-3],
            )
    return symbols


def load_raw(path: Path, label: str) -> bytes:
    data = path.read_bytes()
    if len(data) < HEADER_SIZE:
        raise RuntimeError(f"{label} is shorter than the {HEADER_SIZE}-byte NOV header")
    return data


def find_candidate(
    target_name: str,
    base_addr: int,
    base_offset: int,
    code_size: int,
    slot_size: int,
    symbols: dict[str, tuple[int, int, str]],
    variant_raw: bytes,
) -> tuple[bytes, int]:
    if target_name not in symbols:
        raise RuntimeError(f"Patchable function {target_name!r} missing from variant ELF")

    cand_addr, cand_size, cand_section = symbols[target_name]
    if cand_section != ".text.nov_patchable":
        raise RuntimeError(
            f"Patchable function {target_name!r} is in unexpected section {cand_section!r}"
        )
    if cand_addr != base_addr:
        raise RuntimeError(
            f"Patchable function {target_name!r} moved between builds: "
            f"0x{base_addr:x} -> 0x{cand_addr:x}"
        )
    cand_offset = cand_addr - HEADER_SIZE
    if cand_offset < 0 or cand_size <= 0 or cand_size > slot_size:
        raise RuntimeError(
            f"Patchable function {target_name!r} exceeds its {slot_size}-byte slot "
            f"(size={cand_size})"
        )
    if base_offset + slot_size > code_size:
        raise RuntimeError(f"Patch slot for {target_name!r} exceeds base driver code")
    if cand_offset + cand_size > len(variant_raw) - HEADER_SIZE:
        raise RuntimeError(f"Patchable function {target_name!r} exceeds variant raw image")

    start = HEADER_SIZE + cand_offset
    return variant_raw[start : start + cand_size], cand_size


def main() -> None:
    if len(sys.argv) != 12:
        print(
            "Usage: pack_nov.py <base.elf> <base.raw> <v2.elf> <v2.raw> "
            "<v3.elf> <v3.raw> <v4.elf> <v4.raw> <out.nov> <entry_symbol> <slot_size>"
        )
        sys.exit(1)

    (
        base_elf,
        base_raw,
        v2_elf,
        v2_raw,
        v3_elf,
        v3_raw,
        v4_elf,
        v4_raw,
        out_path,
        entry_symbol,
        slot_arg,
    ) = sys.argv[1:]
    slot_size = int(slot_arg, 0)

    base = bytearray(load_raw(Path(base_raw), "Raw driver"))
    base_symbols = read_symbols(Path(base_elf))

    if entry_symbol not in base_symbols:
        raise RuntimeError(f"Entry symbol {entry_symbol!r} not found in base ELF")

    entry_addr = base_symbols[entry_symbol][0]
    code_size = len(base) - HEADER_SIZE
    rx_offset = entry_addr - HEADER_SIZE
    if rx_offset < 0 or rx_offset >= code_size:
        raise RuntimeError(f"Invalid code size/entry offset: {code_size}/{rx_offset}")

    struct.pack_into("<II", base, 20, code_size, rx_offset)

    variant_specs = (
        (CAP_V2, Path(v2_elf), load_raw(Path(v2_raw), f"Raw variant {v2_elf}")),
        (CAP_V3, Path(v3_elf), load_raw(Path(v3_raw), f"Raw variant {v3_elf}")),
        (CAP_V4, Path(v4_elf), load_raw(Path(v4_raw), f"Raw variant {v4_elf}")),
    )
    variants_by_cap: dict[int, tuple[dict[str, tuple[int, int, str]], bytes]] = {
        cap: (read_symbols(elf_p), raw_bytes) for cap, elf_p, raw_bytes in variant_specs
    }

    patch_records: list[tuple[int, int, int, int, bytes]] = []
    shared_code_offsets: dict[bytes, int] = {}
    shared_code = bytearray()
    total_patch_code_size = 0
    count = 0

    for target_name, (base_addr, base_size, section) in base_symbols.items():
        if section != ".text.nov_patchable":
            continue

        base_offset = base_addr - HEADER_SIZE
        if base_size <= 0 or base_size > slot_size:
            raise RuntimeError(
                f"Patchable function {target_name!r} exceeds its {slot_size}-byte slot "
                f"(size={base_size})"
            )
        if base_offset < 0 or base_offset % slot_size != 0:
            raise RuntimeError(
                f"Patchable function {target_name!r} is not aligned to a {slot_size}-byte slot"
            )
        if base_offset + slot_size > code_size:
            raise RuntimeError(f"Patch slot for {target_name!r} exceeds base driver code")
        base_start = HEADER_SIZE + base_offset
        previous_code = bytes(base[base_start : base_start + slot_size])

        for level_caps, level_name in LEVELS:
            symbols, variant_raw = variants_by_cap[level_caps]
            cand_code, patch_size = find_candidate(
                target_name,
                base_addr,
                base_offset,
                code_size,
                slot_size,
                symbols,
                variant_raw,
            )
            candidate_slot = cand_code + b"\x90" * (slot_size - patch_size)

            if candidate_slot == previous_code:
                continue

            patch_records.append(
                (base_offset, slot_size, patch_size, level_caps, cand_code)
            )
            total_patch_code_size += patch_size
            if cand_code not in shared_code_offsets:
                shared_code_offsets[cand_code] = len(shared_code)
                shared_code += cand_code
            count += 1
            print(
                f"[PACK] Patch target={target_name} "
                f"level={level_name} offset=0x{base_offset:x} size={patch_size} "
                f"caps=0x{level_caps:x}"
            )
            previous_code = candidate_slot

    shared_code_savings = total_patch_code_size - len(shared_code)
    if shared_code_savings > count * 4:
        entries = bytearray()
        for target_offset, slot_size, patch_size, required_caps, code in patch_records:
            entries += struct.pack(
                "<IIIII",
                target_offset,
                slot_size,
                patch_size,
                required_caps,
                shared_code_offsets[code],
            )
        patch_table = struct.pack(
            "<QII", NOV_PATCH_MAGIC, count, NOV_PATCH_FORMAT_SHARED_CODE
        )
        patch_data = bytes(entries) + bytes(shared_code)
        format_name = "shared-code"
        bytes_saved = shared_code_savings - count * 4
    else:
        patches = bytearray()
        for target_offset, slot_size, patch_size, required_caps, code in patch_records:
            patches += struct.pack(
                "<IIII", target_offset, slot_size, patch_size, required_caps
            )
            patches += code
        patch_table = struct.pack("<QII", NOV_PATCH_MAGIC, count, 0)
        patch_data = bytes(patches)
        format_name = "inline"
        bytes_saved = 0

    Path(out_path).write_bytes(bytes(base) + patch_table + patch_data)
    print(
        f"[PACK] Packed {out_path}: code_size={code_size}, "
        f"patches={count}, format={format_name}, saved={bytes_saved} bytes"
    )


if __name__ == "__main__":
    main()

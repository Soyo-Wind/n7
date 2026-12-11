#!/usr/bin/env python3
from pathlib import Path
import struct
import subprocess
import sys

HEADER_SIZE = 64
NOV_PATCH_MAGIC = 0x4E4F56504E504348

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
    (CAP_V2, "x86-64-v2", "_v2"),
    (CAP_V3, "x86-64-v3", "_v3"),
    (CAP_V4, "x86-64-v4", "_v4"),
)


def read_symbols(elf_path: Path) -> dict[str, tuple[int, int]]:
    output = subprocess.check_output(["nm", "-S", "-n", str(elf_path)], text=True)
    symbols: dict[str, tuple[int, int]] = {}
    for line in output.splitlines():
        parts = line.split()
        if len(parts) == 4 and parts[2] in ("T", "t"):
            symbols[parts[3]] = (int(parts[0], 16), int(parts[1], 16))
    return symbols


def load_raw(path: Path, label: str) -> bytes:
    data = path.read_bytes()
    if len(data) < HEADER_SIZE:
        raise RuntimeError(f"{label} is shorter than the {HEADER_SIZE}-byte NOV header")
    return data


def find_candidate(
    target_name: str,
    level_suffix: str,
    base_size: int,
    base_offset: int,
    code_size: int,
    slot_size: int,
    symbols: dict[str, tuple[int, int]],
    variant_raw: bytes,
) -> tuple[bytes, int, str] | None:
    # サフィックス付き（例: a_v2）を優先し、なければ同名シンボル（例: a）へフォールバック
    candidate_names = (target_name + level_suffix, target_name)
    candidate_name = next((name for name in candidate_names if name in symbols), None)
    if candidate_name is None:
        return None

    cand_addr, cand_size = symbols[candidate_name]
    cand_offset = cand_addr - HEADER_SIZE
    size = min(base_size, cand_size, slot_size)

    if cand_offset < 0 or size <= 0:
        return None
    if base_offset + size > code_size:
        return None
    if cand_offset + size > len(variant_raw) - HEADER_SIZE:
        return None

    start = HEADER_SIZE + cand_offset
    return variant_raw[start : start + size], size, candidate_name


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
    variants_by_cap = {
        cap: (read_symbols(elf_p), raw_bytes) for cap, elf_p, raw_bytes in variant_specs
    }

    patches = bytearray()
    count = 0

    for target_name, (base_addr, base_size) in base_symbols.items():
        base_offset = base_addr - HEADER_SIZE
        if base_offset < 0 or base_size <= 0:
            continue

        base_slice_len = min(base_size, slot_size)
        base_start = HEADER_SIZE + base_offset
        previous_code = bytes(base[base_start : base_start + base_slice_len])

        for level_caps, level_name, level_suffix in LEVELS:
            symbols, variant_raw = variants_by_cap[level_caps]
            candidate = find_candidate(
                target_name,
                level_suffix,
                base_size,
                base_offset,
                code_size,
                slot_size,
                symbols,
                variant_raw,
            )
            if candidate is None:
                continue

            cand_code, patch_size, cand_name = candidate
            if cand_code == previous_code[:patch_size]:
                continue

            patches += struct.pack("<IIII", base_offset, slot_size, patch_size, level_caps)
            patches += cand_code
            count += 1
            print(
                f"[PACK] Patch target={target_name} candidate={cand_name} "
                f"level={level_name} offset=0x{base_offset:x} size={patch_size} "
                f"caps=0x{level_caps:x}"
            )
            previous_code = cand_code

    patch_table = struct.pack("<QII", NOV_PATCH_MAGIC, count, 0)
    Path(out_path).write_bytes(bytes(base) + patch_table + bytes(patches))
    print(
        f"[PACK] Packed {out_path}: code_size={code_size}, "
        f"patches={count}, backward-compatible=yes"
    )


if __name__ == "__main__":
    main()

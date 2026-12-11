#!/usr/bin/env python3
from pathlib import Path
import struct
import subprocess
import sys

HEADER_SIZE = 64
NOV_PATCH_MAGIC = 0x4E4F56504E504348
NOV_PATCH_FORMAT_VARIANT_IMAGES = 2
NOV_PATCH_IMAGE_CHUNK_SIZE = 64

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


def main() -> None:
    if len(sys.argv) != 11:
        print(
            "Usage: pack_nov.py <base.elf> <base.raw> <v2.elf> <v2.raw> "
            "<v3.elf> <v3.raw> <v4.elf> <v4.raw> <out.nov> <entry_symbol>"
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
    ) = sys.argv[1:]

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
        (CAP_V2, "x86-64-v2", Path(v2_elf), load_raw(Path(v2_raw), f"Raw variant {v2_elf}")),
        (CAP_V3, "x86-64-v3", Path(v3_elf), load_raw(Path(v3_raw), f"Raw variant {v3_elf}")),
        (CAP_V4, "x86-64-v4", Path(v4_elf), load_raw(Path(v4_raw), f"Raw variant {v4_elf}")),
    )
    entries = bytearray()
    chunk_maps = bytearray()
    shared_chunks: dict[bytes, int] = {}
    shared_code = bytearray()
    total_image_size = 0

    for level_caps, level_name, elf_path, variant_raw in variant_specs:
        variant_symbols = read_symbols(elf_path)
        if entry_symbol not in variant_symbols:
            raise RuntimeError(
                f"Entry symbol {entry_symbol!r} not found in variant ELF {elf_path}"
            )

        entry_addr = variant_symbols[entry_symbol][0]
        variant_code = variant_raw[HEADER_SIZE:]
        variant_code_size = len(variant_code)
        variant_rx_offset = entry_addr - HEADER_SIZE
        if variant_code_size == 0 or not 0 <= variant_rx_offset < variant_code_size:
            raise RuntimeError(
                f"Invalid code size/entry offset in {elf_path}: "
                f"{variant_code_size}/{variant_rx_offset}"
            )

        chunk_count = (
            variant_code_size + NOV_PATCH_IMAGE_CHUNK_SIZE - 1
        ) // NOV_PATCH_IMAGE_CHUNK_SIZE
        chunk_map_offset = len(chunk_maps)
        for chunk_index in range(chunk_count):
            start = chunk_index * NOV_PATCH_IMAGE_CHUNK_SIZE
            chunk = variant_code[start : start + NOV_PATCH_IMAGE_CHUNK_SIZE]
            if chunk not in shared_chunks:
                shared_chunks[chunk] = len(shared_code)
                shared_code += chunk
            chunk_maps += struct.pack("<I", shared_chunks[chunk])

        entries += struct.pack(
            "<IIIII",
            level_caps,
            variant_code_size,
            variant_rx_offset,
            chunk_count,
            chunk_map_offset,
        )
        total_image_size += variant_code_size
        print(
            f"[PACK] Variant level={level_name} code_size={variant_code_size} "
            f"chunks={chunk_count} rx_offset=0x{variant_rx_offset:x}"
        )

    patch_table = struct.pack(
        "<QII", NOV_PATCH_MAGIC, len(variant_specs), NOV_PATCH_FORMAT_VARIANT_IMAGES
    )
    patch_data = bytes(entries) + bytes(chunk_maps) + bytes(shared_code)
    bytes_saved = total_image_size - len(shared_code) - len(chunk_maps)
    Path(out_path).write_bytes(bytes(base) + patch_table + patch_data)
    print(
        f"[PACK] Packed {out_path}: code_size={code_size}, "
        f"variants={len(variant_specs)}, unique_chunks={len(shared_chunks)}, "
        f"saved={bytes_saved} bytes"
    )


if __name__ == "__main__":
    main()

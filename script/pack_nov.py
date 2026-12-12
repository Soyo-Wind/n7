#!/usr/bin/env python3
from pathlib import Path
import os
import struct
import subprocess
import sys

HEADER_SIZE = 64
NOV_PATCH_MAGIC = 0x4E4F56504E504348
NOV_PATCH_FORMAT_VARIANT_IMAGES = 2
NOV_PATCH_FORMAT_COMPACT_VARIANT_IMAGES = 3
NOV_PATCH_FORMAT_FUNCTION_BLOCKS = 4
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
    objdump = os.environ.get("OBJDUMP", "llvm-objdump-22")
    output = subprocess.check_output([objdump, "-t", str(elf_path)], text=True)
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


def build_function_block_payload(
    variant_images: list[
        tuple[int, str, bytes, int, dict[str, tuple[int, int, str]]]
    ],
) -> tuple[bytes, bytes, bytes, int] | None:
    matching_ranges: set[tuple[int, int]] = set()
    matching_signatures: dict[
        tuple[str, int, int, bytes], set[int]
    ] = {}

    for image_index, (_, _, code, _, symbols) in enumerate(variant_images):
        for name, (address, size, section) in symbols.items():
            offset = address - HEADER_SIZE
            if (
                not section.startswith(".text")
                or size == 0
                or offset < 0
                or offset > len(code)
                or size > len(code) - offset
            ):
                continue
            signature = (name, offset, size, code[offset : offset + size])
            matching_signatures.setdefault(signature, set()).add(image_index)

    for (_, offset, size, _), image_indices in matching_signatures.items():
        if len(image_indices) >= 2:
            matching_ranges.add((offset, size))

    candidates = sorted((offset, offset + size) for offset, size in matching_ranges)
    shared_ranges = [
        candidate
        for candidate in candidates
        if all(
            candidate == other
            or candidate[1] <= other[0]
            or other[1] <= candidate[0]
            for other in candidates
        )
    ]

    entries = bytearray()
    block_maps = bytearray()
    shared_code = bytearray()
    shared_blocks: dict[bytes, int] = {}

    for required_caps, _, code, rx_offset, _ in variant_images:
        ranges = [(start, end) for start, end in shared_ranges if end <= len(code)]
        segments: list[bytes] = []
        cursor = 0
        for start, end in ranges:
            while cursor < start:
                next_boundary = min(
                    start,
                    ((cursor // NOV_PATCH_IMAGE_CHUNK_SIZE) + 1)
                    * NOV_PATCH_IMAGE_CHUNK_SIZE,
                )
                segments.append(code[cursor:next_boundary])
                cursor = next_boundary
            segments.append(code[start:end])
            cursor = end
        while cursor < len(code):
            next_boundary = min(
                len(code),
                ((cursor // NOV_PATCH_IMAGE_CHUNK_SIZE) + 1)
                * NOV_PATCH_IMAGE_CHUNK_SIZE,
            )
            segments.append(code[cursor:next_boundary])
            cursor = next_boundary

        if (
            required_caps > 0xFFFF
            or len(code) == 0
            or len(code) > 0xFFFF
            or rx_offset > 0xFFFF
            or len(segments) > 0xFFFF
            or len(block_maps) // 4 > 0xFFFF
        ):
            return None

        map_offset = len(block_maps) // 4
        for segment in segments:
            if not segment or len(segment) > 0xFFFF:
                return None
            data_offset = shared_blocks.get(segment)
            if data_offset is None:
                data_offset = len(shared_code)
                if data_offset + len(segment) > 0x10000:
                    return None
                shared_blocks[segment] = data_offset
                shared_code += segment
            block_maps += struct.pack("<HH", len(segment), data_offset)

        entries += struct.pack(
            "<HHHHH",
            required_caps,
            len(code),
            rx_offset,
            len(segments),
            map_offset,
        )
    return (
        bytes(entries),
        bytes(block_maps),
        bytes(shared_code),
        len(shared_ranges),
    )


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
    variant_images = []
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
        variant_images.append(
            (level_caps, level_name, variant_code, variant_rx_offset, variant_symbols)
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

    compact_entries = bytearray()
    compact_chunk_maps = bytearray()
    can_compact = len(shared_code) <= 0xFFFF
    if can_compact:
        compact_shared = bytearray()
        compact_shared_chunks: dict[bytes, int] = {}
        compact_chunk_maps = bytearray()
        compact_entries = bytearray()

        for level_caps, level_name, variant_code, variant_rx_offset, _ in variant_images:
            variant_code_size = len(variant_code)
            chunk_count = (
                variant_code_size + NOV_PATCH_IMAGE_CHUNK_SIZE - 1
            ) // NOV_PATCH_IMAGE_CHUNK_SIZE
            chunk_map_offset = len(compact_chunk_maps) // 2
            for chunk_index in range(chunk_count):
                start = chunk_index * NOV_PATCH_IMAGE_CHUNK_SIZE
                chunk = variant_code[start : start + NOV_PATCH_IMAGE_CHUNK_SIZE]
                if chunk not in compact_shared_chunks:
                    if len(compact_shared) + len(chunk) > 0x10000:
                        can_compact = False
                        break
                    compact_shared_chunks[chunk] = len(compact_shared)
                    compact_shared += chunk
                compact_chunk_maps += struct.pack("<H", compact_shared_chunks[chunk])

            if not can_compact:
                break
            if (
                level_caps > 0xFFFF
                or variant_code_size > 0xFFFF
                or variant_rx_offset > 0xFFFF
                or chunk_count > 0xFFFF
                or chunk_map_offset > 0xFFFF
            ):
                can_compact = False
                break
            compact_entries += struct.pack(
                "<HHHHH",
                level_caps,
                variant_code_size,
                variant_rx_offset,
                chunk_count,
                chunk_map_offset,
            )

    if can_compact:
        compact_patch_data = (
            bytes(compact_entries)
            + bytes(compact_chunk_maps)
            + bytes(compact_shared)
        )
        function_blocks = build_function_block_payload(variant_images)
    else:
        compact_patch_data = b""
        function_blocks = None

    if function_blocks is not None:
        function_entries, function_maps, function_code, shared_function_count = (
            function_blocks
        )
        function_patch_data = function_entries + function_maps + function_code
    else:
        function_patch_data = b""
        shared_function_count = 0

    use_function_blocks = (
        function_blocks is not None
        and len(function_patch_data) < len(compact_patch_data)
    )
    if use_function_blocks:
        selected_format = NOV_PATCH_FORMAT_FUNCTION_BLOCKS
        patch_table = struct.pack(
            "<QII",
            NOV_PATCH_MAGIC,
            len(variant_specs),
            selected_format,
        )
        patch_data = function_patch_data
        map_ref_count = len(function_maps) // 4
    elif can_compact:
        selected_format = NOV_PATCH_FORMAT_COMPACT_VARIANT_IMAGES
        patch_table = struct.pack(
            "<QII",
            NOV_PATCH_MAGIC,
            len(variant_specs),
            selected_format,
        )
        patch_data = compact_patch_data
        map_ref_count = len(compact_chunk_maps) // 2
    else:
        selected_format = NOV_PATCH_FORMAT_VARIANT_IMAGES
        patch_table = struct.pack(
            "<QII", NOV_PATCH_MAGIC, len(variant_specs), selected_format
        )
        patch_data = bytes(entries) + bytes(chunk_maps) + bytes(shared_code)
        map_ref_count = len(chunk_maps) // 4
    bytes_saved = total_image_size - len(patch_table) - len(patch_data)
    Path(out_path).write_bytes(bytes(base) + patch_table + patch_data)
    print(
        f"[PACK] Packed {out_path}: code_size={code_size}, "
        f"variants={len(variant_specs)}, "
        f"format={selected_format}, "
        f"map_refs={map_ref_count}, "
        f"shared_functions={shared_function_count if use_function_blocks else 0}, "
        f"saved={bytes_saved} bytes"
    )


if __name__ == "__main__":
    main()

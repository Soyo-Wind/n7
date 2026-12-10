#!/usr/bin/env python3
import struct
import subprocess
import sys

NOV_PATCH_MAGIC = 0x4E4F56504E504348
NOV_CAP_X86_64_V2 = 1 << 6
NOV_CAP_X86_64_V3 = (1 << 0) | (1 << 1) | (1 << 2) | (1 << 3) | (1 << 4)
NOV_CAP_X86_64_V4 = 1 << 7
NOV_SLOT_SIZE = 64
HEADER_SIZE = 64
PATCH_REGION_START = "__nov_patchable_start"
PATCH_REGION_END = "__nov_patchable_end"

if len(sys.argv) != 12:
    print("Usage: pack_nov.py <base.elf> <base.raw> <v2.elf> <v2.raw> <v3.elf> <v3.raw> <v4.elf> <v4.raw> <out.nov> <entry_symbol> <slot_size>")
    sys.exit(1)

base_elf, base_raw, v2_elf, v2_raw, v3_elf, v3_raw, v4_elf, v4_raw, out_path, entry_symbol, slot_arg = sys.argv[1:]
slot_size = int(slot_arg, 0)
if slot_size != NOV_SLOT_SIZE:
    raise RuntimeError("Patch slot size must match NOV_SLOT_SIZE (%d)" % NOV_SLOT_SIZE)


def read_symbols(path):
    output = subprocess.check_output(["nm", "-S", "-n", path], text=True)
    result = {}
    for line in output.splitlines():
        parts = line.split()
        if len(parts) == 4 and parts[2] in ("T", "t"):
            result[parts[3]] = (int(parts[0], 16), int(parts[1], 16))
    return result


def read_linker_symbols(path):
    output = subprocess.check_output(["nm", "-n", path], text=True)
    result = {}
    for line in output.splitlines():
        parts = line.split()
        if len(parts) >= 3 and parts[-1] in (PATCH_REGION_START, PATCH_REGION_END):
            result[parts[-1]] = int(parts[0], 16)
    missing = {PATCH_REGION_START, PATCH_REGION_END} - result.keys()
    if missing:
        raise RuntimeError("Missing patch-region linker symbols in %s: %s" %
                           (path, ", ".join(sorted(missing))))
    return result


with open(base_raw, "rb") as f:
    base = bytearray(f.read())

variants = []
for elf_path, raw_path, caps in (
    (v2_elf, v2_raw, NOV_CAP_X86_64_V2),
    (v3_elf, v3_raw, NOV_CAP_X86_64_V2 | NOV_CAP_X86_64_V3),
    (v4_elf, v4_raw, NOV_CAP_X86_64_V2 | NOV_CAP_X86_64_V3 | NOV_CAP_X86_64_V4),
):
    with open(raw_path, "rb") as f:
        variants.append((elf_path, bytes(f.read()), caps))

if len(base) < HEADER_SIZE:
    raise RuntimeError("Raw driver is shorter than the 64-byte NOV header")
for elf_path, raw, _ in variants:
    if len(raw) < HEADER_SIZE:
        raise RuntimeError("Raw variant %s is shorter than the 64-byte NOV header" % elf_path)

base_symbols = read_symbols(base_elf)
variant_symbols = [(read_symbols(elf_path), raw, caps, read_linker_symbols(elf_path))
                   for elf_path, raw, caps in variants]
base_linker_symbols = read_linker_symbols(base_elf)
if entry_symbol not in base_symbols:
    raise RuntimeError("Entry symbol %r not found in base ELF" % entry_symbol)

entry_addr = base_symbols[entry_symbol][0]
code_size = len(base) - HEADER_SIZE
rx_offset = entry_addr - HEADER_SIZE
if rx_offset < 0 or rx_offset >= code_size:
    raise RuntimeError("Invalid code size/entry offset: %d/%d" % (code_size, rx_offset))

base_region_start = base_linker_symbols[PATCH_REGION_START] - HEADER_SIZE
base_region_end = base_linker_symbols[PATCH_REGION_END] - HEADER_SIZE
region_size = base_region_end - base_region_start
# Some drivers (for example serial-only drivers) have no NOV_PATCHABLE
# functions. Their linker-defined region is legitimately empty at code_size.
if (base_region_start < 0 or region_size < 0 or region_size % slot_size != 0 or
        base_region_end > code_size):
    raise RuntimeError("Invalid base patchable region: offset=%d size=%d code_size=%d" %
                       (base_region_start, region_size, code_size))

# The linker reserves fixed, aligned slots for explicitly patchable code. The
# packer compares machine bytes at matching offsets inside that region; it
# does not pair function names or patch unrelated compiler-generated code.
for elf_path, raw, _, symbols in variant_symbols:
    start = symbols[PATCH_REGION_START] - HEADER_SIZE
    end = symbols[PATCH_REGION_END] - HEADER_SIZE
    if start != base_region_start or end != base_region_end:
        raise RuntimeError("Patchable region layout differs in %s: base=[%d,%d), variant=[%d,%d)" %
                           (elf_path, base_region_start, base_region_end, start, end))
    if end > len(raw) - HEADER_SIZE:
        raise RuntimeError("Patchable region exceeds raw variant %s" % elf_path)

struct.pack_into("<II", base, 20, code_size, rx_offset)
patches = bytearray()
count = 0
levels = (
    (NOV_CAP_X86_64_V2, "x86-64-v2"),
    (NOV_CAP_X86_64_V2 | NOV_CAP_X86_64_V3, "x86-64-v3"),
    (NOV_CAP_X86_64_V2 | NOV_CAP_X86_64_V3 | NOV_CAP_X86_64_V4, "x86-64-v4"),
)

for slot_offset in range(0, region_size, slot_size):
    target_offset = base_region_start + slot_offset
    base_slot = bytes(base[HEADER_SIZE + target_offset:HEADER_SIZE + target_offset + slot_size])
    previous_slot = base_slot

    for (level_caps, level_name), (_, variant_raw, _, _) in zip(levels, variant_symbols):
        candidate_slot = variant_raw[
            HEADER_SIZE + target_offset:HEADER_SIZE + target_offset + slot_size
        ]
        if len(candidate_slot) != slot_size:
            raise RuntimeError("Truncated patch slot at offset 0x%x" % target_offset)
        if candidate_slot == previous_slot:
            continue

        patches += struct.pack("<IIII", target_offset, slot_size, slot_size, level_caps)
        patches += candidate_slot
        count += 1
        print("[PACK] Machine-code diff slot=0x%x level=%s size=%d caps=0x%x" %
              (target_offset, level_name, slot_size, level_caps))
        previous_slot = candidate_slot

patch_table = struct.pack("<QII", NOV_PATCH_MAGIC, count, 0)
output = bytes(base) + patch_table + bytes(patches)
with open(out_path, "wb") as f:
    f.write(output)

print("[PACK] Packed %s: code_size=%d, patch_region=0x%x..0x%x, patches=%d" %
      (out_path, code_size, base_region_start, base_region_end, count))

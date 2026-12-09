#!/usr/bin/env python3
import struct
import subprocess
import sys

NOV_PATCH_MAGIC = 0x4E4F56504E504348
NOV_CAP_AVX2 = 1 << 0
NOV_CAP_BMI1 = 1 << 1
NOV_CAP_BMI2 = 1 << 2
NOV_CAP_FMA = 1 << 3
NOV_CAP_POPCNT = 1 << 4
NOV_CAP_X86_64_V2 = 1 << 6
NOV_CAP_X86_64_V3 = NOV_CAP_AVX2 | NOV_CAP_BMI1 | NOV_CAP_BMI2 | NOV_CAP_FMA | NOV_CAP_POPCNT
NOV_CAP_X86_64_V4 = 1 << 7
NOV_SLOT_SIZE = 64

if len(sys.argv) != 10:
    print("Usage: pack_nov.py <base.elf> <base.raw> <v2.elf> <v2.raw> <v3.elf> <v3.raw> <v4.elf> <v4.raw> <out.nov> <entry_symbol> <slot_size>")
    sys.exit(1)

base_elf, base_raw, v2_elf, v2_raw, v3_elf, v3_raw, v4_elf, v4_raw, out_path, entry_symbol, slot_arg = sys.argv[1:]
slot_size = int(slot_arg, 0)

def read_symbols(path):
    output = subprocess.check_output(["nm", "-S", "-n", path], text=True)
    result = {}
    for line in output.splitlines():
        parts = line.split()
        if len(parts) == 4 and parts[2] in ("T", "t"):
            result[parts[3]] = (int(parts[0], 16), int(parts[1], 16))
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

if len(base) < 64:
    raise RuntimeError("Raw driver is shorter than the 64-byte NOV header")
for elf_path, raw, _ in variants:
    if len(raw) < 64:
        raise RuntimeError("Raw variant %s is shorter than the 64-byte NOV header" % elf_path)

base_symbols = read_symbols(base_elf)
variant_symbols = [(read_symbols(elf_path), raw, caps) for elf_path, raw, caps in variants]
if entry_symbol not in base_symbols:
    raise RuntimeError("Entry symbol %r not found in base ELF" % entry_symbol)

entry_addr = base_symbols[entry_symbol][0]
code_size = len(base) - 64
rx_offset = entry_addr - 64
if rx_offset < 0 or rx_offset >= code_size:
    raise RuntimeError("Invalid code size/entry offset: %d/%d" % (code_size, rx_offset))

struct.pack_into("<II", base, 20, code_size, rx_offset)

patches = bytearray()
count = 0
for symbols, variant_raw, required_caps in variant_symbols:
    for name, (base_addr, base_size) in base_symbols.items():
        if name not in symbols:
            continue
        variant_addr, variant_size = symbols[name]
        base_offset = base_addr - 64
        variant_offset = variant_addr - 64
        size = min(base_size, variant_size)
        if size <= 0 or base_offset < 0 or variant_offset < 0:
            continue
        if base_offset + size > code_size or variant_offset + size > len(variant_raw) - 64:
            continue
        base_code = base[64 + base_offset:64 + base_offset + size]
        variant_code = variant_raw[64 + variant_offset:64 + variant_offset + size]
        if base_code == variant_code:
            continue

        patch_size = min(size, slot_size)
        patches += struct.pack("<IIII", base_offset, slot_size, patch_size, required_caps)
        patches += variant_code[:patch_size]
        count += 1

patch_table = struct.pack("<QII", NOV_PATCH_MAGIC, count, 0)
output = bytes(base) + patch_table + bytes(patches)
with open(out_path, "wb") as f:
    f.write(output)

print("[PACK] Packed %s: code_size=%d, patches=%d, backward-compatible=yes" %
      (out_path, code_size, count))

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

if len(sys.argv) != 12:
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
for elf_path, raw_path, level_caps in (
    (v2_elf, v2_raw, NOV_CAP_X86_64_V2),
    (v3_elf, v3_raw, NOV_CAP_X86_64_V2 | NOV_CAP_X86_64_V3),
    (v4_elf, v4_raw, NOV_CAP_X86_64_V2 | NOV_CAP_X86_64_V3 | NOV_CAP_X86_64_V4),
):
    with open(raw_path, "rb") as f:
        variants.append((elf_path, bytes(f.read()), level_caps))

if len(base) < 64:
    raise RuntimeError("Raw driver is shorter than the 64-byte NOV header")
for elf_path, raw, _ in variants:
    if len(raw) < 64:
        raise RuntimeError("Raw variant %s is shorter than the 64-byte NOV header" % elf_path)

base_symbols = read_symbols(base_elf)
variant_symbols = [(read_symbols(elf_path), raw, level_caps)
                   for elf_path, raw, level_caps in variants]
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

# Only explicitly paired <target>_vN symbols are patch targets.  Never patch
# arbitrary symbols merely because their variant machine code differs.
for target_name, (base_addr, base_size) in base_symbols.items():
    base_offset = base_addr - 64
    if base_offset < 0 or base_size <= 0:
        continue

    candidates = {}
    for symbols, variant_raw, level_caps in variant_symbols:
        candidate_name = None
        for suffix in ("_v2", "_v3", "_v4"):
            named_candidate = target_name + suffix
            if named_candidate in symbols:
                candidate_name = named_candidate
                break
        if candidate_name is None:
            candidates[level_caps] = None
            continue

        candidate_addr, candidate_size = symbols[candidate_name]
        candidate_offset = candidate_addr - 64
        if candidate_offset < 0:
            candidates[level_caps] = None
            continue

        size = min(base_size, candidate_size, slot_size)
        if size <= 0:
            candidates[level_caps] = None
            continue
        if base_offset + size > code_size:
            continue
        if candidate_offset + size > len(variant_raw) - 64:
            continue

        candidate_code = variant_raw[64 + candidate_offset:64 + candidate_offset + size]
        candidates[level_caps] = (candidate_code, size, candidate_name)

    base_code = base[64 + base_offset:64 + base_offset + min(base_size, slot_size)]
    previous_code = None
    levels = (
        (NOV_CAP_X86_64_V2, "x86-64-v2"),
        (NOV_CAP_X86_64_V2 | NOV_CAP_X86_64_V3, "x86-64-v3"),
        (NOV_CAP_X86_64_V2 | NOV_CAP_X86_64_V3 | NOV_CAP_X86_64_V4, "x86-64-v4"),
    )

    for level_caps, level_name in levels:
        candidate = candidates.get(level_caps)
        if candidate is None:
            continue
        candidate_code, patch_size, candidate_name = candidate

        if level_name == "x86-64-v2":
            if candidate_code == base_code[:patch_size]:
                continue
            required_caps = NOV_CAP_X86_64_V2
            previous_code = candidate_code
        elif level_name == "x86-64-v3":
            if candidate_code == previous_code:
                continue
            required_caps = NOV_CAP_X86_64_V2 | NOV_CAP_X86_64_V3
            previous_code = candidate_code
        else:
            if candidate_code == previous_code:
                continue
            required_caps = NOV_CAP_X86_64_V2 | NOV_CAP_X86_64_V3 | NOV_CAP_X86_64_V4
            previous_code = candidate_code

        patches += struct.pack("<IIII", base_offset, slot_size, patch_size, required_caps)
        patches += candidate_code
        count += 1
        print("[PACK] Patch target=%s candidate=%s level=%s offset=0x%x size=%d caps=0x%x" %
              (target_name, candidate_name, level_name, base_offset, patch_size, required_caps))

patch_table = struct.pack("<QII", NOV_PATCH_MAGIC, count, 0)
output = bytes(base) + patch_table + bytes(patches)
with open(out_path, "wb") as f:
    f.write(output)

print("[PACK] Packed %s: code_size=%d, patches=%d, backward-compatible=yes" %
      (out_path, code_size, count))

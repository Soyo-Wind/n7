#!/usr/bin/env python3
import struct
import subprocess
import sys

if len(sys.argv) != 5:
    print("Usage: pack_nov.py <in.elf> <raw.bin> <out.nov> <entry_symbol>")
    sys.exit(1)

elf_path, bin_path, out_path, entry_symbol = sys.argv[1:]
print(f"[PACK] Packing {elf_path} (entry={entry_symbol})")

nm_out = subprocess.check_output(["nm", "-n", elf_path], text=True)
entry_file_offset = None
for line in nm_out.splitlines():
    parts = line.split()
    if len(parts) == 3 and parts[2] == entry_symbol:
        entry_file_offset = int(parts[0], 16)
        break

if entry_file_offset is None:
    raise RuntimeError(f"Entry symbol {entry_symbol!r} not found")

readelf_out = subprocess.check_output(["readelf", "-l", elf_path], text=True)
# nov_driver.ld places the header at address 0 and code at address 0x40.
# The ELF LOAD segment and raw binary both use the same file-offset layout.
entry_file_offset = entry_file_offset & 0xffffffffffffffff

with open(bin_path, "rb") as f:
    data = bytearray(f.read())

code_size = len(data) - 64
rx_offset = entry_file_offset - 64
if len(data) < 64:
    raise RuntimeError("Raw driver is shorter than the 64-byte NOV header")
if code_size <= 0 or rx_offset < 0 or rx_offset >= code_size:
    raise RuntimeError(f"Invalid code size/entry offset: {code_size}/{rx_offset}")

# nov_drv_header_t code_size and rx_offset fields.
struct.pack_into("<II", data, 20, code_size, rx_offset)

with open(out_path, "wb") as f:
    f.write(data)

print(f"[PACK] Packed {out_path}: code_size={code_size} bytes, rx_offset=0x{rx_offset:x}")

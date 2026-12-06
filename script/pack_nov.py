#!/usr/bin/env python3
import sys, struct, subprocess

if len(sys.argv) != 4:
    print("Usage: pack_nov.py <in.elf> <raw.bin> <out.nov>")
    sys.exit(1)

elf_path, bin_path, out_path = sys.argv[1], sys.argv[2], sys.argv[3]

print(f"[PACK] Packing {elf_path}")

# nm から rx エントリシンボル (nov_serial_write) のオフセットを取得
nm_out = subprocess.check_output(["nm", "-n", elf_path], text=True)
rx_file_offset = None
for line in nm_out.splitlines():
    parts = line.split()
    if len(parts) == 3 and parts[2] == "nov_serial_write":
        rx_file_offset = int(parts[0], 16)
        break

if rx_file_offset is None or rx_file_offset < 64:
    raise RuntimeError("nov_serial_write symbol not found or invalid offset")

with open(bin_path, "rb") as f:
    data = bytearray(f.read())

code_size = len(data) - 64
rx_offset = rx_file_offset - 64  # コード領域先頭からの相対オフセット

# nov_drv_header_t の code_size (offset 20) と rx_offset (offset 24) を書き換え
struct.pack_into("<II", data, 20, code_size, rx_offset)

with open(out_path, "wb") as f:
    f.write(data)

print(f"[PACK] Packed {out_path}: code_size={code_size} bytes, rx_offset=0x{rx_offset:x}")

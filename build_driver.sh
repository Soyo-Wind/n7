#! /bin/sh
# 1. PICかつスタックプロテクタと赤帯を無効化
gcc -ffreestanding -fno-builtin -fno-stack-protector -mno-red-zone \
    -fPIC -fno-plt -fno-asynchronous-unwind-tables \
    -O2 -Wall -Wextra -c "$1" -o "$1.o"

# 2. グローバル変数禁止リンカスクリプトでリンク
ld -T nov_driver.ld -nostdlib --no-dynamic-linker \
   "$1.o" -o "$1.elf"

# 3. 純粋なフラットバイナリ（先頭64Bヘッダ+直後にRXコード）を抽出
objcopy -O binary "$1.elf" "$1.nov

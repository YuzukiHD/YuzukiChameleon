#!/bin/sh
# Boot Linux from RAM over FEL; nothing on the board's storage is touched.
# Runs on the machine with xfel, in a directory holding init_dram.bin, rmr.bin,
# bl33.bin, bl31.bin, Image, board.dtb and initrd.img. Power-cycle the board
# first so that it is in FEL mode.
set -e
cd "$(dirname "$0")"
xfel version
echo "== DRAM init (SyterKit)"
xfel write 0x28000 init_dram.bin
xfel exec 0x28000
sleep 3
xfel version
echo "== loading images"
xfel write 0x40000000 bl31.bin
xfel write 0x40200000 Image
xfel write 0x4a000000 bl33.bin
xfel write 0x4a100000 board.dtb
xfel write 0x4b000000 initrd.img
echo "== starting BL31"
xfel write 0x28000 rmr.bin
xfel exec 0x28000

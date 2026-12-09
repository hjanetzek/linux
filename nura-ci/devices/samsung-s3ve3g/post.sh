#!/bin/sh
# post.sh OUT: the S III Neo's boot image parts: OUT/vmlinuz = the zImage (its relocation checked
# against the DTB's address, as nura-builds' recipe does) and OUT/extra/dt.img, the QCDT table
set -eu
out=$1
here=$(cd "$(dirname "$0")" && pwd)
b=$out/arch/arm/boot
# the zImage is loaded at 0x8000; its decompressor copies itself past the end of the decompressed
# kernel, and that copy must end below the device tree the bootloader puts at 0x01e00000
end=$((0x8000 + $(stat -c %s "$b/Image") + $(stat -c %s "$b/zImage") + 0x40000))
if [ $end -ge $((0x01e00000)) ]; then
	printf "zImage relocation would end at %#x, over the DTB at 0x01e00000\n" $end >&2
	exit 1
fi
printf "zImage relocation ends at %#x (DTB at 0x01e00000)\n" $end
cp "$b/zImage" "$out/vmlinuz"
mkdir -p "$out/extra"
python3 "$here/mkqcdt-v1.py" "$out/extra/dt.img" "$b/dts/$DTB.dtb"

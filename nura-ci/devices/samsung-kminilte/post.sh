#!/bin/sh
# post.sh OUT: the boot image's kernel, OUT/vmlinuz = zImage + DTB (appended DTB, as pmbootstrap
# builds it for the S5 mini's mainline kernel)
set -eu
out=$1
cat "$out/arch/arm/boot/zImage" "$out/arch/arm/boot/dts/$DTB.dtb" > "$out/vmlinuz"

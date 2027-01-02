#!/bin/sh
# post.sh OUT: the boot image's kernel, OUT/vmlinuz = gzip(bootshim + Image) + DTB, as the
# nura-builds package linux-postmarketos-mediatek-mt6795 installs it
set -eu
out=$1
here=$(cd "$(dirname "$0")" && pwd)
sh "$here/hermes-bootshim.sh" "$out/arch/arm64/boot/Image" "$out/Image-shim"
gzip -9n -c "$out/Image-shim" > "$out/Image-shim.gz"
cat "$out/Image-shim.gz" "$out/arch/arm64/boot/dts/$DTB.dtb" > "$out/vmlinuz"

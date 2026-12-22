#!/bin/sh
# build.sh DEVICE OUT: build a device branch's kernel as configured in nura-ci/devices/DEVICE.conf
# (clang, LLVM=1, O=OUT): the defconfig from the tree, the kernel image (IMAGE, default Image) and
# the DTBs, then the device's POST step; the artifacts in OUT/artifacts. Run from the top of the kernel tree (a build/* branch: the device
# branch merged with the nura-ci strand). Also usable locally.
set -eu
dev=${1:?usage: $0 DEVICE OUT}
out=$(realpath -m "${2:?usage: $0 DEVICE OUT}")
ci=$(cd "$(dirname "$0")" && pwd)
. "$ci/devices/$dev.conf"
export DTB
# CC=ccache clang when ccache is there (CI caches it per device)
cc=clang; command -v ccache >/dev/null && cc="ccache clang"
mk() { make -s ARCH="$ARCH" LLVM=1 CC="$cc" O="$out" "$@"; }
mk "$DEFCONFIG"
mk -j"$(nproc)" "${IMAGE:-Image}" dtbs
[ -z "${POST:-}" ] || sh "$ci/devices/$POST" "$out"
a=$out/artifacts
rm -rf "$a"; mkdir -p "$a"
cp "$out/arch/$ARCH/boot/${IMAGE:-Image}" "$out/arch/$ARCH/boot/dts/$DTB.dtb" "$out/.config" \
	"$out/System.map" "$a/"
[ ! -f "$out/vmlinuz" ] || cp "$out/vmlinuz" "$a/"
# further boot image parts of the device's POST step (e.g. a QCDT dt.img)
[ ! -d "$out/extra" ] || cp "$out/extra/"* "$a/"
cat "$out/include/config/kernel.release" > "$a/kernel.release"
ls -la "$a"

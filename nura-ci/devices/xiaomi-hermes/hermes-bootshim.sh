#!/bin/sh
# hermes-bootshim.sh IMAGE OUT: bootshim (see bootshim.S) + IMAGE (padded to 16 bytes), the size
# patched in; gzip and append the DTB afterwards for LK (Image.gz-dtb)
set -e
here=$(cd "$(dirname "$0")" && pwd)
img=$1; out=$2; tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
clang --target=aarch64-linux-gnu -c "$here/bootshim.S" -o "$tmp/shim.o"
# linked at 0 (adr against the global _start is a relocation, which objcopy -O binary wouldn't apply)
ld.lld --image-base=0 -Ttext=0 -e _start "$tmp/shim.o" -o "$tmp/shim.elf"
llvm-objcopy -O binary -j .text "$tmp/shim.elf" "$tmp/shim.bin"
size=$(stat -c %s "$img"); pad=$(( (16 - size % 16) % 16 )); total=$(( size + pad ))
python3 - "$tmp/shim.bin" "$img" "$out" "$pad" "$total" "$tmp/shim.elf" <<'PY'
import struct, sys
shim, img, out, pad, total = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]), int(sys.argv[5])
s = bytearray(open(shim, 'rb').read())
assert len(s) == 4096, len(s)
import subprocess
syms = subprocess.run(['llvm-nm', sys.argv[6]], capture_output=True, text=True).stdout
off = next(int(l.split()[0], 16) for l in syms.splitlines() if l.endswith(' image_size'))
struct.pack_into('<Q', s, off, total)
open(out, 'wb').write(bytes(s) + open(img, 'rb').read() + b'\0' * pad)
print(f"{out}: shim 4096 + Image {total - pad} (+{pad}), image_size at 0x{off:x} = 0x{total:x}")
PY

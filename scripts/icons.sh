#!/bin/bash
# Makes all icon files from the two drawings in icon/. Only needed after changing one of them. Needs rsvg-convert and ImageMagick.
#   assets/icon/SIZE.png   for the window and for Linux menus
#   icon/wizzwar.ico       for the Windows programs
set -euo pipefail
cd "$(dirname "$0")/.."
t=$(mktemp -d)
trap 'rm -rf "$t"' EXIT
mkdir -p assets/icon
draw() { rsvg-convert -w "$2" -h "$2" "icon/$1.svg" -o "$3"; }
for s in 16 24 32; do draw wizzwar_small $s "$t/$s.png"; done # few details, so that it stays clear
for s in 48 64 128 256 512; do draw wizzwar $s "$t/$s.png"; done
for s in 16 32 48 64 128 256 512; do cp "$t/$s.png" "assets/icon/$s.png"; done
magick "$t"/{16,24,32,48,64}.png "$t/small.ico"
python3 -I - "$t/small.ico" "$t/256.png" icon/wizzwar.ico <<'E' # the largest one is added as a PNG, as Windows does it: 280 KB less
import struct, sys
ico, png = (open(f, "rb").read() for f in sys.argv[1:3])
n = struct.unpack_from("<3H", ico)[2]
entries = [struct.unpack_from("<4B2H2I", ico, 6 + 16 * i) for i in range(n)]
data = [ico[e[7]:e[7] + e[6]] for e in entries] + [png]
entries.append((0, 0, 0, 0, 1, 32, len(png), 0))
out, at = struct.pack("<3H", 0, 1, n + 1), 6 + 16 * (n + 1)
for e, d in zip(entries, data):
    out += struct.pack("<4B2H2I", *e[:6], len(d), at)
    at += len(d)
open(sys.argv[3], "wb").write(out + b"".join(data))
E

#!/bin/sh
# Test images, all free to use:
#   kodim23.png  Kodak Lossless True Color Image Suite, released by Kodak for unrestricted use
#   aldrin.jpg   NASA AS11-40-5903 (public domain), from Wikimedia Commons
# usage: images.sh <dir>; needs build/make16 (see make16.c) for the 16-bit copies
set -e
d=$1; mkdir -p "$d"; here=$(cd "$(dirname "$0")" && pwd)
for i in 23; do [ -s "$d/kodim$i.png" ] || curl -fsSL -A test-images -o "$d/kodim$i.png" "https://r0k.us/graphics/kodak/kodak/kodim$i.png"; done
[ -s "$d/aldrin.jpg" ] || curl -fsSL -A test-images -o "$d/aldrin.jpg" "https://upload.wikimedia.org/wikipedia/commons/9/98/Aldrin_Apollo_11_original.jpg"
"$here/build/make16" "$d/aldrin.jpg" 1600 "$d/aldrin-1600-16bit.png"; "$here/build/make16" "$d/kodim23.png" 768 "$d/kodim23-16bit.png"
ls -l "$d"

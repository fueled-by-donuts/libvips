#!/bin/bash
# run.sh <old libdir> <new libdir> <libvips source> [cpu]
# Everything behind the numbers in the pull request; output goes to raw/. Linux x86-64, gcc, perf, python3, ImageMagick.
# The libdirs hold the old and the new libvips.so.42, or a libvips-cpp.so with everything in it, both with symbols. CPPFLAGS
# and LIBS say how to compile and link with them; the default is pkg-config. The images are those of libvips' test suite.
set -e; cd "$(dirname "$0")"; O=$(realpath "$1") N=$(realpath "$2") G=$(realpath "$3")/test/test-suite/images C=${4:-1}; mkdir -p raw build; ulimit -c 1
I=${CPPFLAGS-$(pkg-config --cflags vips)} L=${LIBS-$(pkg-config --libs vips)}
for f in tiles resize rescan; do gcc -O2 -w $I $f.c -o build/$f $L -lm; done; cp build/resize .; cp $G/garden.gif build/; export PAGES=n=-1
# garden.gif is 800 pixels high and gets tiles of 16 lines. Without its last 3 rows, no number from 2 to 31 divides the height, and the tiles are single lines.
[ -s build/garden-797.gif ] || convert build/garden.gif -coalesce -crop 800x797+0+0 +repage build/garden-797.gif
{ grep -m1 "model name" /proc/cpuinfo; gcc --version | head -1; date -u +%F; } > raw/machine.txt
F='vips_tile_|g_queue_|g_list_'; rm -f raw/pf.tsv raw/resize.tsv
echo "== the functions: inside a whole resize of an animation, then alone with 128, 512 and 2048 tiles"
python3 pf.py raw/pf.tsv 8 $C "$F" old=$O new=$N -- "resize build/garden-797.gif 400 webp 2" "resize build/garden.gif 400 webp 2" "tiles time 128 16384 60" "tiles time 512 16384 20" "tiles time 2048 16384 8" | tee raw/pf.txt
echo "== a whole resize"; python3 ab.py raw/resize.tsv 8 $C old=$O new=$N -- "build/garden-797.gif 400 webp 2" "build/garden-797.gif 100 webp 4" "build/garden.gif 400 webp 2" | tee raw/resize.txt
echo "== what random caches ask of their source, the pixels, errors and warnings"
clean() { sed -E 's/process:[0-9]+|[0-9:]{8}\.[0-9]{3}//g'; }
{ b=0; n=0; for s in $(seq 1 20); do for v in old new; do d=$O; [ $v = new ] && d=$N; LD_LIBRARY_PATH=$d timeout 600 build/tiles $s 4000 2>&1 | clean > build/tiles-$v & done; wait; cmp -s build/tiles-old build/tiles-new || b=$((b+1)); n=$((n+$(grep -c "^[0-9]" build/tiles-new))); done; echo "$n cases, $b of 20 seeds differ"; } | tee raw/tiles.txt
echo "== several reads of an image that stays in the cache"
for n in 10000 40000; do for v in old new; do d=$O; [ $v = new ] && d=$N; for k in 1 2 3; do echo "$n tiles, $v: $(LD_LIBRARY_PATH=$d taskset -c $C build/rescan $n 1 4)"; done; done; done | tee raw/rescan.txt
# optional: the directory of other images (images.sh on the branch bench/reduce-ushort makes them), and a copy of the old library as a control
[ -d "$IMG" ] || exit 0
echo "== images that gain nothing"; rm -f raw/other.tsv
python3 ab.py raw/other.tsv 24 $C old=$O copy=${COPY:-$O} new=$N -- "$IMG/aldrin-1600-16bit.png 400 png 10" "$IMG/aldrin-1600-16bit.png 400 webp 10" "$IMG/kodim23.png 400 webp 30" "$IMG/aldrin.jpg 400 jpeg 12" | tee raw/other.txt

#!/bin/bash
# run.sh <old libdir> <new libdir> [new source] [cpu]
# Everything behind the numbers in the pull request; output goes to raw/. Linux x86-64, gcc, perf, python3, curl.
# The libdirs hold the old and the new libvips.so.42, or a libvips-cpp.so with everything in it. CPPFLAGS and LIBS say how to
# compile and link with them; the default is pkg-config. With the new source, reduce.cpp tests the vector functions
# directly: HWYFLAGS then has to find config.h, highway and glib.
set -e; cd "$(dirname "$0")"; O=$(realpath "$1") N=$(realpath "$2") V=$3 C=${4:-1}; mkdir -p raw build img; ulimit -c 1
I=${CPPFLAGS-$(pkg-config --cflags vips)} L=${LIBS-$(pkg-config --libs vips)}
for f in part resize make16 ops; do gcc -O2 -w $I $f.c -o build/$f $L -lm; done; cp build/resize .; export LD_LIBRARY_PATH=$O
[ -s img/kodim23-16bit.png ] || bash images.sh img
{ grep -m1 "model name" /proc/cpuinfo; gcc --version | head -1; date -u +%F; } > raw/machine.txt
echo "== the functions, on noise in memory, and inside a whole resize"; rm -f raw/pf.tsv raw/resize.tsv
python3 pf.py raw/pf.tsv 8 $C 'vips_reduce[vh]_(gen|ushort)' old=$O new=$N -- "part reducev ushort 1200 1200 3 2 60" "part reducev ushort 1200 1200 4 2 40" "part reduceh ushort 1200 1200 3 2 60" "part reduceh ushort 1200 1200 4 2 60" "part reduceh ushort 1200 1200 1 2 150" "resize img/aldrin-1600-16bit.png 400 png 12" | tee raw/pf.txt
echo "== a whole resize"; python3 ab.py raw/resize.tsv 8 $C old=$O new=$N -- "img/aldrin-1600-16bit.png 400 png 10" "img/aldrin-1600-16bit.png 1200 png 6" "img/aldrin-1600-16bit.png 400 webp 10" "img/kodim23-16bit.png 400 png 30" | tee raw/resize.txt
echo "== old and new operation on random images, sizes, formats, kernels and regions"
ops() { b=0; for s in $(seq 1 $1); do for v in old new; do d=$O; [ $v = new ] && d=$N; LD_LIBRARY_PATH=$d build/ops reduce $s 3000 > build/ops-$v 2> build/err-$v & done; wait; cmp -s build/ops-old build/ops-new || b=$((b+1)); done; echo "$2: $(($1 * 3000)) cases, $(head -1 build/err-new), $b of $1 seeds differ"; }
{ ops 10 "all targets"; for t in 0x4000 0x200 0x4800; do TARGETS_OFF=$t ops 2 "without $t"; done; VIPS_NOVECTOR=1 ops 2 "VIPS_NOVECTOR"; } | tee raw/ops.txt
[ -n "$V" ] || exit 0
echo "== the vector functions and the C code on random masks, one target at a time, with sanitizers"
g++ -I$V -I$V/libvips/resample -I$V/libvips/include $HWYFLAGS -w -g1 -O2 -fsanitize=address,undefined -fno-sanitize=alignment reduce.cpp $V/libvips/resample/reduceh_hwy.cpp $V/libvips/resample/reducev_hwy.cpp ${HWYLIB:--lhwy} $L -o build/reduce
setarch x86_64 -R build/reduce 20000 1 2>&1 | tee raw/reduce.txt

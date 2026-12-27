# Measurements for "reducev, reduceh: add vector paths for ushort images"

`run.sh` makes the numbers in the pull request. What it printed is in `raw/`.

| File | What it does |
| --- | --- |
| `part.c`, `pf.py` | time the reduce alone, on noise held in memory. `pf.py` samples the process with `perf` and reports the time spent in the reduce functions |
| `resize.c`, `ab.py` | time a whole resize (load, shrink, save), with the old and the new library in turn |
| `ops.c` | runs the reduce operations on random images, sizes, formats, kernels and regions, and prints a hash for each; run with both libraries |
| `reduce.cpp` | gives the vector functions and the C code the same random lines and masks, on each target the CPU has, with the sanitizers on |
| `images.sh`, `make16.c` | download the test images and make 16-bit copies: Kodak image 23 (released for unrestricted use) and a NASA photo (public domain) |

Each timing alternates old and new, starts a fresh process for each run, stays on one CPU, and checks the hash of the output every time.

# Measurements for "tilecache: keep the recycle queue in reuse order"

`run.sh` makes the numbers in the pull request. What it printed is in `raw/`.

| File | What it does |
| --- | --- |
| `tiles.c`, `pf.py` | time a sequential read through a cache with 128, 512 or 2048 tiles. `pf.py` samples the process with `perf` and reports the time spent in the tile functions |
| `resize.c`, `ab.py` | time a whole resize of an animation (load, shrink, save), with the old and the new library in turn |
| `tiles.c` with a seed | makes random caches and random requests, and prints which tiles were asked of the source, in what order, with the pixels and errors; run with both libraries |
| `rescan.c` | times several reads of an image whose tiles all stay in the cache |

Each timing alternates old and new, starts a fresh process for each run, stays on one CPU, and checks the hash of the output every time.

The images are `garden.gif` from libvips' test suite and a copy without its last three rows. The GIF loader picks a tile height that divides the height of the image: 16 lines for 800 pixels, and one line for 797, which has no divisor from 2 to 31. Of the heights from 200 to 2000, 15% have none.

The last step of `run.sh` is optional. It times images that gain nothing, with a second copy of the old library as a control: set `IMG` to the directory of the images (`images.sh` on the branch `bench/reduce-ushort` makes them) and `COPY` to the directory of the copy. Its output is `raw/other.txt`.

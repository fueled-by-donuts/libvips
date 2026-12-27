#!/usr/bin/env python3
"""pf.py <raw.tsv> <rounds> <cpu> <function regex> old=<libdir> new=<libdir> -- "command ..." ...
CPU time inside the changed functions: the time a command prints (ms per run) times their share of its samples (perf, cpu-clock).
Alternated rounds, a fresh process for each run, all on one CPU. The last word a command prints is the hash of its output."""
import os, re, statistics as st, subprocess, sys, tempfile
a = sys.argv[1:]; i = a.index("--"); raw, n, cpu, rx = open(a[0], "a"), int(a[1]), a[2], re.compile(a[3]); libs = [x.split("=", 1) for x in a[4:i]]
here = os.path.dirname(os.path.abspath(__file__)); data = tempfile.mktemp()
for c in a[i + 1:]:
    w = c.split(); cmd = [os.path.join(here, "build", w[0]), *w[1:]]; T = {k: [] for k, _ in libs}; W = {k: [] for k, _ in libs}; H = set()
    for k in range(n):
        for name, d in libs if k % 2 == 0 else libs[::-1]:
            o = subprocess.run(["taskset", "-c", cpu, "perf", "record", "-q", "-e", "cpu-clock", "-F", "5000", "-o", data, *cmd], env=dict(os.environ, LD_LIBRARY_PATH=d, VIPS_CONCURRENCY="1"), capture_output=True, text=True).stdout.split()
            r = subprocess.run(["perf", "report", "-i", data, "--stdio", "-q", "--no-children", "-s", "symbol"], capture_output=True, text=True).stdout
            s = sum(float(l.split("%")[0]) for l in r.splitlines() if "%" in l and rx.search(l)); T[name].append(float(o[0]) * s / 100); W[name].append(s); H.add(o[-1])
            print(c, k, name, o[0], f"{s:.2f}", o[-1], sep="\t", file=raw, flush=True)
    b, t = T["old"], T["new"]; q = [x / max(y, 1e-9) for x, y in zip(b, t)]
    print(f"{c}: {st.median(b):.3f} ms ({st.median(W['old']):.1f}% of the run) -> {st.median(t):.3f} ms ({st.median(W['new']):.1f}%), {st.median(q):.1f}x (rounds {min(q):.1f}-{max(q):.1f}), {'same output' if len(H) == 1 else 'OUTPUT DIFFERS'}", flush=True)
os.path.exists(data) and os.remove(data)

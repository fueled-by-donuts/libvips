// reduce.cpp: the two ushort reduce functions against the C code they replace, on every highway target
// this CPU has, one at a time. Buffers are exactly as long as the operation guarantees, for ASan, and guard
// values around the output are checked. reduce <cases> [seed]
#include <config.h>
#include <vips/vips.h>
#include <vips/vector.h>
#include <vips/debug.h>
#include <vips/internal.h>
#include "presample.h"
#include "templates.h"
#include <hwy/highway.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

typedef unsigned short us;
static unsigned long long S = 88172645463325252ull;
static unsigned rnd() { S ^= S << 13; S ^= S >> 7; S ^= S << 17; return S >> 32; }
static int in(int a, int b) { return a + rnd() % (b - a + 1); }

int vips_reduce_get_points(VipsKernel kernel, double shrink)
{
	switch (kernel) {
	case VIPS_KERNEL_NEAREST: return 1;
	case VIPS_KERNEL_LINEAR: return 2 * rint(shrink) + 1;
	case VIPS_KERNEL_CUBIC: case VIPS_KERNEL_MITCHELL: case VIPS_KERNEL_LANCZOS2: return 2 * rint(2 * shrink) + 1;
	case VIPS_KERNEL_LANCZOS3: case VIPS_KERNEL_MKS2013: return 2 * rint(3 * shrink) + 1;
	default: return 2 * rint(5 * shrink) + 1;
	}
}

static us one(const us *p, int stride, const short *c, int n)
{
	int sum = reduce_sum<us>(p, stride, c, n);
	sum = unsigned_fixed_round(sum);
	return VIPS_CLIP(0, sum, USHRT_MAX);
}

static void fill(us *p, size_t n, int kind)
{
	for (size_t i = 0; i < n; i++)
		p[i] = kind == 0 ? rnd() : kind == 1 ? (rnd() & 1 ? 65535 : 0) : kind == 2 ? 65535 : kind == 3 ? 32767 + rnd() % 3 : 0;
}

int main(int argc, char **argv)
{
	long N = atol(argv[1]); if (argc > 2) S ^= strtoull(argv[2], 0, 0) * 0x9E3779B97F4A7C15ull;
	std::vector<int64_t> targets;
	for (int64_t t = hwy::SupportedTargets() & HWY_TARGETS; t; t &= t - 1) targets.push_back(t & -t);
	for (auto t : targets) printf("%s ", hwy::TargetName(t)); printf("\n");
	long nv = 0, nh = 0, el = 0, bad = 0; int maxabs = 0;

	for (long c = 0; c < N && bad < 5; c++) {
		VipsKernel kernel = (VipsKernel) in(0, VIPS_KERNEL_LAST - 1);
		double shrink = c % 4 == 0 ? 1.0 + in(1, 400) / 401.0 : c % 16 == 1 ? 1.0 + in(0, 59000) / 1000.0 : 1.0 + in(0, 5000) / 1000.0;
		int n = vips_reduce_get_points(kernel, shrink);
		bool synth = c % 5 == 0;	// any n, random mask that can't overflow
		if (synth) n = in(1, 40);
		short *cs[VIPS_TRANSFORM_SCALE + 1]; int sums[VIPS_TRANSFORM_SCALE + 1];
		for (int x = 0; x <= VIPS_TRANSFORM_SCALE; x++) {
			std::vector<double> f(n);
			if (!synth) vips_reduce_make_mask(f.data(), kernel, n, shrink, (float) x / VIPS_TRANSFORM_SCALE);
			cs[x] = (short *) malloc((n + 7) * sizeof(short)); sums[x] = 0; int a = 0;
			for (int i = 0; i < n + 7; i++) {
				cs[x][i] = i >= n ? 0 : synth ? in(-32767 / n, 32767 / n) : (short) (f[i] * VIPS_INTERPOLATE_SCALE);
				sums[x] += cs[x][i]; a += abs(cs[x][i]);
			}
			if (!synth) maxabs = VIPS_MAX(maxabs, a);
		}
		int kind = in(0, 5); if (kind == 5) kind = 0;

		{ // reducev: one line of ne elements from n lines
			int ne = c % 50 == 0 ? in(300, 9000) : in(1, 300), pad = in(0, 9), off = in(0, 3), l = ne + pad;
			us *raw = (us *) malloc((off + (size_t) l * (n - 1) + ne) * 2), *p = raw + off;
			fill(raw, off + (size_t) l * (n - 1) + ne, kind);
			short *k = (short *) malloc(n * 2); int tx = in(0, VIPS_TRANSFORM_SCALE); memcpy(k, cs[tx], n * 2);	// not padded
			us *want = (us *) malloc(ne * 2), *out = (us *) malloc((off + ne) * 2);
			for (int z = 0; z < ne; z++) want[z] = one(p + z, l, k, n);
			for (auto t : targets) {
				hwy::SetSupportedTargetsForTest(t); memset(out, 0x5a, (off + ne) * 2);
				vips_reducev_ushort_hwy((VipsPel *) (out + off), (VipsPel *) p, n, ne, l * 2, k, sums[tx]);
				bool g = true; for (int z = 0; z < off; z++) g &= out[z] == 0x5a5a;
				if (!g || memcmp(want, out + off, ne * 2)) { bad++; printf("reducev differs: %s n %d ne %d\n", hwy::TargetName(t), n, ne); }
				nv++; el += ne;
			}
			free(raw); free(k); free(want); free(out);
		}

		int bands = in(1, 4);
		if (bands * n >= 8) { // reduceh: a region of lines
			int w = c % 50 == 0 ? in(300, 1500) : in(1, 80), h = in(1, 7), left = in(0, 40);
			double X = (left + 0.5) * shrink - 0.5 + in(0, 1000) / 1000.0, x = X;
			int ix0 = (int) X, ix1 = 0; for (int i = 0; i < w; i++) { ix1 = (int) x; x += shrink; }
			int iw = (ix1 - ix0 + n) * bands, ip = iw + in(0, 7), op = w * bands + in(0, 7);
			us *p = (us *) malloc(((size_t) ip * (h - 1) + iw) * 2), *out = (us *) malloc(((size_t) op * (h - 1) + w * bands) * 2);
			fill(p, (size_t) ip * (h - 1) + iw, kind);
			std::vector<us> want((size_t) op * (h - 1) + w * bands, 0x5a5a);
			for (int y = 0; y < h; y++) { x = X; for (int i = 0; i < w; i++) {
				const int ix = (int) x, sx = x * VIPS_TRANSFORM_SCALE * 2, six = sx & (VIPS_TRANSFORM_SCALE * 2 - 1), tx = (six + 1) >> 1;
				for (int z = 0; z < bands; z++) want[y * op + i * bands + z] = one(p + y * ip + (ix - ix0) * bands + z, bands, cs[tx], n);
				x += shrink; } }
			for (auto t : targets) {
				hwy::SetSupportedTargetsForTest(t); memset(out, 0x5a, want.size() * 2);
				vips_reduceh_ushort_hwy((VipsPel *) out, (VipsPel *) (p - (long) ix0 * bands), n, w, h, bands, op * 2, ip * 2, cs, sums, X, shrink);
				if (memcmp(want.data(), out, want.size() * 2)) { bad++; printf("reduceh differs: %s n %d w %d h %d bands %d\n", hwy::TargetName(t), n, w, h, bands); }
				nh++; el += want.size();
			}
			free(p); free(out);
		}
		for (auto k : cs) free(k);
	}
	printf("reducev calls %ld, reduceh calls %ld, elements %ld, largest sum|k| %d (overflow at 32767), %s\n", nv, nh, el, maxabs, bad ? "DIFFERENT" : "all equal");
	return bad != 0;
}

/* ops.c: runs libvips operations over many inputs and prints one hash per case, to compare two libraries.
 * ops <set> <seed> <cases>      sets: reduce shrink alpha
 * Each result is read whole, and again through a region at random, unaligned rectangles.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <vips/vips.h>
#include <vips/vector.h>

static unsigned long long S = 88172645463325252ull;
static unsigned rnd(void) { S ^= S << 13; S ^= S >> 7; S ^= S << 17; return S >> 32; }
static int in(int a, int b) { return a + rnd() % (b - a + 1); }

/* noise, extremes, small steps; for floats also NaN, inf, denormals, -0 and values around the clip limits */
static void
fill(void *p, size_t n, VipsBandFormat f, int kind)
{
	static const double odd[] = { 0.0, -0.0, 1, -1, 0.5, 255, 256, 254.999999, 255.000001, 65535, 65536, 65535.5, 1e-40, -1e-40, 1e30, -1e30, 3.4e38, 0.0099999, 0.01, 0.0100001, -0.01, 2147483647.0, 2147483648.0, 4294967295.0, 4294967296.0, -2147483649.0, 1e300, NAN, INFINITY, -INFINITY };
	size_t sz = vips_format_sizeof(f);
	if (vips_band_format_isfloat(f) || vips_band_format_iscomplex(f)) {
		size_t m = n * sz / (f == VIPS_FORMAT_DOUBLE || f == VIPS_FORMAT_DPCOMPLEX ? 8 : 4);
		for (size_t i = 0; i < m; i++) {
			double v = kind == 0 ? rnd() / 16777216.0 : kind == 1 ? odd[rnd() % VIPS_NUMBER(odd)] : kind == 2 ? (int) (rnd() % 256) : kind == 3 ? (rnd() % 700000) / 10.0 - 2000 : ldexp((int) rnd(), in(-60, 40));
			if (f == VIPS_FORMAT_DOUBLE || f == VIPS_FORMAT_DPCOMPLEX) ((double *) p)[i] = v; else ((float *) p)[i] = v;
		}
		return;
	}
	for (size_t i = 0; i < n * sz; i++) ((unsigned char *) p)[i] = rnd();
	if (kind == 0) return;
	for (size_t i = 0; i < n; i++) {
		unsigned r = rnd();
		unsigned long long v = kind == 1 ? (r & 1 ? ~0ull : 0) : kind == 2 ? ~0ull : kind == 3 ? (r & 1 ? 0x7f7f7fffu >> (32 - 8 * sz) : 0x80000000u >> (32 - 8 * sz)) : r % 4;
		memcpy((char *) p + i * sz, &v, sz);
	}
}

static unsigned long long hash;
static void h(const void *p, size_t n) { const unsigned char *q = p; for (size_t i = 0; i < n; i++) hash = (hash ^ q[i]) * 1099511628211ull; }

int
main(int argc, char **argv)
{
	const char *set = argv[1];
	if (VIPS_INIT(argv[0])) return 1;
	vips_cache_set_max(0);
	if (getenv("TARGETS_OFF")) vips_vector_disable_targets(strtoll(getenv("TARGETS_OFF"), 0, 0));
	fprintf(stderr, "vector %d targets 0x%llx\n", vips_vector_isenabled(), (long long) vips_vector_get_supported_targets());
	S ^= strtoull(argv[2], 0, 0) * 0x9E3779B97F4A7C15ull;
	long N = atol(argv[3]), errors = 0, ok = 0;

	for (long c = 0; c < N; c++) {
		int is_alpha = !strcmp(set, "alpha");
		VipsBandFormat f = c % 3 == 0 ? (is_alpha ? VIPS_FORMAT_UCHAR : VIPS_FORMAT_USHORT) : c % 9 == 1 ? VIPS_FORMAT_FLOAT : in(0, VIPS_FORMAT_LAST - 1);
		int b = in(1, 5), w = c % 40 == 0 ? in(300, 5000) : in(1, 300), ht = c % 40 == 20 ? in(100, 3000) : in(1, 100), kind = in(0, 4);
		if (!is_alpha && c % 7 == 0) { w = in(1, 24); ht = in(1, 24); }
		size_t n = (size_t) w * ht * b; void *p = malloc(n * vips_format_sizeof(f));
		fill(p, n, f, kind);
		VipsImage *mem = vips_image_new_from_memory(p, n * vips_format_sizeof(f), w, ht, b, f), *im, *out = NULL;
		vips_copy(mem, &im, "interpretation", in(0, 3) == 0 ? VIPS_INTERPRETATION_RGB16 : in(0, 3) == 0 ? VIPS_INTERPRETATION_scRGB : VIPS_INTERPRETATION_sRGB, NULL);
		int seq = in(0, 3) == 0; if (seq) vips_image_set_int(im, VIPS_META_SEQUENTIAL, 1);
		double s = c % 4 == 0 ? 1.0 + in(1, 999) / 1000.0 : c % 4 == 1 ? in(1, 60) : c % 4 == 2 ? 1.0 + in(0, 5900) / 100.0 : 1.0 + in(0, 3000) / 1000.0;
		int k = in(0, VIPS_KERNEL_LAST - 1), op, e; double gap = in(0, 3) ? 0.0 : 1.0 + in(0, 300) / 100.0, ma = 0;
		char what[200];

		if (!strcmp(set, "reduce")) {
			op = in(0, 1);
			e = op ? vips_reducev(im, &out, s, "kernel", k, "gap", gap, NULL) : vips_reduceh(im, &out, s, "kernel", k, "gap", gap, NULL);
			sprintf(what, "%s %.3f kernel %d gap %.2f", op ? "reducev" : "reduceh", s, k, gap);
		}
		else if (!strcmp(set, "shrink")) {
			op = in(0, 1); int is = c % 2 ? in(1, 6) : in(1, 60), ce = in(0, 1);
			e = op ? vips_shrinkv(im, &out, is, "ceil", ce, NULL) : vips_shrinkh(im, &out, is, "ceil", ce, NULL);
			sprintf(what, "%s %d ceil %d", op ? "shrinkv" : "shrinkh", is, ce);
		}
		else {
			op = in(0, 5); int to = in(0, 2) ? VIPS_FORMAT_UCHAR : in(0, VIPS_FORMAT_LAST - 1), sh = in(0, 5) == 0, ab = in(0, b);
			ma = in(0, 2) ? 0 : (double[]){ 1.0, 255.0, 65535.0, 100.5, 0.0, 256.0, 3e9 }[in(0, 6)];
			int with = in(0, 2) == 0;
			if (op == 0) e = with ? vips_premultiply(im, &out, "max_alpha", ma, NULL) : vips_premultiply(im, &out, NULL);
			else if (op == 1) e = with ? (in(0, 1) ? vips_unpremultiply(im, &out, "max_alpha", ma, NULL) : vips_unpremultiply(im, &out, "alpha_band", ab, NULL)) : vips_unpremultiply(im, &out, NULL);
			else if (op <= 3) { e = vips_cast(im, &out, to, "shift", sh, NULL); op = 2; }
			else if (op == 4) { VipsImage *x = NULL, *y = NULL; e = vips_premultiply(im, &x, NULL) || vips_cast(x, &out, f, NULL); VIPS_UNREF(x); VIPS_UNREF(y); }
			else { VipsImage *x = NULL; e = vips_unpremultiply(im, &x, NULL) || vips_cast(x, &out, f, NULL); VIPS_UNREF(x); }
			sprintf(what, "alpha op %d to %d shift %d with %d max %g band %d", op, to, sh, with, ma, ab);
		}
		hash = 1469598103934665603ull;
		if (!e) {
			VipsImage *m2 = vips_image_copy_memory(out);
			if (!m2) e = 1;
			else {
				h(&m2->Xsize, 4); h(&m2->Ysize, 4); h(&m2->BandFmt, 4); h(&m2->Bands, 4);
				h(VIPS_IMAGE_ADDR(m2, 0, 0), VIPS_IMAGE_SIZEOF_IMAGE(m2));
				g_object_unref(m2);
			}
			if (!e && !seq) { // the same pixels through awkward regions
				VipsRegion *r = vips_region_new(out);
				for (int i = 0; i < 4; i++) {
					VipsRect a = { in(0, out->Xsize - 1), in(0, out->Ysize - 1) };
					a.width = in(1, VIPS_MIN(out->Xsize - a.left, 90)); a.height = in(1, VIPS_MIN(out->Ysize - a.top, 40));
					if (vips_region_prepare(r, &a)) { e = 1; break; }
					for (int y = 0; y < a.height; y++) h(VIPS_REGION_ADDR(r, a.left, a.top + y), (size_t) a.width * VIPS_IMAGE_SIZEOF_PEL(out));
				}
				g_object_unref(r);
			}
			g_object_unref(out);
		}
		if (e) errors++; else ok++;
		char err[300]; g_strlcpy(err, e ? vips_error_buffer() : "ok", 300); g_strdelimit(err, "\n", ';');
		printf("%ld %dx%dx%d %s kind %d seq %d %s: %016llx %s\n", c, w, ht, b, vips_enum_nick(VIPS_TYPE_BAND_FORMAT, f), kind, seq, what, hash, err);
		vips_error_clear();
		g_object_unref(im); g_object_unref(mem); free(p);
	}
	fprintf(stderr, "%s: ok %ld errors %ld\n", set, ok, errors);
	vips_shutdown();
	return 0;
}

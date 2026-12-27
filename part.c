/* part.c: CPU time of one libvips operation on a noise image held in memory.
 * part <op> <format> <width> <height> <bands> <shrink> <reps>  -> "<ms per run> <hash>"
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vips/vips.h>

static double now(void) { struct timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

int
main(int argc, char **argv)
{
	const char *op = argv[1];
	int fmt = vips_enum_from_nick("part", VIPS_TYPE_BAND_FORMAT, argv[2]);
	int w = atoi(argv[3]), h = atoi(argv[4]), b = atoi(argv[5]), reps = atoi(argv[7]);
	double s = atof(argv[6]);

	if (VIPS_INIT(argv[0])) return 1;
	vips_concurrency_set(1);
	vips_cache_set_max(0);

	size_t sz = vips_format_sizeof(fmt), n = (size_t) w * h * b;
	unsigned char *p = malloc(n * sz);
	unsigned long long x = 88172645463325252ull;
	for (size_t i = 0; i < n * sz; i++) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; p[i] = x >> 24; }
	if (fmt == VIPS_FORMAT_FLOAT) for (size_t i = 0; i < n; i++) ((float *) p)[i] = (p[i * 4 + 1] * 257) / 257.0f;

	double t = 0, t0;
	unsigned long long hash = 0;
	for (int r = 0; r < reps; r++) {
		VipsImage *in = vips_image_new_from_memory(p, n * sz, w, h, b, fmt), *out = NULL, *mem;
		in->Type = b > 2 ? VIPS_INTERPRETATION_sRGB : VIPS_INTERPRETATION_B_W;
		t0 = now();
		int e = !strcmp(op, "reducev") ? vips_reducev(in, &out, s, NULL)
			: !strcmp(op, "reduceh") ? vips_reduceh(in, &out, s, NULL)
			: !strcmp(op, "shrinkv") ? vips_shrinkv(in, &out, s, NULL)
			: !strcmp(op, "shrinkh") ? vips_shrinkh(in, &out, s, NULL)
			: !strcmp(op, "premultiply") ? vips_premultiply(in, &out, NULL)
			: !strcmp(op, "unpremultiply") ? vips_unpremultiply(in, &out, NULL)
			: !strcmp(op, "cast_uchar") ? vips_cast(in, &out, VIPS_FORMAT_UCHAR, NULL)
			: !strcmp(op, "copy") ? vips_copy(in, &out, NULL)
			: -1;
		if (e || !(mem = vips_image_copy_memory(out))) { printf("%s\n", vips_error_buffer()); return 1; }
		t += now() - t0;
		if (r == 0) {
			size_t len = VIPS_IMAGE_SIZEOF_IMAGE(mem);
			const unsigned char *q = VIPS_IMAGE_ADDR(mem, 0, 0);
			hash = 1469598103934665603ull;
			for (size_t i = 0; i < len; i++) hash = (hash ^ q[i]) * 1099511628211ull;
		}
		g_object_unref(mem); g_object_unref(out); g_object_unref(in);
	}
	printf("%.4f %016llx\n", t / reps, hash);
	return 0;
}

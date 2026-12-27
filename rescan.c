/* rescan.c: ms for each of several top-to-bottom reads of an image whose tiles all stay in the cache.
 * rescan <tiles> <access: 1 is sequential> <reads>
 */
#include <stdio.h>
#include <stdlib.h>
#include <vips/vips.h>
int main(int argc, char **argv)
{
	VIPS_INIT(argv[0]); int n = atoi(argv[1]), acc = atoi(argv[2]), scans = atoi(argv[3]); VipsImage *in, *c;
	vips_black(&in, 16, n, NULL); vips_tilecache(in, &c, "tile_width", 16, "tile_height", 1, "max_tiles", -1, "access", acc, "persistent", TRUE, NULL); VipsRegion *r = vips_region_new(c);
	for (int s = 0; s < scans; s++) { gint64 t = g_get_monotonic_time(); for (int y = 0; y < n; y++) { VipsRect q = { 0, y, 16, 1 }; vips_region_prepare(r, &q); } printf("  read %d: %.1f ms", s + 1, (g_get_monotonic_time() - t) / 1000.0); }
	puts(""); return 0; }

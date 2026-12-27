/* tiles.c: what vips_tilecache, vips_linecache and vips_sequential ask of their source, and the pixels they give, for random
 * requests. The list of source requests shows which tiles were reused. tiles <seed> <cases>: one line per case.
 * tiles time <n tiles> <lines> <reps>: ms for a sequential read of single lines with every tile in the recycle queue.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <signal.h>
#include <vips/vips.h>
static unsigned long long S; static unsigned rnd(void) { S ^= S << 13; S ^= S >> 7; S ^= S << 17; return S >> 32; }
static int in(int a, int b) { return a + rnd() % (b - a + 1); }
static unsigned long long H; static long calls; static int fail_at; static GMutex lock;
static void mix(unsigned long long v) { H = (H ^ v) * 1099511628211ull; }
static int gen(VipsRegion *o, void *s, void *a, void *b, gboolean *stop)
{
	VipsRect *r = &o->valid; int y, x;
	g_mutex_lock(&lock); calls++; mix(r->left); mix(r->top); mix(r->width); mix(r->height); int bad = fail_at && calls == fail_at; g_mutex_unlock(&lock);
	if (bad) { vips_error("tiles", "source failed"); return -1; }
	for (y = 0; y < r->height; y++) { VipsPel *q = VIPS_REGION_ADDR(o, r->left, r->top + y); for (x = 0; x < r->width; x++) q[x] = (r->left + x) * 7 + (r->top + y) * 31 + ((r->top + y) >> 3); }
	return 0;
}
static VipsImage *source(int w, int h) { VipsImage *i = vips_image_new(); vips_image_init_fields(i, w, h, 1, VIPS_FORMAT_UCHAR, VIPS_CODING_NONE, VIPS_INTERPRETATION_B_W, 1, 1); vips_image_pipelinev(i, VIPS_DEMAND_STYLE_SMALLTILE, NULL); vips_image_generate(i, NULL, gen, NULL, NULL, NULL); return i; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
/* A crash is a result here: say so and leave, with no core dump. Dumps are off in main() too: a limit of 1 byte also stops the
 * ones that go to a pipe, which a limit of 0 does not.
 */
static int case_no = -1;
static void crashed(int s) { char b[64]; int n = snprintf(b, sizeof b, "%d signal %d\n", case_no, s); if (write(1, b, n)) {} _exit(0); }
int main(int argc, char **argv)
{
	struct rlimit nocore = { 1, 1 }, small = { 100 << 20, 100 << 20 }; setrlimit(RLIMIT_CORE, &nocore); setrlimit(RLIMIT_FSIZE, &small);
	if (VIPS_INIT(argv[0])) return 1; vips_concurrency_set(1); vips_cache_set_max(0);
	if (!strcmp(argv[1], "time")) {
		int n = atoi(argv[2]), h = atoi(argv[3]), reps = atoi(argv[4]); double t = 0; H = 1;
		for (int k = 0; k < reps; k++) {
			VipsImage *i = source(8, h), *o; double t0 = now();
			vips_tilecache(i, &o, "tile_width", 8, "tile_height", 1, "max_tiles", n, "access", VIPS_ACCESS_SEQUENTIAL, NULL);
			VipsRegion *r = vips_region_new(o); for (int y = 0; y + 16 <= h; y += 16) { VipsRect q = { 0, y, 8, 16 }; if (vips_region_prepare(r, &q)) return 1; }
			g_object_unref(r); g_object_unref(o); t += now() - t0; g_object_unref(i);
		}
		printf("%.4f %016llx\n", t / reps, H); return 0;
	}
	S = 88172645463325252ull ^ atoll(argv[1]) * 0x9E3779B97F4A7C15ull; for (int k = 0; k < 9; k++) rnd(); long ok = 0;
	for (int c = getenv("ONLY") ? atoi(getenv("ONLY")) : 0; c < atoi(argv[2]); c++) {
		if (getenv("ONLY")) { if (c != atoi(getenv("ONLY"))) break; S = 88172645463325252ull ^ (atoll(argv[1]) * 100003 + c) * 0x9E3779B97F4A7C15ull; for (int k = 0; k < 9; k++) rnd(); }
		else if (getenv("FORK")) { // a process and a seed of its own for each case, so that a crash ends only that case
			fflush(stdout); int st; pid_t p = fork(); if (p) { waitpid(p, &st, 0); if (WIFSIGNALED(st)) printf("%d signal %d\n", c, WTERMSIG(st)); continue; }
			case_no = c; signal(SIGSEGV, crashed); signal(SIGABRT, crashed); signal(SIGBUS, crashed); signal(SIGALRM, crashed); alarm(5); // some cases wait for ever
			S = 88172645463325252ull ^ (atoll(argv[1]) * 100003 + c) * 0x9E3779B97F4A7C15ull; for (int k = 0; k < 9; k++) rnd(); }
		int w = in(1, 300), h = in(1, 700), op = in(0, 3), tw = in(1, 64), th = in(1, 5) == 1 ? in(1, 64) : in(1, 4), mt = in(0, 9) ? in(1, 60) : -1, acc = in(0, 2), thr = in(0, 1), per = in(0, 1), n = in(1, 60), style = in(0, 4);
		VipsImage *i = source(w, h), *o = NULL; H = 1469598103934665603ull; calls = 0; fail_at = in(0, 9) ? 0 : in(1, 40); int e;
		if (op <= 1) e = vips_tilecache(i, &o, "tile_width", tw, "tile_height", th, "max_tiles", mt, "access", acc, "threaded", thr, "persistent", per, NULL);
		else if (op == 2) e = in(0, 1) ? vips_linecache(i, &o, "tile_height", th, "threaded", thr, "persistent", per, NULL) : vips_linecache(i, &o, "tile_height", th, "access", acc, "threaded", thr, "persistent", per, NULL);
		else e = vips_sequential(i, &o, "tile_height", th, NULL);
		unsigned long long px = 1469598103934665603ull; int errs = 0;
		if (!e) {
			VipsRegion *r[3]; for (int k = 0; k < 3; k++) r[k] = vips_region_new(o); int y = 0, step = in(1, 20);
			for (int k = 0; k < n; k++) {
				VipsRect q; VipsRegion *g = r[in(0, 2)];
				if (style <= 1) { q.left = 0; q.width = w; q.top = y; q.height = in(1, step + 4); y += step; } // down the image, some overlap
				else if (style == 2) { q.left = 0; q.width = w; q.top = y - in(0, 30); q.top = VIPS_MAX(0, q.top); q.height = in(1, 24); y += in(0, step); } // and back up a little
				else { q.left = in(0, w - 1); q.width = in(1, w); q.top = in(0, h - 1); q.height = in(1, 40); } // anywhere
				if (q.top >= h) { if (style > 1) break; y = 0; q.top = 0; }
				q.width = VIPS_MIN(q.width, w - q.left); q.height = VIPS_MIN(q.height, h - q.top);
				if (!in(0, 30)) vips_image_minimise_all(o);
				if (vips_region_prepare(g, &q)) { errs++; continue; }
				for (int yy = 0; yy < q.height; yy++) { VipsPel *p = VIPS_REGION_ADDR(g, q.left, q.top + yy); for (int x = 0; x < q.width; x++) px = (px ^ p[x]) * 1099511628211ull; }
			}
			for (int k = 0; k < 3; k++) g_object_unref(r[k]); g_object_unref(o); if (!errs) ok++;
		}
		char *m = g_strdup(vips_error_buffer()); g_strdelimit(m, "\n", ';'); vips_error_clear();
		printf("%d op%d %dx%d tile %dx%d max %d access %d style %d: calls %ld %016llx pixels %016llx errors %d %s %s\n", c, op, w, h, tw, th, mt, acc, style, calls, H, px, errs, m, errs || e ? "" : "ok"); g_free(m); g_object_unref(i); if (getenv("FORK")) { fflush(stdout); _exit(0); }
	}
	fprintf(stderr, "ok %ld\n", ok); vips_shutdown(); return 0;
}

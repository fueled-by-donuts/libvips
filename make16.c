/* make16 <in> <width> <out.png>: a 16-bit PNG of a photo, reduced in 16 bits so that the low bits hold data
 *   gcc -O2 make16.c -o make16 $(pkg-config --cflags --libs vips) */
#include <stdlib.h>
#include <vips/vips.h>
int main(int argc, char **v) {
  VipsImage *a, *b, *c;
  if (VIPS_INIT(v[0]) || argc < 4) return 1;
  if (!(a = vips_image_new_from_file(v[1], NULL)) || vips_colourspace(a, &b, VIPS_INTERPRETATION_RGB16, NULL)
      || vips_resize(b, &c, atof(v[2]) / a->Xsize, NULL) || vips_pngsave(c, v[3], "bitdepth", 16, "keep", VIPS_FOREIGN_KEEP_NONE, NULL)) { fputs(vips_error_buffer(), stderr); return 1; }
  return 0;
}

// The older renderer's way of shrinking textures, for mips_gl1.bin: for each case the size, whether the
// filter is the simple one, the picture, and every level down to one pixel, tinted from the second on in
// every other case.
#include "tr_image.c"
#include <stdio.h>
#include <stdlib.h>

refimport_t ri;
trGlobals_t tr;

static cvar_t simple;
static unsigned seed = 12345;
static int next(void) { seed = seed * 1103515245 + 12345; return seed >> 16 & 0x7fff; }
static void *get(int size) { return malloc(size + 1); }
static void drop(void *p) { free(p); }

int main(void) {
	static byte in[4 * 64 * 64];
	ri.Hunk_AllocateTempMemory = get;
	ri.Hunk_FreeTempMemory = drop;
	r_simpleMipMaps = &simple;
	for (int i = 0; i < 48; i++) {
		int w = 1 << next() % 7, h = 1 << next() % 7, level = 0;
		simple.integer = i & 1;
		// R_MipMap2 allocates nothing and copies nothing for a thin picture, so that filter starts square
		if (!simple.integer) h = w;
		fwrite(&w, 4, 1, stdout); fwrite(&h, 4, 1, stdout); fwrite(&simple.integer, 4, 1, stdout);
		for (int k = 0; k < w * h * 4; k++) in[k] = next() >> 4;
		fwrite(in, 4, w * h, stdout);
		while (w > 1 || h > 1) {
			R_MipMap(in, w, h);
			w = w > 1 ? w >> 1 : 1; h = h > 1 ? h >> 1 : 1;
			level++;
			if (i & 2) R_BlendOverTexture(in, w * h, mipBlendColors[level]);
			fwrite(in, 4, w * h, stdout);
		}
	}
	return 0;
}

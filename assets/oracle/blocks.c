/* Unpacks made up GPU blocks with bcdec.h (github.com/iOrange/bcdec, not kept here) to check
 * texture.blood and block_float.blood. Put bcdec.h beside this file, then:
 * cc blocks.c -lz -o blocks && ./blocks > ../fixtures/blocks.txt */
#define BCDEC_IMPLEMENTATION
#define BCDEC_BC4BC5_PRECISE
#include "bcdec.h"
#include <stdio.h>
#include <string.h>
#include <zlib.h>

static unsigned seed;
static int rnd(void) { seed = seed * 1664525u + 1013904223u; return seed >> 24; }

int main(void) {
	static const char *names[] = { "Bc1", "Bc2", "Bc3", "Bc4", "Bc4Signed", "Bc5", "Bc5Signed", "Bc6h", "Bc6hSigned", "Bc7" };
	int f, i, k, x, y;
	for (f = 0; f < 10; f++) {
		int step = f == 0 || f == 3 || f == 4 ? 8 : 16;
		static unsigned char out[1024][64]; static unsigned short half[1024][48];
		memset(out, 0, sizeof out);
		seed = f;
		for (i = 0; i < 1024; i++) {
			unsigned char b[16]; unsigned char px[4][4][4]; signed char s[4][4][2]; unsigned char r[4][4][2];
			for (k = 0; k < step; k++) b[k] = rnd();
			if (f == 9) { int m = i % 9; b[0] = m == 8 ? 0 : (b[0] & ~((2 << m) - 1)) | 1 << m; }
			if (f == 7 || f == 8) b[0] = (b[0] & ~31) | i % 32;
			memset(px, 0, sizeof px);
			if (f == 0) bcdec_bc1(b, px, 16);
			if (f == 1) bcdec_bc2(b, px, 16);
			if (f == 2) bcdec_bc3(b, px, 16);
			if (f == 9) bcdec_bc7(b, px, 16);
			if (f == 7 || f == 8) bcdec_bc6h_half(b, half[i], 12, f == 8);
			if (f == 3 || f == 4) bcdec_bc4(b, r, 8, f == 4);
			if (f == 5 || f == 6) bcdec_bc5(b, r, 8, f == 6);
			if (f == 3 || f == 4) { unsigned char *q = (unsigned char *)r, t[16]; for (y = 0; y < 4; y++) for (x = 0; x < 4; x++) t[y * 4 + x] = q[y * 8 + x]; for (k = 0; k < 16; k++) { px[k / 4][k % 4][0] = t[k]; } }
			if (f == 5 || f == 6) for (k = 0; k < 16; k++) { px[k / 4][k % 4][0] = r[k / 4][k % 4][0]; px[k / 4][k % 4][1] = r[k / 4][k % 4][1]; }
			for (k = 0; k < 16; k++) if (f == 0 || (f >= 3 && f <= 6)) px[k / 4][k % 4][3] = f == 4 || f == 6 ? 127 : 255;
			memcpy(out[i], px, 64);
		}
		if (f == 7 || f == 8) printf("%s|%08lx\n", names[f], crc32(0, (unsigned char *)half, sizeof half));
		else printf("%s|%08lx\n", names[f], crc32(0, (unsigned char *)out, sizeof out));
	}
	return 0;
}

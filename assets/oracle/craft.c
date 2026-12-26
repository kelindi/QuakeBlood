/* Makes small files of kinds the sample content lacks, and records what the C engine makes of them.
 * Writes crafted.bin (the files, one after another), crafted.txt (name|offset|length|width|height|crc
 * of the pixels, or none/error), and scaled.txt (enlarged textures, normal maps and written files). */
#include <setjmp.h>
#include "q_shared.h"
#include "qcommon.h"
#include "tr_local.h"
#include "zlib.h"
#include <jpeglib.h>

refimport_t ri;
glconfig_t glConfig;
static jmp_buf trap;
static cvar_t picmip, upsampleType, upsampleMax, upsample, rounddown;
cvar_t *r_picmip = &picmip, *r_imageUpsampleType = &upsampleType, *r_imageUpsampleMaxSize = &upsampleMax, *r_imageUpsample = &upsample, *r_roundImagesDown = &rounddown;
#include "upsample.inc"

void R_LoadDDS(const char *filename, byte **pic, int *width, int *height, GLenum *picFormat, int *numMips);
void R_SaveDDS(const char *filename, byte *pic, int width, int height, int depth);

static unsigned crc(const void *p, long n) { return (unsigned)crc32(0, p, (unsigned)n); }
static unsigned seed;
static int rnd(void) { seed = seed * 1664525u + 1013904223u; return seed >> 24; }

static void QDECL quiet(int level, const char *fmt, ...) {}
static Q_NO_RETURN void QDECL fail(int code, const char *fmt, ...) { longjmp(trap, 1); }
static void *get(int n) { return calloc(1, n ? n : 1); }

void QDECL Com_Error(int code, const char *fmt, ...) { longjmp(trap, 1); }
void QDECL Com_Printf(const char *fmt, ...) {}
int NextPowerOfTwo(int x) { int i; for (i = 1; i < x; i += i) ; return i; }

static byte *current; static long currentLen;
static long readFile(const char *name, void **buf) { byte *b = malloc(currentLen + 64); memset(b, 0, currentLen + 64); memcpy(b, current, currentLen); *buf = b; return currentLen; }
/* R_LoadPVR reads the size out of the file after it has freed it. */
static void keepFile(void *p) {}
static byte *saved; static int savedLen;
static void writeFile(const char *name, const void *b, int n) { saved = malloc(n); memcpy(saved, b, n); savedLen = n; }

static FILE *bin, *txt; static long at;
typedef void (*loader_t)(const char *, byte **, int *, int *);

static void decode(char *out, loader_t load, byte *data, long len) {
	byte *pic = NULL; int w = 0, h = 0;
	current = data; currentLen = len;
	if (setjmp(trap)) { strcpy(out, "error"); return; }
	load("x", &pic, &w, &h);
	if (pic) sprintf(out, "%d|%d|%08x", w, h, crc(pic, w * h * 4)); else strcpy(out, "none");
}
static byte *keep[4096]; static long keepLen[4096]; static int kept;
static void add(const char *name, loader_t load, byte *data, long len) {
	char line[128];
	fwrite(data, 1, len, bin);
	decode(line, load, data, len);
	fprintf(txt, "%s|%ld|%ld|%s\n", name, at, len, line);
	at += len;
	keep[kept] = malloc(len); memcpy(keep[kept], data, len); keepLen[kept++] = len;
}

/* A picture with slopes, an edge and some noise. */
static byte *paint(int w, int h, int comps) {
	byte *p = malloc(w * h * comps); int x, y, c;
	seed = 7;
	for (y = 0; y < h; y++) for (x = 0; x < w; x++) for (c = 0; c < comps; c++)
		p[(y * w + x) * comps + c] = (byte)(x * 5 * (c + 1) + y * 3 + (x > w / 2 && y > h / 3 ? 90 * c : 0) + (rnd() & 15));
	return p;
}

typedef struct {
	const char *name; int w, h, space, h0, v0, h1, v1, h2, v2, quality, progressive, arith, restart, scans, transform;
} jpg_t;

static const jpeg_scan_info apart[] = { {1,{0},0,63,0,0}, {1,{1},0,63,0,0}, {1,{2},0,63,0,0} };
static const jpeg_scan_info pairs[] = { {2,{0,2},0,63,0,0}, {1,{1},0,63,0,0} };

static void makeJpeg(const jpg_t *j) {
	struct jpeg_compress_struct c; struct jpeg_error_mgr err; unsigned char *mem = NULL; size_t len = 0; int comps;
	byte *p; J_COLOR_SPACE space = j->space;
	comps = space == JCS_GRAYSCALE ? 1 : space == JCS_CMYK ? 4 : 3;
	p = paint(j->w, j->h, comps);
	c.err = jpeg_std_error(&err); jpeg_create_compress(&c);
	jpeg_mem_dest(&c, &mem, &len);
	c.image_width = j->w; c.image_height = j->h; c.input_components = comps;
	c.in_color_space = comps == 1 ? JCS_GRAYSCALE : comps == 4 ? JCS_CMYK : space == JCS_BG_RGB ? space : JCS_RGB;
	jpeg_set_defaults(&c);
	if (j->transform) c.color_transform = JCT_SUBTRACT_GREEN;
	jpeg_set_colorspace(&c, space);
	jpeg_set_quality(&c, j->quality, TRUE);
	c.comp_info[0].h_samp_factor = j->h0; c.comp_info[0].v_samp_factor = j->v0;
	if (comps == 3) {
		c.comp_info[1].h_samp_factor = j->h1; c.comp_info[1].v_samp_factor = j->v1;
		c.comp_info[2].h_samp_factor = j->h2; c.comp_info[2].v_samp_factor = j->v2;
	}
	c.arith_code = j->arith; c.restart_interval = j->restart;
	if (j->progressive) jpeg_simple_progression(&c);
	if (j->scans == 1) { c.scan_info = apart; c.num_scans = 3; }
	if (j->scans == 2) { c.scan_info = pairs; c.num_scans = 2; }
	jpeg_start_compress(&c, TRUE);
	while (c.next_scanline < c.image_height) { JSAMPROW row = p + c.next_scanline * j->w * comps; jpeg_write_scanlines(&c, &row, 1); }
	jpeg_finish_compress(&c);
	add(j->name, R_LoadJPG, mem, len);
	jpeg_destroy_compress(&c);
}

static const jpg_t jpgs[] = {
	{ "jpg 444", 61, 43, JCS_YCbCr, 1,1, 1,1, 1,1, 90 },
	{ "jpg 420", 61, 43, JCS_YCbCr, 2,2, 1,1, 1,1, 75 },
	{ "jpg 422", 61, 43, JCS_YCbCr, 2,1, 1,1, 1,1, 75 },
	{ "jpg 440", 61, 43, JCS_YCbCr, 1,2, 1,1, 1,1, 75 },
	{ "jpg 411", 61, 43, JCS_YCbCr, 4,1, 1,1, 1,1, 75 },
	{ "jpg 410", 61, 43, JCS_YCbCr, 4,2, 1,1, 1,1, 75 },
	{ "jpg 311", 61, 43, JCS_YCbCr, 3,1, 1,1, 1,1, 75 },
	{ "jpg 133", 61, 43, JCS_YCbCr, 1,3, 1,1, 1,3, 75 },
	{ "jpg uneven", 61, 43, JCS_YCbCr, 2,2, 2,1, 1,2, 75 },
	{ "jpg small light", 61, 43, JCS_YCbCr, 1,1, 2,2, 2,1, 75 },
	{ "jpg gray", 61, 43, JCS_GRAYSCALE, 1,1, 0,0, 0,0, 75 },
	{ "jpg gray 22", 61, 43, JCS_GRAYSCALE, 2,2, 0,0, 0,0, 75 },
	{ "jpg rgb", 61, 43, JCS_RGB, 1,1, 1,1, 1,1, 75 },
	{ "jpg rgb no green", 61, 43, JCS_RGB, 1,1, 1,1, 1,1, 75, 0,0,0,0, 1 },
	{ "jpg wide colors", 61, 43, JCS_BG_YCC, 2,2, 1,1, 1,1, 85 },
	{ "jpg wide rgb", 61, 43, JCS_BG_RGB, 1,1, 1,1, 1,1, 85 },
	{ "jpg cmyk", 61, 43, JCS_CMYK, 1,1, 0,0, 0,0, 75 },
	{ "jpg worst", 61, 43, JCS_YCbCr, 2,2, 1,1, 1,1, 1 },
	{ "jpg best", 61, 43, JCS_YCbCr, 2,2, 1,1, 1,1, 100 },
	{ "jpg restart", 61, 43, JCS_YCbCr, 2,2, 1,1, 1,1, 75, 0,0, 3 },
	{ "jpg restart one", 61, 43, JCS_YCbCr, 2,1, 1,1, 1,1, 75, 0,0, 1 },
	{ "jpg apart", 61, 43, JCS_YCbCr, 2,2, 1,1, 1,1, 75, 0,0,0, 1 },
	{ "jpg pairs", 61, 43, JCS_YCbCr, 2,2, 1,1, 1,1, 75, 0,0, 4, 2 },
	{ "jpg progressive", 61, 43, JCS_YCbCr, 2,2, 1,1, 1,1, 75, 1 },
	{ "jpg progressive 444", 61, 43, JCS_YCbCr, 1,1, 1,1, 1,1, 92, 1 },
	{ "jpg progressive gray", 61, 43, JCS_GRAYSCALE, 1,1, 0,0, 0,0, 75, 1 },
	{ "jpg progressive restart", 61, 43, JCS_YCbCr, 2,2, 1,1, 1,1, 75, 1,0, 5 },
	{ "jpg arithmetic", 61, 43, JCS_YCbCr, 2,2, 1,1, 1,1, 75, 0,1 },
	{ "jpg arithmetic restart", 61, 43, JCS_YCbCr, 2,1, 1,1, 1,1, 95, 0,1, 4 },
	{ "jpg arithmetic progressive", 61, 43, JCS_YCbCr, 2,2, 1,1, 1,1, 75, 1,1 },
	{ "jpg arithmetic progressive restart", 61, 43, JCS_YCbCr, 1,1, 1,1, 1,1, 98, 1,1, 7 },
	{ "jpg pixel", 1, 1, JCS_YCbCr, 2,2, 1,1, 1,1, 75 },
};

static void putWord(byte *p, unsigned v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

static void makePvrs(void) {
	static const int types[] = { 1, 2, 3, 4, 9, 10 };
	static const int sizes[][2] = { {16,16}, {8,32}, {32,8}, {16,64}, {4,4} };
	int p, t, s; char name[64];
	for (t = 0; t < 6; t++) for (s = 0; s < 5; s++) for (p = 0; p < (s ? 1 : 3); p++) {
		int w = sizes[s][0], h = sizes[s][1], n = w * h * 2 + 2048 + 4096, i, start = (s == 1) ? 16 : 0;
		byte *d = calloc(1, n + 16 + start);
		if (start) { memcpy(d, "GBIX", 4); putWord(d + 4, 8); }
		memcpy(d + start, "PVRT", 4); putWord(d + start + 4, n + 8); putWord(d + start + 8, (p + s) % 3 | types[t] << 8);
		d[start + 12] = w; d[start + 14] = h;
		seed = 3 + t; for (i = 0; i < n; i++) d[start + 16 + i] = rnd();
		sprintf(name, "pvr %d %d %dx%d", types[t], (p + s) % 3, w, h);
		add(name, R_LoadPVR, d, n + 16 + start);
	}
}

static void loadDds(const char *name, byte **pic, int *w, int *h) {
	GLenum format; int mips;
	R_LoadDDS(name, pic, w, h, &format, &mips);
	if (*pic) { fprintf(txt, "dds format|%x|%d|%d|%d\n", format, mips, *w, *h); *pic = NULL; }
}

static void makeDds(void) {
	static const char *codes[] = { "DXT1","DXT2","DXT3","DXT4","DXT5","ATI1","BC4U","BC4S","ATI2","BC5U","BC5S","XXXX" };
	int i; byte d[4 + 124 + 20 + 1024]; char line[64];
	for (i = 0; i < 12 + 120; i++) {
		memset(d, 0, sizeof d); memcpy(d, "DDS ", 4);
		putWord(d + 4, 124); putWord(d + 8, 0x1007 | (i & 1 ? 0x20000 : 0)); putWord(d + 12, 16); putWord(d + 16, 16); putWord(d + 28, 3);
		putWord(d + 80, 4);
		if (i < 12) memcpy(d + 84, codes[i], 4); else { memcpy(d + 84, "DX10", 4); putWord(d + 128, i - 12); }
		fprintf(txt, "dds|%d|", i); fflush(txt);
		{ long here = ftell(txt); decode(line, loadDds, d, sizeof d); if (ftell(txt) == here) fprintf(txt, "none\n"); }
	}
}

static void damage(const char *dir) {
	int i, k, n = 0; char line[128];
	for (i = 0; i < kept && i < ARRAY_LEN(jpgs); i++) for (k = 0; k < 40; k++) {
		byte *d = malloc(keepLen[i]); long len = keepLen[i]; int c;
		memcpy(d, keep[i], len);
		seed = i * 1000 + k; rnd(); rnd();
		if (k < 14) len = len * (k + 1) / 15;
		else for (c = 0; c < 1 + k % 3; c++) { unsigned a = rnd(); a = a << 8 | rnd(); a = a << 8 | rnd(); a %= len; d[a] = rnd(); }
		/* a damaged size makes C allocate gigabytes; the port refuses those */
		{ long p = 2; int huge = 0;
		  for (; p + 9 < len; p++) if (d[p] == 0xFF && d[p+1] >= 0xC0 && d[p+1] <= 0xCF && d[p+1] != 0xC4 && d[p+1] != 0xC8 && d[p+1] != 0xCC && ((d[p+5] << 8 | d[p+6]) > 600 || (d[p+7] << 8 | d[p+8]) > 600)) huge = 1;
		  if (huge) { free(d); continue; } }
		decode(line, R_LoadJPG, d, len);
		fprintf(txt, "damaged|%d|%d|%s\n", i, k, line); free(d);
	}
}

static void scaled(const char *dir) {
	static const int sizes[][2] = { {64,64}, {100,30}, {200,256}, {2,8}, {1,1}, {128,16} };
	FILE *f; char path[1024]; int s, t, k, n, c;
	snprintf(path, sizeof path, "%s/scaled.txt", dir); f = fopen(path, "w");
	glConfig.maxTextureSize = 4096; rounddown.integer = 1; upsampleMax.integer = 1024;
	for (s = 0; s < 6; s++) for (t = 0; t < 2; t++) for (k = 0; k < 3; k++) for (n = 1; n < 3; n++) for (c = 0; c < 2; c++) {
		int w = sizes[s][0], h = sizes[s][1]; byte *p = paint(w, h, 4), *r = NULL; int size = 0;
		upsample.integer = n; upsampleType.integer = k;
		RawImage_ScaleToPower2(&p, &w, &h, t ? IMGTYPE_NORMAL : IMGTYPE_COLORALPHA, IMGFLAG_PICMIP | IMGFLAG_MIPMAP | (c ? IMGFLAG_CLAMPTOEDGE : 0), &r);
		size = w * h * 4;
		fprintf(f, "enlarged|%d|%d|%d|%d|%d|%d|%d|%d|%08x\n", sizes[s][0], sizes[s][1], t, k, n, c, w, h, crc(p, size));
	}
	for (s = 0; s < 6; s++) for (c = 0; c < 2; c++) {
		int w = sizes[s][0], h = sizes[s][1], i; byte *p = paint(w, h, 4), *out = calloc(1, w * h * 4);
		RGBAtoNormal(p, out, w, h, c);
		fprintf(f, "normal|%d|%d|%d|%08x", w, h, c, crc(out, w * h * 4));
		RGBAtoYCoCgA(p, p, w, h);
		for (i = 0; i < w * h; i++) { int div = MAX(out[i * 4 + 2] - 127, 16); p[i * 4] = CLAMP(p[i * 4] * 128 / div, 0, 255); }
		YCoCgAtoRGBA(p, p, w, h);
		fprintf(f, "|%08x\n", crc(p, w * h * 4));
	}
	{
		static const int qualities[] = { 1, 40, 75, 84, 85, 90, 100 };
		static const int shapes[][2] = { {61,43}, {64,48}, {1,1}, {17,8}, {8,17}, {320,240} };
		for (s = 0; s < 6; s++) for (k = 0; k < 7; k++) {
			int w = shapes[s][0], h = shapes[s][1], cap = w * h * 6 + 4096; byte *p = paint(w, h, 3), *b = malloc(cap);
			int len = RE_SaveJPGToBuffer(b, cap, qualities[k], w, h, p, 0);
			fprintf(f, "jpeg|%d|%d|%d|%d|%08x\n", w, h, qualities[k], len, crc(b, len));
		}
	}
	{ byte *p = paint(4, 6 * 4, 4); R_SaveDDS("x", p, 4, 4, 6); fprintf(f, "dds|%d|%08x\n", savedLen, crc(saved, savedLen)); }
	fclose(f);
}

int main(int argc, char **argv) {
	char path[1024]; int i;
	ri.FS_ReadFile = readFile; ri.FS_FreeFile = keepFile; ri.FS_WriteFile = writeFile; ri.Printf = quiet; ri.Error = fail;
	ri.Malloc = get; ri.Free = free; ri.Hunk_AllocateTempMemory = get; ri.Hunk_FreeTempMemory = free;
	snprintf(path, sizeof path, "%s/crafted.bin", argv[1]); bin = fopen(path, "wb");
	snprintf(path, sizeof path, "%s/crafted.txt", argv[1]); txt = fopen(path, "w");
	for (i = 0; i < ARRAY_LEN(jpgs); i++) makeJpeg(&jpgs[i]);
	makePvrs();
	makeDds();
	damage(argv[1]);
	fclose(bin); fclose(txt);
	scaled(argv[1]);
	return 0;
}

// Runs the unmodified cl_cin.c without the rest of the client.
//   cin_oracle run FILE    one line per chunk read: frame count, picture hash, sound hash
//   cin_oracle make N FILE writes a small random video that uses every kind of chunk and block
#include "cl_cin.c"
#include <stdio.h>
#include <stdlib.h>

clientActive_t cl; clientConnection_t clc; clientStatic_t cls;
vm_t *uivm; int s_soundtime; int s_rawend[MAX_RAW_STREAMS];
refexport_t re; cvar_t *cl_inGameVideo; static cvar_t ingame;
static FILE *in; static long inSize; static int now;

static unsigned fnv(unsigned h, const byte *d, long n) { while (n-- > 0) h = (h ^ *d++) * 16777619u; return h; }
static unsigned soundHash = 2166136261u; static int soundCount;

void QDECL Com_Printf(const char *f, ...) {}
void QDECL Com_DPrintf(const char *f, ...) {}
void QDECL Com_Error(int c, const char *f, ...) { fprintf(stderr, "error %s\n", f); exit(1); }
void S_RawSamples(int s, int n, int rate, int width, int ch, const byte *d, float v, int e) {
	soundCount += n; soundHash = fnv(soundHash, d, (long)n * width * 2);
}
void S_Update(void) {} void S_StopAllSounds(void) {}
long FS_FOpenFileRead(const char *n, fileHandle_t *f, qboolean u) { fseek(in, 0, SEEK_SET); *f = 1; return inSize; }
int FS_Read(void *b, int n, fileHandle_t f) { return fread(b, 1, n, in); }
void FS_FCloseFile(fileHandle_t f) {}
int CL_ScaledMilliseconds(void) { return now; }
char *Cvar_VariableString(const char *n) { return ""; }
void Cvar_Set(const char *n, const char *v) {}
void Cbuf_ExecuteText(int w, const char *t) {}
char *Cmd_Argv(int i) { return ""; }
void Con_Close(void) {}
intptr_t QDECL VM_Call(vm_t *v, int n, ...) { return 0; }
void SCR_AdjustFrom640(float *x, float *y, float *w, float *h) {}
void *Hunk_AllocateTempMemory(int n) { return malloc(n); }
void Hunk_FreeTempMemory(void *p) { free(p); }
int Q_vsnprintf_(void) { return 0; }

static unsigned seed; /* Moved blocks never come from above the picture: C would read whatever lies before its buffer. */
static int rnd(int n) { seed = seed * 1103515245u + 12345u; return (int)((seed >> 12) % n); }
static byte chunk[70000]; static int cn;
static void put(int v) { chunk[cn++] = v; }
static void header(FILE *f, int id, int size, int flags) {
	byte h[8] = { id, id >> 8, size, size >> 8, size >> 16, size >> 24, flags, flags >> 8 }; fwrite(h, 1, 8, f);
}
static void flush(FILE *f, int id, int flags) { header(f, id, cn, flags); fwrite(chunk, 1, cn, f); cn = 0; }
static int word, bits, wordAt;
static void code(int c) { if (!bits) { wordAt = cn; cn += 2; word = 0; bits = 8; } bits--; word |= c << (bits * 2); chunk[wordAt] = word; chunk[wordAt + 1] = word >> 8; }

static void make(int n, const char *path) {
	static const int sizes[5][2] = { {0,0}, {32,32}, {64,16}, {48,24}, {128,64} };
	FILE *f = fopen(path, "wb"); int w = sizes[n][0], h = sizes[n][1], i, k, frame;
	seed = n * 7919;
	header(f, 0x1084, -1, 30);
	put(w); put(w >> 8); put(h); put(h >> 8); put(8); put(0); put(4); put(0); flush(f, ROQ_QUAD_INFO, 0);
	for (frame = 0; frame < 24; frame++) {
		if (frame % 3 == 0) {
			for (i = 0; i < 700 + rnd(300); i++) put(rnd(256)); flush(f, n & 1 ? ZA_SOUND_MONO : ZA_SOUND_STEREO, rnd(65536));
		}
		if (frame % 5 == 0) {
			int two = frame ? 1 + rnd(255) : 256, four = frame ? 1 + rnd(255) : 256;
			for (i = 0; i < two * 6; i++) put(rnd(256));
			for (i = 0; i < four * 4; i++) put(rnd(256));
			flush(f, ROQ_CODEBOOK, frame ? two << 8 | four : 0);
		}
		if (frame == 7) flush(f, ROQ_QUAD_JPEG, 0);
		if (frame == 9) header(f, ROQ_QUAD_HANG, 0, 0);
		bits = 0;
		for (i = 0; i < (w / 16) * (h / 16) * 4 + (h % 16 ? w / 16 * 2 : 0); i++) {
			int c = frame ? rnd(4) : 2 + rnd(2);
			code(c);
			if (c == 1 || c == 2) put(c == 1 ? 0x74 + rnd(6) * 16 + rnd(3) : rnd(256));
			if (c == 3) for (k = 0; k < 4; k++) {
				int s = frame ? rnd(4) : 2 + rnd(2);
				code(s);
				if (s == 1) put(0x74 + rnd(6) * 16 + rnd(3));
				if (s == 2) put(rnd(256));
				if (s == 3) { put(rnd(256)); put(rnd(256)); put(rnd(256)); put(rnd(256)); }
			}
		}
		flush(f, ROQ_QUAD_VQ, frame ? (rnd(3) - 1 & 255) << 8 | (rnd(2) - 1 & 255) : 0);
	}
	fclose(f);
}

int main(int c, char **v) {
	if (c == 4 && !strcmp(v[1], "make")) { make(atoi(v[2]), v[3]); return 0; }
	if (c != 3 || !(in = fopen(v[2], "rb"))) return 2;
	fseek(in, 0, SEEK_END); inSize = ftell(in);
	cl_inGameVideo = &ingame; ingame.integer = 1; cls.glconfig.maxTextureSize = 2048;
	int h = CIN_PlayCinematic("x", 0, 0, 640, 480, 0);
	if (h < 0) return 3;
	currentHandle = h;
	while (cinTable[h].status == FMV_PLAY) {
		RoQInterrupt();
		cin_cache *t = &cinTable[h];
		printf("%ld %x %d %x\n", t->numQuads, t->buf ? fnv(2166136261u, t->buf, t->CIN_WIDTH * t->CIN_HEIGHT * 4) : 0, soundCount, soundHash);
	}
	return 0;
}
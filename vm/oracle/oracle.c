/*
QVM oracle: runs a real .qvm through the C interpreter of the reference engine
(vm.c and vm_interpreted.c, unmodified) against a mock host, and records what
crossed the boundary so the Blood interpreter can be held to the same answers.

  oracle record DATA QVMDIR MAP FRAMES OUTDIR [GAMETYPE]    write qagame/cgame/ui traces
  oracle synth VERSION OUT.qvm OUT.trace         make a program that tries every opcode, and its trace
  oracle replay QVM TRACE [REPEATS]              re-run a trace, checking and timing it
  oracle_debug profile QVM TRACE MAP             re-run a trace, then print what vmprofile and vminfo do

A trace is a stream of little-endian 32-bit words:
  'QVMT' version qvm_lo qvm_hi flags     hash of the .qvm file; flag 1: floats round to int
  1 CALL    13 argument words
  2 SYS     number, hash_lo, hash_hi     the program made a system call
  3 WRITE   address, length, bytes...    the host wrote program memory (padded to 4)
  4 RESULT  value                        the host's answer to the open SYS
  5 RET     value, mem_lo, mem_hi        the open CALL returned
  6 END
The hash covers the number and all 15 argument words of every system call so
far, plus the answers of the shared ones (memset, sin, ...), which both sides
work out themselves and which are therefore not written as events.
QB_ROUND=1 converts floats to int by rounding, as the C interpreter does where Q_ftol is lrintf, instead
of truncating, as the x86 interpreter and compilers do.
*/
#include <dirent.h>
#include <math.h>
#include <stdarg.h>
#include <time.h>
#include "qcommon/vm_local.h"
#include "game/g_public.h"
#include "cgame/cg_public.h"
#include "ui/ui_public.h"
#include "renderercommon/tr_types.h"

#include "synth.h"
#include "botlib/botlib.h"
#include "botlib/l_script.h"
#include "botlib/l_precomp.h"

#define EV_CALL 1
#define EV_SYS 2
#define EV_WRITE 3
#define EV_RESULT 4
#define EV_RET 5
#define EV_END 6

typedef unsigned long long u64;
enum { GAME, CGAME, UI, SYNTH };
extern vm_t *currentVM;
int qb_round;
unsigned long long qb_ops[256];
unsigned long long qb_count;

static int module, verbose;
int qb_reset_find = 1;
static const char *data_dir, *qvm_path;
static vm_t *vm;

/* ---------- the parts of the engine vm.c needs ---------- */
static cvar_t dev_cvar;
cvar_t *com_developer = &dev_cvar;
void QDECL Com_Printf(const char *fmt, ...) { if (verbose) { va_list a; va_start(a, fmt); vprintf(fmt, a); va_end(a); } }
void QDECL Com_DPrintf(const char *fmt, ...) {}
void QDECL Com_Error(int code, const char *fmt, ...) { va_list a; va_start(a, fmt); fprintf(stderr, "Com_Error: "); vfprintf(stderr, fmt, a); fprintf(stderr, "\n"); va_end(a); exit(1); }
void *Hunk_Alloc(int size, ha_pref p) { return calloc(1, size + 16); }
int Hunk_MemoryRemaining(void) { return 64 << 20; }
void *Z_Malloc(int size) { return calloc(1, size); }
void Z_Free(void *p) { free(p); }
cvar_t *Cvar_Get(const char *n, const char *v, int f) { return &dev_cvar; }
void Cmd_AddCommand(const char *n, xcommand_t f) {}
int FS_FindVM(void **s, char *found, int len, const char *name, int dll) { if (!qb_reset_find) return -1; qb_reset_find = 0; Q_strncpyz(found, name, len); return VMI_COMPILED; }
long FS_ReadFileDir(const char *q, void *sp, qboolean unpure, void **buf) {
	FILE *f = fopen(qvm_path, "rb"); long n;
	if (!f) { *buf = NULL; return -1; }
	fseek(f, 0, SEEK_END); n = ftell(f); rewind(f);
	*buf = calloc(1, n + 1); if (fread(*buf, 1, n, f) != (size_t)n) exit(1); fclose(f); return n;
}
static const char *map_path;
long FS_ReadFile(const char *q, void **buf) { const char *was = qvm_path; long n; if (!map_path) { *buf = NULL; return -1; } qvm_path = map_path; n = FS_ReadFileDir(q, NULL, qfalse, buf); qvm_path = was; return n; }
void FS_FreeFile(void *b) { free(b); }
qboolean FS_Which(const char *f, void *s) { return qtrue; }
void *Sys_LoadGameDll(const char *n, vmMainProc *e, intptr_t (*s)(intptr_t, ...)) { return NULL; }
void Sys_UnloadDll(void *h) {}

/* ---------- trace ---------- */
static unsigned *tr; static size_t tr_n, tr_cap, tr_at;
static u64 hash = 0xcbf29ce484222325ull;
static void put(unsigned w) { if (tr_n == tr_cap) { tr_cap = tr_cap ? tr_cap * 2 : 1 << 20; tr = realloc(tr, tr_cap * 4); } tr[tr_n++] = w; }
static u64 mix(u64 h, unsigned w) { return (h ^ w) * 0x100000001b3ull; }
static u64 memsum(void) { u64 h = 0xcbf29ce484222325ull; unsigned *p = (unsigned *)vm->dataBase; int i, n = (vm->dataMask + 1) / 4; for (i = 0; i < n; i++) h = mix(h, p[i]); return h; }

/* The host writes program memory only through here. */
static void W(intptr_t addr, const void *src, int len) {
	int i; unsigned w;
	if (len <= 0) return;
	addr &= vm->dataMask;
	memcpy(vm->dataBase + addr, src, len);
	put(EV_WRITE); put((unsigned)addr); put(len);
	for (i = 0; i < len; i += 4) { w = 0; memcpy(&w, (const byte *)src + i, len - i < 4 ? len - i : 4); put(w); }
}
static void Wstr(intptr_t addr, const char *s, int size) { int n = strlen(s); static char b[65536]; if (size <= 0) return; if (n > size - 1) n = size - 1; memcpy(b, s, n); b[n] = 0; W(addr, b, n + 1); }
static void Wint(intptr_t addr, int v) { if (addr) W(addr, &v, 4); }
#define P(x) ((void *)(vm->dataBase + ((x) & vm->dataMask)))
#define PN(x) ((x) ? P(x) : NULL)
#define S(x) ((char *)P(x))
static int fi(float f) { floatint_t t; t.f = f; return t.i; }
static float F(intptr_t i) { floatint_t t; t.i = (int)i; return t.f; }

static void begin(void) {
	FILE *f = fopen(qvm_path, "rb"); u64 h = 0xcbf29ce484222325ull; int c;
	if (!f) { fprintf(stderr, "cannot open %s\n", qvm_path); exit(1); }
	while ((c = getc(f)) != EOF) h = mix(h, c);
	fclose(f); tr_n = 0; put(0x544d5651); put(2); put((unsigned)h); put((unsigned)(h >> 32)); put(qb_round);
}
static int call(int cmd, int a, int b, int c) {
	int i, r, args[13] = { cmd, a, b, c }; u64 m;
	put(EV_CALL); for (i = 0; i < 13; i++) put(args[i]);
	r = VM_Call(vm, cmd, a, b, c, 0, 0, 0, 0, 0, 0, 0, 0, 0);
	m = memsum(); put(EV_RET); put(r); put((unsigned)m); put((unsigned)(m >> 32));
	return r;
}

/* ---------- system calls all three modules share ---------- */
static qboolean shared(intptr_t *a, int *r) {
	*r = 0;
	switch (a[0]) {
	case TRAP_MEMSET: memset(P(a[1]), a[2], a[3]); return qtrue;
	case TRAP_MEMCPY: memcpy(P(a[1]), P(a[2]), a[3]); return qtrue;
	case TRAP_STRNCPY: strncpy(P(a[1]), P(a[2]), a[3]); *r = a[1]; return qtrue;
	case TRAP_SIN: *r = fi(sin(F(a[1]))); return qtrue;
	case TRAP_COS: *r = fi(cos(F(a[1]))); return qtrue;
	case TRAP_ATAN2: *r = fi(atan2(F(a[1]), F(a[2]))); return qtrue;
	case TRAP_SQRT: *r = fi(sqrt(F(a[1]))); return qtrue;
	}
	if (module == GAME) switch (a[0]) {
	case TRAP_MATRIXMULTIPLY: MatrixMultiply(P(a[1]), P(a[2]), P(a[3])); return qtrue;
	case TRAP_ANGLEVECTORS: AngleVectors(P(a[1]), PN(a[2]), PN(a[3]), PN(a[4])); return qtrue;
	case TRAP_PERPENDICULARVECTOR: PerpendicularVector(P(a[1]), P(a[2])); return qtrue;
	case TRAP_FLOOR: *r = fi(floor(F(a[1]))); return qtrue;
	case TRAP_CEIL: *r = fi(ceil(F(a[1]))); return qtrue;
	} else switch (a[0]) {
	case CG_FLOOR: *r = fi(floor(F(a[1]))); return qtrue;
	case CG_CEIL: *r = fi(ceil(F(a[1]))); return qtrue;
	case CG_ACOS: if (module == CGAME) { *r = fi(Q_acos(F(a[1]))); return qtrue; }
	}
	return qfalse;
}

/* ---------- mock host ---------- */
typedef struct { char name[64], value[1024]; int mod; } mcvar_t;
static mcvar_t cvars[4096]; static int ncvars;
static mcvar_t *cv(const char *n) { int i; for (i = 0; i < ncvars; i++) if (!Q_stricmp(cvars[i].name, n)) return cvars + i; return NULL; }
static mcvar_t *cvset(const char *n, const char *v) { mcvar_t *c = cv(n); if (!c) { c = cvars + ncvars++; Q_strncpyz(c->name, n, 64); } if (strcmp(c->value, v) || !c->mod) { Q_strncpyz(c->value, v, 1024); c->mod++; } return c; }
static mcvar_t *cvdef(const char *n, const char *v) { mcvar_t *c = cv(n); return c ? c : cvset(n, v); }
static void cvupdate(intptr_t p) {
	vmCvar_t *old = P(p), v = *old; mcvar_t *c;
	if ((unsigned)v.handle >= ncvars) return;
	c = cvars + v.handle; if (v.modificationCount == c->mod) return;
	v.modificationCount = c->mod; v.value = atof(c->value); v.integer = atoi(c->value);
	Q_strncpyz(v.string, c->value, sizeof v.string);
	W(p, &v, offsetof(vmCvar_t, string) + strlen(v.string) + 1);
}
static void cvreg(intptr_t p, const char *n, const char *d) { mcvar_t *c = cvdef(n, d); vmCvar_t v; if (!p) return; v.handle = c - cvars; v.modificationCount = -1; W(p, &v, 8); cvupdate(p); }

/* ---------- the menu script parser, which is botlib's ---------- */
static int fopen_(const char *q, intptr_t hp, int mode); static void fread_(intptr_t p, int n, int h); static void fclose_(int h);
static FILE *pcfile;
botlib_import_t botimport;
void QDECL Log_Write(char *fmt, ...) {}
static void QDECL pc_print(int type, char *fmt, ...) { va_list a; va_start(a, fmt); if (verbose) vprintf(fmt, a); va_end(a); }
static void *pc_get(int n) { return calloc(1, n); }
static int pc_open(const char *q, fileHandle_t *h, fsMode_t m) { char p[1024]; long n; snprintf(p, sizeof p, "%s/%s", data_dir, q); *h = 0; if (!(pcfile = fopen(p, "rb"))) return -1; *h = 1; fseek(pcfile, 0, SEEK_END); n = ftell(pcfile); rewind(pcfile); return n; }
static int pc_read(void *b, int n, fileHandle_t h) { return fread(b, 1, n, pcfile); }
static void pc_close(fileHandle_t h) { fclose(pcfile); }
static void pc_init(void) { botimport.Print = pc_print; botimport.GetMemory = pc_get; botimport.FreeMemory = free; botimport.HunkAlloc = pc_get; botimport.FS_FOpenFile = pc_open; botimport.FS_Read = pc_read; botimport.FS_FCloseFile = pc_close; }
static int pc_token(int h, intptr_t p) { pc_token_t t; int r; memset(&t, 0, sizeof t); if ((r = PC_ReadTokenHandle(h, &t))) W(p, &t, offsetof(pc_token_t, string) + strlen(t.string) + 1); return r; }
static int pc_where(int h, intptr_t name, intptr_t line) { char f[128] = ""; int l = 0, r = PC_SourceFileAndLine(h, f, &l); if (r) { Wstr(name, f, 128); Wint(line, l); } return r; }
static void font(intptr_t p) { static fontInfo_t f; int i; memset(&f, 0, sizeof f); f.glyphScale = 1; for (i = 32; i < 127; i++) { f.glyphs[i].height = f.glyphs[i].top = f.glyphs[i].pitch = f.glyphs[i].xSkip = f.glyphs[i].imageWidth = f.glyphs[i].imageHeight = 8; f.glyphs[i].glyph = i; } W(p, &f, sizeof f); }

static int nargs; static char argv_[64][1024], argtext[1024];
static void tokenize(const char *s) {
	Q_strncpyz(argtext, s, 1024); nargs = 0;
	while (*s && nargs < 64) { int n = 0, q = 0; while (*s && *s <= ' ') s++; if (!*s) break; if (*s == '"') { q = 1; s++; }
		while (*s && (q ? *s != '"' : *s > ' ')) { if (n < 1023) argv_[nargs][n++] = *s; s++; } if (q && *s) s++; argv_[nargs++][n] = 0; }
}
static FILE *files[64];
static int fopen_(const char *q, intptr_t hp, int mode) {
	char path[1024]; int i; long n;
	Wint(hp, 0);
	if (mode != FS_READ) return mode == FS_WRITE ? -1 : 0;
	snprintf(path, sizeof path, "%s/%s", data_dir, q);
	for (i = 1; i < 64 && files[i]; i++) ;
	{ DIR *d = opendir(path); if (d) { closedir(d); return -1; } }
	if (i == 64 || !(files[i] = fopen(path, "rb"))) return -1;
	fseek(files[i], 0, SEEK_END); n = ftell(files[i]); rewind(files[i]);
	if (!hp) { fclose(files[i]); files[i] = NULL; } else Wint(hp, i);
	return n;
}
static void fread_(intptr_t p, int n, int h) { char *b = calloc(1, n + 1); if (h > 0 && h < 64 && files[h]) n = fread(b, 1, n, files[h]); W(p, b, n); free(b); }
static void fclose_(int h) { if (h > 0 && h < 64 && files[h]) { fclose(files[h]); files[h] = NULL; } }
static int cmpstr(const void *a, const void *b) { return strcmp(*(char **)a, *(char **)b); }
static int filelist(const char *dir, const char *ext, intptr_t p, int size) {
	char path[1024], *names[4096], *out = calloc(1, size + 1); int n = 0, i, len = 0; DIR *d; struct dirent *e;
	snprintf(path, sizeof path, "%s/%s", data_dir, dir);
	if ((d = opendir(path))) { while ((e = readdir(d)) && n < 4096) { int a = strlen(e->d_name), b = strlen(ext); if (e->d_name[0] == '.') continue; if (!strcmp(ext, "/") ? e->d_type == DT_DIR : a >= b && !Q_stricmp(e->d_name + a - b, ext)) names[n++] = strdup(e->d_name); } closedir(d); }
	qsort(names, n, sizeof *names, cmpstr);
	for (i = 0; i < n; i++) { int l = strlen(names[i]) + 1; if (len + l > size) break; memcpy(out + len, names[i], l); len += l; }
	n = i; if (len < size) len++;
	W(p, out, len); free(out); return n;
}
static int fake_id(const char *s) { static char *n[8192]; static int c; int i; if (!*s) return 0; for (i = 0; i < c; i++) if (!Q_stricmp(n[i], s)) return i + 1; n[c++] = strdup(s); return c; }

/* The world: a floor under the whole map, and other players as boxes. */
static char *entstring, *entp; static float floorz; static float (*bmodels)[10]; static int nbmodels;
static char cs[MAX_CONFIGSTRINGS][1024], userinfo[8][1024];
static usercmd_t cmds[8]; static int now = 1000, cgtime, catcher;
static intptr_t gents; static int ngents, gentsize; static intptr_t gclients; static int gclientsize;
#define GENT(i) ((sharedEntity_t *)P(gents + (i) * gentsize))
static struct { char *text; } scmd[4096]; static int nscmd;
static snapshot_t *snaps; static int nsnaps;

static void load_map(const char *name) {
	char path[1024]; FILE *f; int h[36], i; char *s;
	snprintf(path, sizeof path, "%s/maps/%s.bsp", data_dir, name);
	if (!(f = fopen(path, "rb")) || fread(h, 4, 36, f) != 36) { fprintf(stderr, "no map %s\n", path); exit(1); }
	entstring = calloc(1, h[3] + 1); fseek(f, h[2], SEEK_SET); if (fread(entstring, 1, h[3], f) != h[3]) exit(1);
	nbmodels = h[2 + 7 * 2 + 1] / 40; bmodels = calloc(nbmodels, 40); fseek(f, h[2 + 7 * 2], SEEK_SET); if (fread(bmodels, 40, nbmodels, f) != nbmodels) exit(1);
	fclose(f); entp = entstring;
	floorz = 1e9; for (s = entstring; (s = strstr(s, "\"origin\"")); s++) { float x, y, z; if (sscanf(s + 8, " \"%f %f %f", &x, &y, &z) == 3 && z < floorz) floorz = z; }
	floorz -= 40; i = 0; (void)i;
}
static int enttoken(intptr_t p, int size) {
	char t[1024]; int n = 0;
	while (*entp && *entp <= ' ') entp++;
	if (!*entp) { Wstr(p, "", size); return 0; }
	if (*entp == '"') { entp++; while (*entp && *entp != '"') { if (n < 1023) t[n++] = *entp; entp++; } if (*entp) entp++; }
	else while (*entp > ' ') { if (n < 1023) t[n++] = *entp; entp++; }
	t[n] = 0; Wstr(p, t, size); return 1;
}
static void trace_(intptr_t out, const float *start, const float *mins, const float *maxs, const float *end, int pass, int mask) {
	trace_t t; int i, j; vec3_t zero = { 0, 0, 0 };
	if (!mins) mins = zero; if (!maxs) maxs = zero;
	memset(&t, 0, sizeof t); t.fraction = 1; t.entityNum = ENTITYNUM_NONE;
	if (start[2] + mins[2] < floorz) { t.startsolid = t.allsolid = qtrue; t.fraction = 0; t.entityNum = ENTITYNUM_WORLD; t.contents = CONTENTS_SOLID; }
	else if (end[2] + mins[2] < floorz) { float d1 = start[2] + mins[2] - floorz, d2 = end[2] + mins[2] - floorz; t.fraction = (d1 - 0.125f) / (d1 - d2); if (t.fraction < 0) t.fraction = 0; t.plane.normal[2] = 1; t.plane.dist = floorz; t.plane.type = PLANE_Z; t.contents = CONTENTS_SOLID; t.entityNum = ENTITYNUM_WORLD; }
	if (module == GAME && (mask & CONTENTS_BODY) && !t.startsolid) for (i = 0; i < 8 && i < ngents; i++) {
		sharedEntity_t *g = GENT(i); float t0 = 0, t1 = 1; int ax = 0;
		if (i == pass || !g->r.linked || !(g->r.contents & mask) || g->r.ownerNum == pass) continue;
		for (j = 0; j < 3; j++) { float lo = g->r.absmin[j] - maxs[j], hi = g->r.absmax[j] - mins[j], d = end[j] - start[j], a, b;
			if (d == 0) { if (start[j] <= lo || start[j] >= hi) t1 = -1; continue; }
			a = (lo - start[j]) / d; b = (hi - start[j]) / d; if (a > b) { float x = a; a = b; b = x; } if (a > t0) { t0 = a; ax = j; } if (b < t1) t1 = b; }
		if (t0 < t1 && t0 > 0 && t0 < t.fraction) { t.fraction = t0; t.entityNum = i; t.contents = g->r.contents; VectorClear(t.plane.normal); t.plane.normal[ax] = end[ax] > start[ax] ? -1 : 1; }
	}
	for (i = 0; i < 3; i++) t.endpos[i] = t.fraction == 1 ? end[i] : start[i] + t.fraction * (end[i] - start[i]);
	W(out, &t, sizeof t);
}
static void link_(intptr_t p) {
	sharedEntity_t g = *(sharedEntity_t *)P(p); int i;
	for (i = 0; i < 3; i++) { g.r.absmin[i] = g.r.currentOrigin[i] + g.r.mins[i] - 1; g.r.absmax[i] = g.r.currentOrigin[i] + g.r.maxs[i] + 1; }
	g.r.linked = qtrue; g.r.linkcount++;
	g.s.solid = g.r.bmodel ? SOLID_BMODEL : (g.r.contents & (CONTENTS_SOLID | CONTENTS_BODY)) ? 0x38180f : 0;
	W(p + offsetof(sharedEntity_t, r), &g.r, sizeof g.r); W(p + offsetof(sharedEntity_t, s.solid), &g.s.solid, 4);
}
static int overlap(sharedEntity_t *g, const float *mi, const float *ma) { int j; for (j = 0; j < 3; j++) if (mi[j] > g->r.absmax[j] || ma[j] < g->r.absmin[j]) return 0; return 1; }
static void snapvec(intptr_t p) { vec3_t v; memcpy(v, P(p), 12); Q_SnapVector(&v); W(p, v, 12); }
static void realtime(intptr_t p) { qtime_t t = { 30, 15, 12, 9, 6, 100, 1, 189, 0 }; W(p, &t, sizeof t); }
static void glconfig(intptr_t p) { glconfig_t g; memset(&g, 0, sizeof g); strcpy(g.renderer_string, "mock"); strcpy(g.vendor_string, "mock"); strcpy(g.version_string, "2.0"); g.maxTextureSize = 4096; g.numTextureUnits = 8; g.colorBits = 32; g.depthBits = 24; g.stencilBits = 8; g.vidWidth = 1280; g.vidHeight = 720; g.windowAspect = 1280.0f / 720; g.displayFrequency = 60; W(p, &g, sizeof g); }

static int dropped;
static int game(intptr_t *a) {
	int i, n = 0;
	switch (a[0]) {
	case G_PRINT: if (verbose) printf("game: %s", S(a[1])); return 0;
	case G_ERROR: fprintf(stderr, "game error: %s\n", S(a[1])); exit(1);
	case G_MILLISECONDS: return now;
	case G_CVAR_REGISTER: cvreg(a[1], S(a[2]), S(a[3])); return 0;
	case G_CVAR_UPDATE: cvupdate(a[1]); return 0;
	case G_CVAR_SET: cvset(S(a[1]), a[2] ? S(a[2]) : ""); return 0;
	case G_CVAR_VARIABLE_INTEGER_VALUE: return cv(S(a[1])) ? atoi(cv(S(a[1]))->value) : 0;
	case G_CVAR_VARIABLE_STRING_BUFFER: Wstr(a[2], cv(S(a[1])) ? cv(S(a[1]))->value : "", a[3]); return 0;
	case G_ARGC: return nargs;
	case G_ARGV: Wstr(a[2], a[1] < nargs ? argv_[a[1]] : "", a[3]); return 0;
	case G_FS_FOPEN_FILE: return fopen_(S(a[1]), a[2], a[3]);
	case G_FS_READ: fread_(a[1], a[2], a[3]); return 0;
	case G_FS_FCLOSE_FILE: fclose_(a[1]); return 0;
	case G_FS_GETFILELIST: return filelist(S(a[1]), S(a[2]), a[3], a[4]);
	case G_LOCATE_GAME_DATA: gents = a[1]; ngents = a[2]; gentsize = a[3]; gclients = a[4]; gclientsize = a[5]; return 0;
	case G_DROP_CLIENT: dropped |= 1 << a[1]; printf("drop client %d: %s\n", (int)a[1], S(a[2])); call(GAME_CLIENT_DISCONNECT, a[1], 0, 0); return 0;	/* re-enters the program */
	case G_SEND_SERVER_COMMAND: if (((int)a[1] == -1 || a[1] == 0) && nscmd < 4095) scmd[++nscmd].text = strdup(S(a[2])); return 0;
	case G_SET_CONFIGSTRING: Q_strncpyz(cs[a[1]], a[2] ? S(a[2]) : "", 1024); return 0;
	case G_GET_CONFIGSTRING: Wstr(a[2], cs[a[1]], a[3]); return 0;
	case G_GET_USERINFO: Wstr(a[2], userinfo[a[1] & 7], a[3]); return 0;
	case G_SET_USERINFO: Q_strncpyz(userinfo[a[1] & 7], S(a[2]), 1024); return 0;
	case G_GET_SERVERINFO: Wstr(a[1], cs[CS_SERVERINFO], a[2]); return 0;
	case G_SET_BRUSH_MODEL: { sharedEntity_t g = *(sharedEntity_t *)P(a[1]); i = atoi(S(a[2]) + 1); if (i < 0 || i >= nbmodels) i = 0; g.s.modelindex = i; memcpy(g.r.mins, bmodels[i], 12); memcpy(g.r.maxs, bmodels[i] + 3, 12); g.r.bmodel = qtrue; g.r.contents = -1; W(a[1], &g, sizeof g); link_(a[1]); return 0; }
	case G_TRACE: case G_TRACECAPSULE: trace_(a[1], P(a[2]), PN(a[3]), PN(a[4]), P(a[5]), a[6], a[7]); return 0;
	case G_POINT_CONTENTS: return 0;
	case G_IN_PVS: case G_IN_PVS_IGNORE_PORTALS: case G_AREAS_CONNECTED: return 1;
	case G_LINKENTITY: link_(a[1]); return 0;
	case G_UNLINKENTITY: Wint(a[1] + offsetof(sharedEntity_t, r.linked), 0); return 0;
	case G_ENTITIES_IN_BOX: for (i = 0; i < ngents && n < a[4]; i++) if (GENT(i)->r.linked && overlap(GENT(i), P(a[1]), P(a[2]))) { Wint(a[3] + n * 4, i); n++; } return n;
	case G_ENTITY_CONTACT: case G_ENTITY_CONTACTCAPSULE: return overlap(P(a[3]), P(a[1]), P(a[2]));
	case G_GET_USERCMD: W(a[2], &cmds[a[1] & 7], sizeof(usercmd_t)); return 0;
	case G_GET_ENTITY_TOKEN: return enttoken(a[1], a[2]);
	case G_REAL_TIME: realtime(a[1]); return now / 1000;
	case G_SNAPVECTOR: snapvec(a[1]); return 0;
	}
	return 0;
}

static int cgame(intptr_t *a) {
	switch (a[0]) {
	case CG_PRINT: if (verbose) printf("cgame: %s", S(a[1])); return 0;
	case CG_ERROR: fprintf(stderr, "cgame error: %s\n", S(a[1])); exit(1);
	case CG_MILLISECONDS: return cgtime;
	case CG_CVAR_REGISTER: cvreg(a[1], S(a[2]), S(a[3])); return 0;
	case CG_CVAR_UPDATE: cvupdate(a[1]); return 0;
	case CG_CVAR_SET: cvset(S(a[1]), a[2] ? S(a[2]) : ""); return 0;
	case CG_CVAR_VARIABLESTRINGBUFFER: Wstr(a[2], cv(S(a[1])) ? cv(S(a[1]))->value : "", a[3]); return 0;
	case CG_ARGC: return nargs;
	case CG_ARGV: Wstr(a[2], a[1] < nargs ? argv_[a[1]] : "", a[3]); return 0;
	case CG_ARGS: Wstr(a[1], argtext, a[2]); return 0;
	case CG_FS_FOPENFILE: return fopen_(S(a[1]), a[2], a[3]);
	case CG_FS_READ: fread_(a[1], a[2], a[3]); return 0;
	case CG_FS_FCLOSEFILE: fclose_(a[1]); return 0;
	case CG_CM_NUMINLINEMODELS: return nbmodels;
	case CG_CM_INLINEMODEL: return a[1] + 1;
	case CG_CM_TEMPBOXMODEL: case CG_CM_TEMPCAPSULEMODEL: return 255;
	case CG_CM_BOXTRACE: case CG_CM_CAPSULETRACE: trace_(a[1], P(a[2]), PN(a[4]), PN(a[5]), P(a[3]), -1, a[7]); return 0;
	case CG_CM_TRANSFORMEDBOXTRACE: case CG_CM_TRANSFORMEDCAPSULETRACE: { trace_t t; memset(&t, 0, sizeof t); t.fraction = 1; memcpy(t.endpos, P(a[3]), 12); W(a[1], &t, sizeof t); return 0; }
	case CG_S_REGISTERSOUND: case CG_R_REGISTERMODEL: case CG_R_REGISTERSKIN: case CG_R_REGISTERSHADER: case CG_R_REGISTERSHADERNOMIP: return fake_id(S(a[1]));
	case CG_R_MODELBOUNDS: { float mi[3] = { -16, -16, -24 }, ma[3] = { 16, 16, 32 }; W(a[2], mi, 12); W(a[3], ma, 12); return 0; }
	case CG_R_LERPTAG: { orientation_t o; memset(&o, 0, sizeof o); o.origin[2] = 8; o.axis[0][0] = o.axis[1][1] = o.axis[2][2] = 1; W(a[1], &o, sizeof o); return 1; }
	case CG_GETGLCONFIG: glconfig(a[1]); return 0;
	case CG_GETGAMESTATE: { static gameState_t g; int i; memset(&g, 0, sizeof g); g.dataCount = 1; for (i = 0; i < MAX_CONFIGSTRINGS; i++) if (cs[i][0]) { int l = strlen(cs[i]) + 1; g.stringOffsets[i] = g.dataCount; memcpy(g.stringData + g.dataCount, cs[i], l); g.dataCount += l; } W(a[1], &g, sizeof g); return 0; }
	case CG_GETCURRENTSNAPSHOTNUMBER: { int n = 0; while (n + 1 < nsnaps && snaps[n + 1].serverTime <= cgtime + 50) n++; Wint(a[1], n + 1); Wint(a[2], snaps[n].serverTime); return 0; }
	case CG_GETSNAPSHOT: { snapshot_t *s; if (a[1] < 1 || a[1] > nsnaps) return 0; s = snaps + a[1] - 1; W(a[2], s, offsetof(snapshot_t, entities) + s->numEntities * sizeof(entityState_t)); W(a[2] + offsetof(snapshot_t, numServerCommands), &s->numServerCommands, 8); return 1; }
	case CG_GETSERVERCOMMAND: if (a[1] < 1 || a[1] > nscmd) return 0; tokenize(scmd[a[1]].text); return 1;
	case CG_GETCURRENTCMDNUMBER: return cgtime / 16;
	case CG_GETUSERCMD: { usercmd_t c; memset(&c, 0, sizeof c); c.serverTime = a[1] * 16; c.angles[YAW] = a[1] * 97; c.forwardmove = 127; c.weapon = 2; W(a[2], &c, sizeof c); return 1; }
	case CG_MEMORY_REMAINING: return 64 << 20;
	case CG_REAL_TIME: realtime(a[1]); return cgtime / 1000;
	case CG_SNAPVECTOR: snapvec(a[1]); return 0;
	case CG_GET_ENTITY_TOKEN: return enttoken(a[1], a[2]);
	case CG_R_INPVS: return 1;
	case CG_R_REGISTERFONT: font(a[3]); return 0;
	case CG_PC_LOAD_SOURCE: return PC_LoadSourceHandle(S(a[1]));
	case CG_PC_FREE_SOURCE: return PC_FreeSourceHandle(a[1]);
	case CG_PC_READ_TOKEN: return pc_token(a[1], a[2]);
	case CG_PC_SOURCE_FILE_AND_LINE: return pc_where(a[1], a[2], a[3]);
	case CG_KEY_GETCATCHER: return catcher;
	case CG_KEY_SETCATCHER: catcher = a[1]; return 0;
	}
	return 0;
}

static int ui(intptr_t *a) {
	switch (a[0]) {
	case UI_PRINT: if (verbose) printf("ui: %s", S(a[1])); return 0;
	case UI_ERROR: fprintf(stderr, "ui error: %s\n", S(a[1])); exit(1);
	case UI_MILLISECONDS: return cgtime;
	case UI_CVAR_REGISTER: cvreg(a[1], S(a[2]), S(a[3])); return 0;
	case UI_CVAR_CREATE: cvdef(S(a[1]), S(a[2])); return 0;
	case UI_CVAR_UPDATE: cvupdate(a[1]); return 0;
	case UI_CVAR_SET: cvset(S(a[1]), a[2] ? S(a[2]) : ""); return 0;
	case UI_CVAR_SETVALUE: { char b[64]; float f = F(a[2]); if (f == (int)f) sprintf(b, "%i", (int)f); else sprintf(b, "%f", f); cvset(S(a[1]), b); return 0; }
	case UI_CVAR_VARIABLEVALUE: return fi(cv(S(a[1])) ? atof(cv(S(a[1]))->value) : 0);
	case UI_CVAR_VARIABLESTRINGBUFFER: Wstr(a[2], cv(S(a[1])) ? cv(S(a[1]))->value : "", a[3]); return 0;
	case UI_ARGC: return nargs;
	case UI_ARGV: Wstr(a[2], a[1] < nargs ? argv_[a[1]] : "", a[3]); return 0;
	case UI_FS_FOPENFILE: return fopen_(S(a[1]), a[2], a[3]);
	case UI_FS_READ: fread_(a[1], a[2], a[3]); return 0;
	case UI_FS_FCLOSEFILE: fclose_(a[1]); return 0;
	case UI_FS_GETFILELIST: return filelist(S(a[1]), S(a[2]), a[3], a[4]);
	case UI_R_REGISTERMODEL: case UI_R_REGISTERSKIN: case UI_R_REGISTERSHADERNOMIP: case UI_S_REGISTERSOUND: return fake_id(S(a[1]));
	case UI_CM_LERPTAG: { orientation_t o; memset(&o, 0, sizeof o); o.axis[0][0] = o.axis[1][1] = o.axis[2][2] = 1; W(a[1], &o, sizeof o); return 1; }
	case UI_R_MODELBOUNDS: { float mi[3] = { -16, -16, -24 }, ma[3] = { 16, 16, 32 }; W(a[2], mi, 12); W(a[3], ma, 12); return 0; }
	case UI_KEY_KEYNUMTOSTRINGBUF: { char b[8] = { a[1] > 32 && a[1] < 127 ? a[1] : '?', 0 }; Wstr(a[2], b, a[3]); return 0; }
	case UI_KEY_GETBINDINGBUF: Wstr(a[2], a[1] == 'w' ? "+forward" : "", a[3]); return 0;
	case UI_KEY_GETCATCHER: return catcher;
	case UI_KEY_SETCATCHER: catcher = a[1]; return 0;
	case UI_KEY_ISDOWN: return 0;
	case UI_GETGLCONFIG: glconfig(a[1]); return 0;
	case UI_GETCLIENTSTATE: { uiClientState_t s; memset(&s, 0, sizeof s); s.connState = CA_DISCONNECTED; W(a[1], &s, sizeof s); return 0; }
	case UI_GETCONFIGSTRING: Wstr(a[2], cs[a[1]], a[3]); return cs[a[1]][0] != 0;
	case UI_MEMORY_REMAINING: return 64 << 20;
	case UI_REAL_TIME: realtime(a[1]); return cgtime / 1000;
	case UI_R_REGISTERFONT: font(a[3]); return 0;
	case UI_PC_LOAD_SOURCE: return PC_LoadSourceHandle(S(a[1]));
	case UI_PC_FREE_SOURCE: return PC_FreeSourceHandle(a[1]);
	case UI_PC_READ_TOKEN: return pc_token(a[1], a[2]);
	case UI_PC_SOURCE_FILE_AND_LINE: return pc_where(a[1], a[2], a[3]);
	case UI_GET_CDKEY: Wstr(a[1], "", a[2]); return 0;
	}
	return 0;
}

/* The host of a synthetic program: 0 reports a value, 1 calls back into the program. */
static int synth(intptr_t *a) { return a[0] == 1 ? call(a[1], a[2], a[3], 0) : (int)(a[1] * 3 + a[2]); }

static u64 nsys, nshared;
static intptr_t record_sys(intptr_t *a) {
	int i, r;
	for (i = 0; i < 16; i++) hash = mix(hash, (unsigned)a[i]);
	nsys++;
	if (module != SYNTH && shared(a, &r)) { hash = mix(hash, r); nshared++; return r; }
	put(EV_SYS); put(a[0]); put((unsigned)hash); put((unsigned)(hash >> 32));
	r = module == GAME ? game(a) : module == CGAME ? cgame(a) : module == UI ? ui(a) : synth(a);
	put(EV_RESULT); put(r);
	return r;
}

/* ---------- replay ---------- */
static int checking;
static void bad(const char *what) { fprintf(stderr, "replay mismatch: %s at word %zu\n", what, tr_at); exit(1); }
static void replay_call(void) {
	int *a = (int *)tr + tr_at, r; tr_at += 13;
	r = VM_Call(vm, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10], a[11], a[12]);
	if (tr[tr_at] != EV_RET) bad("return");
	if (checking) { u64 m = memsum(); if (tr[tr_at + 1] != r) bad("value"); if (tr[tr_at + 2] != (unsigned)m || tr[tr_at + 3] != (unsigned)(m >> 32)) bad("memory"); }
	tr_at += 4;
}
static intptr_t replay_sys(intptr_t *a) {
	int i, r;
	nsys++;
	if (checking) for (i = 0; i < 16; i++) hash = mix(hash, (unsigned)a[i]);
	if (module != SYNTH && shared(a, &r)) { if (checking) hash = mix(hash, r); return r; }
	if (tr[tr_at] != EV_SYS || tr[tr_at + 1] != (unsigned)a[0]) bad("system call");
	if (checking && (tr[tr_at + 2] != (unsigned)hash || tr[tr_at + 3] != (unsigned)(hash >> 32))) bad("arguments");
	tr_at += 4;
	for (;;) switch (tr[tr_at++]) {
	case EV_WRITE: memcpy(vm->dataBase + tr[tr_at], tr + tr_at + 2, tr[tr_at + 1]); tr_at += 2 + (tr[tr_at + 1] + 3) / 4; break;
	case EV_CALL: replay_call(); break;
	case EV_RESULT: return (int)tr[tr_at++];
	default: bad("event");
	}
}
static double secs(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static void replay(const char *qvm, const char *trace, int repeats) {
	FILE *f = fopen(trace, "rb"); int i; double best = 1e9, first = 0; byte *image;
	qvm_path = qvm; module = strstr(qvm, "qagame") ? GAME : strstr(qvm, "cgame") ? CGAME : strstr(qvm, "synth") ? SYNTH : UI;
	fseek(f, 0, SEEK_END); tr_n = ftell(f) / 4; rewind(f); tr = malloc(tr_n * 4); if (fread(tr, 4, tr_n, f) != tr_n) exit(1); fclose(f);
	if (tr[0] != 0x544d5651 || tr[1] != 2) { fprintf(stderr, "%s is not a version 2 trace\n", trace); exit(1); }
	qb_round = tr[4] & 1;
	vm = VM_Create("m", replay_sys, VMI_BYTECODE); if (!vm) exit(1);
	image = malloc(vm->dataAlloc); memcpy(image, vm->dataBase, vm->dataAlloc);
	for (i = 0; i <= repeats; i++) {
		double t; checking = i == 0 && !map_path; memcpy(vm->dataBase, image, vm->dataAlloc); tr_at = 5; nsys = 0; hash = 0xcbf29ce484222325ull; qb_count = 0;
		t = secs(); while (tr[tr_at] == EV_CALL) { tr_at++; replay_call(); } t = secs() - t;
		if (tr[tr_at] != EV_END) bad("end");
		if (i == 0) first = t; else if (t < best) best = t;
	}
	if (map_path) return;
	printf("%s: matches; %llu system calls", qvm, nsys);
	if (qb_count) printf("; %llu instructions", qb_count);
	if (repeats) printf("; best %.3f ms (checked run %.3f ms)", best * 1e3, first * 1e3);
	printf("\n");
	if (qb_count && getenv("QB_OPS")) for (i = 0; i < 60; i++) printf("%2d %llu\n", i, qb_ops[i]);
}

/* DEBUG_VM leaves frame pointers in program memory, so sums and argument hashes are not compared. */
void VM_VmProfile_f(void); void VM_VmInfo_f(void);
static void profile(const char *qvm, const char *trace, const char *map) {
	map_path = map; dev_cvar.integer = 1;
	replay(qvm, trace, 0); verbose = 1; VM_VmProfile_f(); VM_VmInfo_f();
}

/* ---------- record ---------- */
static void start(int m, const char *dir, const char *name) {
	static char path[1024]; snprintf(path, sizeof path, "%s/%s.qvm", dir, name); qvm_path = path;
	module = m; tr_n = 0; hash = 0xcbf29ce484222325ull; nsys = nshared = 0; entp = entstring; begin();
	VM_Init(); qb_reset_find = 1;
	vm = VM_Create(name, record_sys, VMI_BYTECODE); if (!vm) { fprintf(stderr, "cannot load %s\n", path); exit(1); }
}
static void finish(const char *out, const char *name) {
	char path[1024]; FILE *f; put(EV_END);
	snprintf(path, sizeof path, "%s/%s.trace", out, name); f = fopen(path, "wb"); fwrite(tr, 4, tr_n, f); fclose(f);
	printf("%s: %llu system calls (%llu shared), %llu instructions, trace %zu bytes\n", name, nsys, nshared, qb_count, tr_n * 4); qb_count = 0;
}
static void record(const char *dir, const char *map, int frames, const char *out, int gametype) {
	int i, f, k;
	load_map(map);
	cvset("mapname", map); cvset("sv_maxclients", "8"); cvset("g_gametype", va("%d", gametype)); cvset("dedicated", "0"); cvset("sv_running", "1");
	cvset("g_inactivity", "1"); cvset("model", "sarge"); cvset("headmodel", "sarge"); cvset("com_blood", "1"); cvset("sv_cheats", "1"); cvset("cl_run", "1");
	snprintf(cs[CS_SERVERINFO], 1024, "\\sv_maxclients\\8\\mapname\\%s\\g_gametype\\%d\\fraglimit\\20\\timelimit\\0\\protocol\\71", map, gametype);
	strcpy(cs[CS_SYSTEMINFO], "\\sv_serverid\\1000\\sv_pure\\0");
	start(GAME, dir, "qagame");
	call(GAME_INIT, now, 42, 0);
	for (i = 0; i < 4; i++) { now += 100; call(GAME_RUN_FRAME, now, 0, 0); }
	for (i = 0; i < 4; i++) {
		snprintf(userinfo[i], 1024, "\\name\\Player%d\\rate\\25000\\snaps\\20\\model\\sarge\\headmodel\\sarge\\handicap\\100\\color1\\4\\color2\\5\\ip\\%s\\cl_guid\\0123456789ABCDEF0123456789ABCDE%d", i, i == 3 ? "10.0.0.3" : "localhost", i);
		if ((k = call(GAME_CLIENT_CONNECT, i, 1, 0))) { fprintf(stderr, "client refused: %s\n", S(k)); exit(1); }
		call(GAME_CLIENT_BEGIN, i, 0, 0);
	}
	snaps = calloc(frames, sizeof *snaps);
	for (f = 0; f < frames; f++) {
		snapshot_t *s = snaps + f;
		now += 50;
		for (i = 0; i < 4; i++) { usercmd_t *c = cmds + i; int k;
			if (dropped & 1 << i) continue;
			for (k = 0; k < 2; k++) {
				c->serverTime = now - 25 + k * 25;
				if (i < 3) { c->angles[YAW] = (f * 331 + i * 16384) & 65535; c->forwardmove = (f / 20 + i) % 3 ? 127 : -127; c->rightmove = (f / 13) % 2 ? 90 : -90; c->upmove = f % 37 == 0 ? 127 : 0; c->buttons = f % 9 < 5 ? BUTTON_ATTACK : 0; c->weapon = 1 + (f / 30) % 8; }
				call(GAME_CLIENT_THINK, i, 0, 0); } }
		if (f % 40 == 5) { tokenize("give all"); call(GAME_CLIENT_COMMAND, 0, 0, 0); }
		if (f % 40 == 25) { tokenize("say hello there"); call(GAME_CLIENT_COMMAND, 1, 0, 0); tokenize("score"); call(GAME_CLIENT_COMMAND, 0, 0, 0); }
		call(GAME_RUN_FRAME, now, 0, 0);
		s->serverTime = now; s->ping = 40; s->ps = *(playerState_t *)P(gclients); s->serverCommandSequence = nscmd;
		for (i = 1; i < ngents && s->numEntities < MAX_ENTITIES_IN_SNAPSHOT; i++) { sharedEntity_t *g = GENT(i); if (g->r.linked && !(g->r.svFlags & SVF_NOCLIENT) && (g->s.number == i)) s->entities[s->numEntities++] = g->s; }
		nsnaps = f + 1;
	}
	call(GAME_SHUTDOWN, 0, 0, 0);
	finish(out, "qagame");

	start(CGAME, dir, "cgame"); cgtime = snaps[0].serverTime;
	call(CG_INIT, 1, 0, 0);
	for (f = 0; f < frames * 3 - 6; f++) { cgtime = snaps[0].serverTime + f * 17; call(CG_DRAW_ACTIVE_FRAME, cgtime, 0, 0); }
	tokenize("+scores"); call(CG_CONSOLE_COMMAND, 0, 0, 0); call(CG_DRAW_ACTIVE_FRAME, cgtime + 5, 0, 0);
	call(CG_CROSSHAIR_PLAYER, 0, 0, 0); call(CG_SHUTDOWN, 0, 0, 0);
	finish(out, "cgame");

	start(UI, dir, "ui");
	call(UI_GETAPIVERSION, 0, 0, 0); call(UI_INIT, 0, 0, 0); call(UI_SET_ACTIVE_MENU, UIMENU_MAIN, 0, 0);
	for (f = 0; f < frames; f++) {
		cgtime += 16; call(UI_REFRESH, cgtime, 0, 0); call(UI_IS_FULLSCREEN, 0, 0, 0);
		if (f % 3 == 0) call(UI_MOUSE_EVENT, (f * 7) % 23 - 11, (f * 5) % 17 - 6, 0);
		if (f % 10 == 4) { static const int keys[] = { 13, 133, 133, 13, 27, 133, 13, 134, 13, 27, 27 }; i = keys[f / 10 % 11]; call(UI_KEY_EVENT, i, 1, 0); call(UI_KEY_EVENT, i, 0, 0); }
	}
	call(UI_SHUTDOWN, 0, 0, 0);
	finish(out, "ui");
}

static void synthesize(int version, const char *qvm, const char *trace) {
	FILE *f; qvm_path = qvm; synth_write(version, qvm);
	module = SYNTH; begin(); vm = VM_Create("synth", record_sys, VMI_BYTECODE); if (!vm) exit(1);
	call(0, 1, 2, 3); call(1, 9, 0, 0); call(2, 300, 0, 0); put(EV_END);
	f = fopen(trace, "wb"); fwrite(tr, 4, tr_n, f); fclose(f);
	printf("synth: %d instructions, %llu system calls\n", sy_ic, nsys);
}

int main(int argc, char **argv) {
	verbose = getenv("QB_VERBOSE") != NULL; qb_round = getenv("QB_ROUND") != NULL; pc_init();
	if (argc >= 7 && !strcmp(argv[1], "record")) { data_dir = argv[2]; record(argv[3], argv[4], atoi(argv[5]), argv[6], argc > 7 ? atoi(argv[7]) : 0); return 0; }
	if (argc >= 5 && !strcmp(argv[1], "synth")) { VM_Init(); synthesize(atoi(argv[2]), argv[3], argv[4]); return 0; }
	if (argc >= 5 && !strcmp(argv[1], "profile")) { VM_Init(); profile(argv[2], argv[3], argv[4]); return 0; }
	if (argc >= 4 && !strcmp(argv[1], "replay")) { VM_Init(); replay(argv[2], argv[3], argc > 4 ? atoi(argv[4]) : 0); return 0; }
	fprintf(stderr, "usage: oracle record DATA QVMDIR MAP FRAMES OUTDIR [GAMETYPE] | oracle replay QVM TRACE [REPEATS]\n"); return 2;
}

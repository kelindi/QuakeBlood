/* Runs ioquake3's own file system, image loaders, mipmap code and WAV codec over the game data and
   writes what they produce as text. See build.sh. Host services the engine files expect are stubbed. */
#include <dirent.h>
#include <setjmp.h>
#include <sys/stat.h>
#include "q_shared.h"
#include "qcommon.h"
#include "tr_common.h"
#include "../client/client.h"
#include "../client/snd_codec.h"
#include "zlib.h"

refimport_t ri;
static jmp_buf trap;
static char lastError[1024];

/* ---- stubs ---- */
void QDECL Com_Error(int code, const char *fmt, ...) {
	va_list a; va_start(a, fmt); vsnprintf(lastError, sizeof lastError, fmt, a); va_end(a);
	longjmp(trap, 1);
}
void QDECL Com_Printf(const char *fmt, ...) {}
void QDECL Com_DPrintf(const char *fmt, ...) {}
static void QDECL quiet(int level, const char *fmt, ...) {}
void *Z_Malloc(int n) { return calloc(1, n ? n : 1); }
void *Z_TagMalloc(int n, int t) { return calloc(1, n ? n : 1); }
void Z_Free(void *p) { free(p); }
void *Hunk_AllocateTempMemory(int n) { return calloc(1, n ? n : 1); }
void Hunk_FreeTempMemory(void *p) { free(p); }
void Hunk_ClearTempMemory(void) {}
char *CopyString(const char *s) { return strdup(s); }
void S_ClearSoundBuffer(void) {}
void Cmd_AddCommand(const char *n, xcommand_t f) {}
void Cmd_RemoveCommand(const char *n) {}
void Com_ReadCDKey(const char *f) {}
void Com_AppendCDKey(const char *f) {}
void Cbuf_AddText(const char *t) {}
void Com_StartupVariable(const char *n) {}
qboolean Com_SafeMode(void) { return qfalse; }
void Com_GameRestart(int f, qboolean d) {}
void Sys_RemovePIDFile(const char *d) {}
void Sys_InitPIDFile(const char *d) {}
FILE *Sys_FOpen(const char *p, const char *m) { struct stat st; if (!stat(p, &st) && S_ISDIR(st.st_mode)) return NULL; return fopen(p, m); }
qboolean Sys_Mkdir(const char *p) { mkdir(p, 0777); return qtrue; }
FILE *Sys_Mkfifo(const char *p) { return NULL; }
qboolean Sys_DllExtension(const char *n) { return COM_CompareExtension(n, DLL_EXT); }
qboolean Sys_OpenFolderInFileManager(const char *p, qboolean c) { return qfalse; }
cvar_t *com_journal, *com_basegame, *com_protocol, *com_legacyprotocol, *com_standalone, *com_homepath;
fileHandle_t com_journalDataFile;
qboolean com_fullyInitialized = qtrue;
int demo_protocols[] = { 67, 66, 0 };

static char basePath[1024], homePath[1024];
static cvar_t cvars[64]; static int numCvars;
cvar_t *Cvar_Get(const char *name, const char *value, int flags) {
	int i;
	for (i = 0; i < numCvars; i++) if (!strcmp(cvars[i].name, name)) return &cvars[i];
	if (!strcmp(name, "fs_basepath")) value = basePath;
	if (!strcmp(name, "fs_homepath")) value = homePath;
	cvars[numCvars].name = strdup(name); cvars[numCvars].string = strdup(value); cvars[numCvars].integer = atoi(value);
	return &cvars[numCvars++];
}
void Cvar_Set(const char *n, const char *v) { cvar_t *c = Cvar_Get(n, v, 0); c->string = strdup(v); c->integer = atoi(v); }
void Cvar_ForceReset(const char *n) {}
char *Cvar_VariableString(const char *n) { return Cvar_Get(n, "", 0)->string; }
void Cvar_SetDescription(cvar_t *c, const char *d) {}
char *Sys_DefaultInstallPath(void) { return basePath; }
char *Sys_DefaultAppPath(void) { return ""; }
char *Sys_SteamPath(void) { return ""; }
char *Sys_GogPath(void) { return ""; }
char *Sys_MicrosoftStorePath(void) { return ""; }
char *Sys_DefaultHomeConfigPath(void) { return homePath; }
char *Sys_DefaultHomeDataPath(void) { return homePath; }
char *Sys_DefaultHomeStatePath(void) { return homePath; }

static int tokc; static char *tokv[1024]; static char tokb[65536];
void Cmd_TokenizeString(const char *s) {
	char *p; tokc = 0; Q_strncpyz(tokb, s ? s : "", sizeof tokb);
	for (p = strtok(tokb, " \n\t"); p; p = strtok(NULL, " \n\t")) tokv[tokc++] = p;
}
int Cmd_Argc(void) { return tokc; }
char *Cmd_Argv(int i) { return i < tokc ? tokv[i] : ""; }
/* Com_Filter and Sys_ListFiles, lifted from common.c and sys_unix.c */
#include "../sys/sys_local.h"
#define MAX_FOUND_FILES 0x1000
#include "listing.inc"
char **FS_ListFilteredFiles(const char *path, const char *extension, char *filter, int *numfiles, qboolean stripPath, qboolean allowNonPureFilesOnDisk);
void Sys_FreeFileList(char **l) {}

/* ---- the image code under test ---- */
float Q_rsqrt_(float f) { return Q_rsqrt(f); }
#define OffsetByteToFloat(a)    ((float)(a) * 1.0f/127.5f - 1.0f)
#define FloatToOffsetByte(a)    (byte)((a) * 127.5f + 128.0f)
#include "mips.inc"

typedef void (*loader_t)(const char *, byte **, int *, int *);
static struct { const char *ext; loader_t load; } loaders[] = {
	{ ".png", R_LoadPNG }, { ".tga", R_LoadTGA }, { ".jpg", R_LoadJPG }, { ".bmp", R_LoadBMP }, { ".pcx", R_LoadPCX } };

static unsigned crc(const void *p, long n) { return (unsigned)crc32(0, p, (unsigned)n); }
static FILE *out(const char *dir, const char *name) {
	char p[2048]; FILE *f; snprintf(p, sizeof p, "%s/%s", dir, name); f = fopen(p, "wb");
	if (!f) { perror(p); exit(1); }
	return f;
}
static unsigned srcCrc(const char *name) { void *b = NULL; long n = FS_ReadFile(name, &b); unsigned c = b ? crc(b, n) : 0; if (b) FS_FreeFile(b); return c; }

static int byName(const void *a, const void *b) { return strcmp(*(char **)a, *(char **)b); }
/* The order files come off a disk isn't defined, so lists that may hold some are sorted. */
static void joined(FILE *f, char **l, int n) {
	int i; unsigned c = 0;
	qsort(l, n, sizeof *l, byName);
	for (i = 0; i < n; i++) c = crc32(crc32(c, (void *)l[i], strlen(l[i])), (void *)"\n", 1);
	fprintf(f, "%d|%08x\n", n, c);
}
static void list(FILE *f, const char *path, const char *ext, int size) {
	char *buf = calloc(1, size + 1); int n = FS_GetFileList(path, ext, buf, size), i, at = 0; char *l[4096];
	if (!*path) {
		for (i = 0; i < n; i++) { l[i] = buf + at; at += strlen(buf + at) + 1; }
		fprintf(f, "root|%s|", ext); joined(f, l, n);
	} else {
		for (i = 0; i < n; i++) at += strlen(buf + at) + 1;
		fprintf(f, "list|%s|%s|%d|%d|%d|%08x\n", path, ext, size, n, at, crc(buf, at));
	}
	free(buf);
}
static void filtered(FILE *f, char *filter) {
	int n; char **l = FS_ListFilteredFiles("", "", filter, &n, qfalse, qfalse);
	fprintf(f, "filter|%s|", filter); joined(f, l, n);
}
static void paks(FILE *f, const char *stage) {
	fprintf(f, "stage|%s\n", stage);
	fprintf(f, "names|%s\n", FS_LoadedPakNames());
	fprintf(f, "sums|%s\n", FS_LoadedPakChecksums());
	fprintf(f, "pure|%s\n", FS_LoadedPakPureChecksums());
	fprintf(f, "refs|%s\n", FS_ReferencedPakPureChecksums());
	fprintf(f, "refnames|%s\n", FS_ReferencedPakNames());
	fprintf(f, "refsums|%s\n", FS_ReferencedPakChecksums());
}
static void seeks(FILE *f, const char *name) {
	static const int ops[][2] = { {100,FS_SEEK_SET}, {50,FS_SEEK_CUR}, {-20,FS_SEEK_CUR}, {-10,FS_SEEK_END}, {-99999999,FS_SEEK_CUR},
		{0,FS_SEEK_END}, {-5,FS_SEEK_SET}, {99999999,FS_SEEK_SET}, {7,FS_SEEK_SET}, {5,FS_SEEK_END} };
	fileHandle_t h; int i, r, n; byte b[8]; long len = FS_FOpenFileRead(name, &h, qtrue);
	fprintf(f, "open|%s|%ld\n", name, len);
	for (i = 0; i < ARRAY_LEN(ops); i++) {
		int at;
		r = FS_Seek(h, ops[i][0], ops[i][1]); at = FS_FTell(h); n = FS_Read(b, 8, h);
		fprintf(f, "seek|%d|%d|%d|%d|%d|%08x\n", ops[i][0], ops[i][1], r, at, n, crc(b, n > 0 ? n : 0));
	}
	FS_FCloseFile(h);
}

void fs_gamedirvar_clean(void) { Cvar_Get("fs_game", "", 0)->modified = qfalse; }
static char *files[32768]; static int numFiles;
/* Every name in the archives, or below a folder, found through the shell because FS_ListFiles limits the depth. */
static void everyName(const char *cmd) {
	FILE *p = popen(cmd, "r"); char line[1024]; int i;
	while (fgets(line, sizeof line, p)) {
		line[strcspn(line, "\n")] = 0;
		if (!*line || line[strlen(line) - 1] == '/') continue;
		Q_strlwr(line);
		files[numFiles++] = strdup(line);
	}
	pclose(p);
	qsort(files, numFiles, sizeof *files, byName);
	for (i = 1, p = NULL; i < numFiles; i++) if (!strcmp(files[i], files[i - 1])) { memmove(files + i, files + i + 1, (numFiles - i - 1) * sizeof *files); numFiles--; i--; }
}

/* The search path, listings and checksums over a real game. */
static void fileSystem(const char *dir) {
	static const char *dirs[] = { "models/players", "models/players/sarge", "sound", "scripts", "maps", "textures", "textures/evil8_wall", "vm", "nothere", "SOUND/weap", "music/", "" };
	static const char *exts[] = { "", "/", ".skin", ".jpg", ".wav", ".shader", ".bsp", ".qvm", ".pk3" };
	FILE *f = out(dir, "fs.txt"); int i, k; char sums[4096]; char *names[4096]; int n; unsigned c; char cmd[2048], folder[256] = "", part[256];
	paks(f, "start");
	for (i = 0; i < ARRAY_LEN(dirs); i++) for (k = 0; k < ARRAY_LEN(exts); k++) list(f, dirs[i], exts[k], 65536);
	list(f, "models/players", ".skin", 1024); list(f, "models/players", ".skin", 100);
	filtered(f, "*maps/*.bsp"); filtered(f, "*pak*"); filtered(f, "*"); filtered(f, "sound/*/?a*.ogg"); filtered(f, "*[0-3].aas"); filtered(f, "/*");
	seeks(f, "maps/oa_dm1.bsp"); seeks(f, "vm/cgame.qvm");
	srcCrc("vm/cgame.qvm"); srcCrc("vm/ui.qvm");
	FS_Restart(12345);
	srcCrc("vm/cgame.qvm"); srcCrc("vm/ui.qvm"); srcCrc("maps/oa_dm1.bsp");
	paks(f, "feed 12345");
	/* a pure server with two archives of its own order */
	Com_sprintf(sums, sizeof sums, "%s", FS_LoadedPakChecksums());
	{ char *t[16]; int nt = 0; for (char *p = strtok(sums, " "); p; p = strtok(NULL, " ")) t[nt++] = p; Com_sprintf(cmd, sizeof cmd, "%s %s", t[nt - 1], t[1]); }
	FS_PureServerSetLoadedPaks(cmd, ""); paks(f, "pure list");
	fprintf(f, "crc|%08x\n", srcCrc("vm/cgame.qvm")); list(f, "maps", ".bsp", 65536);
	fs_gamedirvar_clean();
	FS_ConditionalRestart(12345, qfalse); paks(f, "pure order"); fprintf(f, "crc|%08x\n", srcCrc("vm/cgame.qvm"));
	FS_ConditionalRestart(777, qfalse); paks(f, "pure restart");
	FS_PureServerSetLoadedPaks("", ""); paks(f, "pure off");
	Cvar_Set("fs_game", "missionpack"); FS_Restart(0); srcCrc("vm/ui.qvm"); paks(f, "missionpack"); list(f, "vm", ".qvm", 65536); list(f, "", ".pk3", 65536);
	{ char m[4096]; n = FS_GetModList(m, sizeof m); fprintf(f, "mods|%d\n", n); }
	fclose(f);

	/* one line for each folder: files, and the checksum of their names, lengths and checksums */
	Cvar_Set("fs_game", ""); FS_Restart(0);
	f = out(dir, "files.txt");
	snprintf(cmd, sizeof cmd, "for p in '%s'/%s/*.pk3; do unzip -Z1 \"$p\"; done", basePath, com_basegame->string);
	everyName(cmd);
	for (i = 0, n = 0, c = 0; i <= numFiles; i++) {
		char *s; void *b; long len; char line[1200];
		part[0] = 0;
		if (i < numFiles) { Q_strncpyz(part, files[i], sizeof part); s = strrchr(part, '/'); if (s) *s = 0; else part[0] = 0; }
		if (i == numFiles || (n && strcmp(part, folder))) { fprintf(f, "%s|%d|%08x\n", folder, n, c); n = 0; c = 0; }
		if (i == numFiles) break;
		strcpy(folder, part);
		len = FS_ReadFile(files[i], &b);
		snprintf(line, sizeof line, "%s|%ld|%08x\n", files[i], len, b ? crc(b, len) : 0);
		if (b) FS_FreeFile(b);
		c = crc32(c, (void *)line, strlen(line)); n++;
	}
	fclose(f);
	(void)names;
}

static void media(const char *dir, const char *tag, const char *cmd, qboolean pngOnly) {
	FILE *f; char p[256]; int i, k, w, h; byte *pic;
	everyName(cmd);
	snprintf(p, sizeof p, "images_%s.txt", tag); f = out(dir, p);
	for (i = 0; i < numFiles; i++) for (k = 0; k < ARRAY_LEN(loaders); k++) if (COM_CompareExtension(files[i], loaders[k].ext)) {
		pic = NULL; w = h = 0;
		if (setjmp(trap)) { fprintf(f, "%s|%08x|error\n", files[i], srcCrc(files[i])); continue; }
		loaders[k].load(files[i], &pic, &w, &h);
		if (pic) fprintf(f, "%s|%08x|%d|%d|%08x\n", files[i], srcCrc(files[i]), w, h, crc(pic, (long)w * h * 4));
		else fprintf(f, "%s|%08x|none\n", files[i], srcCrc(files[i]));
		if (pic) free(pic);
	}
	fclose(f);
	snprintf(p, sizeof p, "sounds_%s.txt", tag); f = out(dir, p);
	for (i = 0; i < numFiles; i++) if (COM_CompareExtension(files[i], ".wav") || COM_CompareExtension(files[i], ".ogg") || COM_CompareExtension(files[i], ".opus")) {
		snd_info_t info; void *d; memset(&info, 0, sizeof info);
		d = (COM_CompareExtension(files[i], ".wav") ? S_WAV_CodecLoad : COM_CompareExtension(files[i], ".ogg") ? S_OGG_CodecLoad : S_OggOpus_CodecLoad)(files[i], &info);
		if (d) fprintf(f, "%s|%08x|%d|%d|%d|%d|%d|%08x\n", files[i], srcCrc(files[i]), info.rate, info.width, info.channels, info.samples, info.size, crc(d, info.size));
		else fprintf(f, "%s|%08x|none\n", files[i], srcCrc(files[i]));
	}
	fclose(f);
}

int main(int argc, char **argv) {
	FILE *f; const char *out_ = argv[4]; int i, k, w, h;
	Q_strncpyz(basePath, argv[2], sizeof basePath); Q_strncpyz(homePath, argv[3], sizeof homePath);
	com_basegame = Cvar_Get("com_basegame", argv[5], 0); com_journal = Cvar_Get("journal", "0", 0);
	com_protocol = Cvar_Get("com_protocol", "71", 0); com_legacyprotocol = Cvar_Get("com_legacyprotocol", "68", 0);
	com_standalone = Cvar_Get("com_standalone", "1", 0);
	ri.FS_ReadFile = FS_ReadFile; ri.FS_FreeFile = FS_FreeFile; ri.Printf = quiet; ri.Error = Com_Error;
	ri.Malloc = Z_Malloc; ri.Free = Z_Free; ri.Hunk_AllocateTempMemory = Hunk_AllocateTempMemory; ri.Hunk_FreeTempMemory = Hunk_FreeTempMemory;
	if (setjmp(trap)) { fprintf(stderr, "oracle: %s\n", lastError); return 1; }

	FS_InitFilesystem();
	if (!strcmp(argv[1], "files")) { fileSystem(out_); return 0; }
	media(out_, argv[1], argv[6], qfalse);
	if (argc < 8) return 0;

	/* Fixed pseudo-random pictures of awkward sizes, so the result doesn't depend on the game data. */
	f = out(out_, "mips.txt");
	{
		static const int sizes[][2] = { {256,256}, {222,99}, {64,16}, {1,32}, {128,66}, {33,1}, {3,5} };
		for (i = 0; i < ARRAY_LEN(sizes); i++) {
			unsigned seed = 1; int sw, sh, m; byte *a, *b;
			w = sizes[i][0]; h = sizes[i][1];
			a = malloc(w * h * 4);
			for (k = 0; k < w * h * 4; k++) { seed = seed * 1664525u + 1013904223u; a[k] = seed >> 24; }
			for (sw = 1; sw < w; sw <<= 1); for (sh = 1; sh < h; sh <<= 1);
			b = malloc(sw * sh * 4); ResampleTexture(a, w, h, b, sw, sh);
			fprintf(f, "resample|%d|%d|%d|%d|%08x\n", w, h, sw, sh, crc(b, sw * sh * 4));
			for (m = 0; m < 2; m++) {
				byte *c = malloc(sw * sh * 4); int x = sw, y = sh; memcpy(c, b, sw * sh * 4);
				while (x > 1 || y > 1) {
					if (m && (x == 1 || y == 1)) break; /* the C writes nothing sensible for thin normal maps */
					if (m) R_MipMapNormalHeight(c, c, x, y, qfalse); else R_MipMapsRGB(c, x, y);
					x = MAX(1, x >> 1); y = MAX(1, y >> 1);
					fprintf(f, "%s|%d|%d|%d|%d|%08x\n", m ? "normal" : "rgb", sw, sh, x, y, crc(c, x * y * 4));
				}
				free(c);
			}
			free(a); free(b);
		}
	}
	fclose(f);
	return 0;
}

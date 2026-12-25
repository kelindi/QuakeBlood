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
int Com_FilterPath(char *f, char *n, int c) { return 0; }

char **Sys_ListFiles(const char *dir, const char *ext, char *filter, int *n, qboolean subs) {
	DIR *d = opendir(dir); struct dirent *e; char **list = calloc(4096, sizeof *list); int k = 0; struct stat st; char p[2048];
	*n = 0;
	if (!d) return NULL;
	if (!ext) ext = "";
	if (ext[0] == '/' && !ext[1]) { ext = ""; subs = qtrue; }
	while ((e = readdir(d))) {
		snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
		if (stat(p, &st) || !!subs != !!S_ISDIR(st.st_mode)) continue;
		if (*ext && !COM_CompareExtension(e->d_name, ext)) continue;
		list[k++] = strdup(e->d_name);
	}
	closedir(d); *n = k;
	return k ? list : NULL;
}
void Sys_FreeFileList(char **l) {}
snd_stream_t *S_CodecUtilOpen(const char *f, snd_codec_t *c) { return NULL; }
void S_CodecUtilClose(snd_stream_t **s) {}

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

static void list(FILE *f, const char *path, const char *ext, int size) {
	char *buf = calloc(1, size + 1); int n = FS_GetFileList(path, ext, buf, size), i, at = 0;
	for (i = 0; i < n; i++) at += strlen(buf + at) + 1;
	fprintf(f, "list|%s|%s|%d|%d|%d|%08x\n", path, ext, size, n, at, crc(buf, at));
	free(buf);
}
static void paks(FILE *f, int feed) {
	fprintf(f, "names|%d|%s\n", feed, FS_LoadedPakNames());
	fprintf(f, "sums|%d|%s\n", feed, FS_LoadedPakChecksums());
	fprintf(f, "pure|%d|%s\n", feed, FS_LoadedPakPureChecksums());
	fprintf(f, "refs|%d|%s\n", feed, FS_ReferencedPakPureChecksums());
	fprintf(f, "refnames|%d|%s\n", feed, FS_ReferencedPakNames());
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

int main(int argc, char **argv) {
	FILE *f; char *names = malloc(1 << 20); const char *out_ = argv[3]; char **files; int n, i, k, w, h; byte *pic;
	static const char *dirs[] = { "models/players", "models/players/heavy", "sound", "scripts", "maps", "textures", "textures/onrail", "vm", "nothere", "SOUND/weap", "" };
	static const char *exts[] = { "", "/", ".skin", ".png", ".wav", ".shader", ".bsp", ".qvm" };
	static const char *mips[] = { "icons/iconw_plasma.png" };

	Q_strncpyz(basePath, argv[1], sizeof basePath); Q_strncpyz(homePath, argv[2], sizeof homePath);
	com_basegame = Cvar_Get("com_basegame", "eliminate", 0); com_journal = Cvar_Get("journal", "0", 0);
	com_protocol = Cvar_Get("com_protocol", "71", 0); com_legacyprotocol = Cvar_Get("com_legacyprotocol", "68", 0);
	com_standalone = Cvar_Get("com_standalone", "1", 0);
	ri.FS_ReadFile = FS_ReadFile; ri.FS_FreeFile = FS_FreeFile; ri.Printf = quiet; ri.Error = Com_Error;
	ri.Malloc = Z_Malloc; ri.Free = Z_Free; ri.Hunk_AllocateTempMemory = Hunk_AllocateTempMemory; ri.Hunk_FreeTempMemory = Hunk_FreeTempMemory;
	if (setjmp(trap)) { fprintf(stderr, "oracle: %s\n", lastError); return 1; }

	FS_InitFilesystem();
	if (!strcmp(argv[4], "names")) {
	f = out(out_, "fs.txt");
	paks(f, 0);
	for (i = 0; i < ARRAY_LEN(dirs); i++) for (k = 0; k < ARRAY_LEN(exts); k++) list(f, dirs[i], exts[k], 65536);
	list(f, "models/players", ".skin", 1024); list(f, "models/players", ".skin", 100);
	seeks(f, "maps/onrail.bsp");
	srcCrc("vm/cgame.qvm"); srcCrc("vm/ui.qvm");
	FS_Restart(12345);
	srcCrc("vm/cgame.qvm"); srcCrc("vm/ui.qvm"); srcCrc("maps/onrail.bsp");
	paks(f, 12345);
	fclose(f);
	return 0;
	}

	f = out(out_, "files.txt");
	files = calloc(8192, sizeof *files); n = 0;
	{
		/* every name in the archives, found through the shell because FS_ListFiles limits the depth */
		FILE *p; char cmd[2048], line[1024];
		snprintf(cmd, sizeof cmd, "unzip -Z1 '%s/eliminate/data.pk3'; unzip -Z1 '%s/eliminate/code.pk3'", basePath, basePath);
		p = popen(cmd, "r");
		while (fgets(line, sizeof line, p)) { line[strcspn(line, "\n")] = 0; if (line[strlen(line) - 1] != '/') files[n++] = strdup(line); }
		pclose(p);
	}
	for (i = 0; i < n; i++) { void *b; long len = FS_ReadFile(files[i], &b); fprintf(f, "%s|%ld|%08x\n", files[i], len, b ? crc(b, len) : 0); if (b) FS_FreeFile(b); }
	fclose(f);

	f = out(out_, "images.txt");
	for (i = 0; i < n; i++) for (k = 0; k < ARRAY_LEN(loaders); k++) if (COM_CompareExtension(files[i], loaders[k].ext)) {
		pic = NULL; w = h = 0;
		if (setjmp(trap)) { fprintf(f, "%s|%08x|error\n", files[i], srcCrc(files[i])); continue; }
		loaders[k].load(files[i], &pic, &w, &h);
		if (pic) fprintf(f, "%s|%08x|%d|%d|%08x\n", files[i], srcCrc(files[i]), w, h, crc(pic, (long)w * h * 4));
		else fprintf(f, "%s|%08x|none\n", files[i], srcCrc(files[i]));
		if (pic) free(pic);
	}
	fclose(f);

	f = out(out_, "sounds.txt");
	for (i = 0; i < n; i++) if (COM_CompareExtension(files[i], ".wav")) {
		snd_info_t info; void *d; memset(&info, 0, sizeof info);
		d = S_WAV_CodecLoad(files[i], &info);
		if (d) fprintf(f, "%s|%08x|%d|%d|%d|%d|%d|%08x\n", files[i], srcCrc(files[i]), info.rate, info.width, info.channels, info.samples, info.size, crc(d, info.size));
		else fprintf(f, "%s|%08x|none\n", files[i], srcCrc(files[i]));
	}
	fclose(f);

	/* The one JPEG with reduced colour resolution, where jpeg-9f and libjpeg-turbo round differently. */
	f = out(out_, "bullet_mrk.rgba");
	R_LoadJPG("models/weapons2/magrail/bullet_mrk.jpg", &pic, &w, &h);
	fwrite(pic, 4, w * h, f);
	fclose(f);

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

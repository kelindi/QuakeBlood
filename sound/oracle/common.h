// Shared by the two reference programs: engine stubs, a WAV reader and the scenario parser.
// A scenario is a text file of commands (see README.md); both the C programs and
// sound/scenario_tests.blood run it and must print the same thing.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "client.h"
#include "snd_codec.h"
#include "snd_local.h"

static const char *game_dir;
static int now_ms;
clientStatic_t cls;
clientConnection_t clc;
cvar_t *cl_aviFrameRate;
cvar_t *s_volume, *s_musicVolume, *s_muted, *s_doppler;

#define MAX_CVARS 64
static cvar_t cvars[MAX_CVARS];
static int num_cvars;
cvar_t *Cvar_Get(const char *name, const char *value, int flags) {
	for (int i = 0; i < num_cvars; i++) if (!strcmp(cvars[i].name, name)) return &cvars[i];
	cvar_t *c = &cvars[num_cvars++];
	c->name = strdup(name); c->string = strdup(value);
	c->value = atof(value); c->integer = atoi(value); c->modified = qtrue;
	return c;
}
void Cvar_Set(const char *name, const char *value) {
	cvar_t *c = Cvar_Get(name, value, 0);
	if (strcmp(c->string, value)) c->modified = qtrue;
	c->string = strdup(value); c->value = atof(value); c->integer = atoi(value);
}
int Cvar_VariableIntegerValue(const char *name) { return 0; }
// Console output counts from the end of init on; lines start with "p ".
static int started;
void QDECL Com_Printf(const char *f, ...) {
	static char line[4096]; static int n;
	if (!started || !strncmp(f, "%p", 2)) return;	// an address
	va_list a; va_start(a, f); n += vsnprintf(line + n, sizeof line - n, f, a); va_end(a);
	for (char *e; (e = strchr(line, '\n')); ) {
		*e = 0; printf("p %s\n", line);
		n -= e + 1 - line; memmove(line, e + 1, n + 1);
	}
}
int snd_mode;	// soundCompressionMethod to use where S_LoadSound could; build.sh patches it in
void QDECL Com_DPrintf(const char *f, ...) {}
void QDECL Com_Error(int code, const char *f, ...) {
	va_list a; va_start(a, f); vfprintf(stderr, f, a); va_end(a); fputc('\n', stderr); exit(1);
}
int Com_Milliseconds(void) { return now_ms; }
int Sys_Milliseconds(void) { return now_ms; }
void Cmd_RemoveCommand(const char *n) {}
static int recording;
qboolean CL_VideoRecording(void) { return recording; }
void CL_WriteAVIAudioFrame(const byte *b, int n) {}
// zeroed, so that reads past the end of a sound are repeatable
void *Hunk_AllocateTempMemory(int n) { return calloc(1, n + 64); }
void Hunk_FreeTempMemory(void *p) { free(p); }

typedef struct { char name[64]; snd_info_t info; byte *data; } file_t;
static file_t files[512];
static int num_files;

static unsigned lcg;
static int rnd(void) { lcg = lcg * 1103515245u + 12345u; return (lcg >> 16) & 255; }

static file_t *file_find(const char *name) {
	for (int i = 0; i < num_files; i++) if (!strcmp(files[i].name, name)) return &files[i];
	char path[1024]; snprintf(path, sizeof path, "%s/%s", game_dir, name);
	FILE *f = fopen(path, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
	byte *d = malloc(n); fread(d, 1, n, f); fclose(f);
	file_t *o = &files[num_files++];
	strcpy(o->name, name);
	for (long p = 12; p + 8 <= n; ) {
		int size = *(int *)(d + p + 4);
		if (!memcmp(d + p, "fmt ", 4)) {
			o->info.channels = *(short *)(d + p + 10);
			o->info.rate = *(int *)(d + p + 12);
			o->info.width = *(short *)(d + p + 22) / 8;
		} else if (!memcmp(d + p, "data", 4)) {
			if (size > n - p - 8) size = n - p - 8;
			o->data = d + p + 8;
			o->info.samples = size / (o->info.width * o->info.channels);
			o->info.size = o->info.samples * o->info.width * o->info.channels;
			break;
		}
		p += 8 + size + (size & 1);
	}
	return o;
}
static void file_synth(const char *name, int rate, int width, int channels, int frames, int seed) {
	file_t *o = &files[num_files++];
	strcpy(o->name, name);
	o->info.rate = rate; o->info.width = width; o->info.channels = channels;
	o->info.samples = frames; o->info.size = frames * width * channels;
	o->data = malloc(o->info.size + 1);
	lcg = seed;
	for (int i = 0; i < o->info.size; i++) o->data[i] = rnd();
}

// The codec layer (snd_codec.c) over those files.
void *S_CodecLoad(const char *name, snd_info_t *info) {
	file_t *f = file_find(name);
	if (!f) return NULL;
	*info = f->info; info->dataofs = 0;
	byte *d = calloc(1, f->info.size + 64);
	// what follows the samples is chance in the engine; make it silence
	if (f->info.width == 1) memset(d, 128, f->info.size + 64);
	memcpy(d, f->data, f->info.size);
	return d;
}
snd_stream_t *S_CodecOpenStream(const char *name) {
	file_t *f = file_find(name);
	if (!f) return NULL;
	snd_stream_t *s = calloc(1, sizeof *s);
	s->info = f->info; s->ptr = f->data; s->pos = 0;
	return s;
}
void S_CodecCloseStream(snd_stream_t *s) { free(s); }
int S_CodecReadStream(snd_stream_t *s, int bytes, void *out) {
	int left = s->info.size - s->pos;
	if (bytes > left) bytes = left;
	memcpy(out, (byte *)s->ptr + s->pos, bytes);
	s->pos += bytes;
	return bytes;
}

static unsigned fnv(unsigned h, const void *p, int n) {
	const byte *b = p;
	while (n--) h = (h ^ *b++) * 16777619u;
	return h;
}
#define FNV0 2166136261u

static char *word(void) { char *w = strtok(NULL, " \n"); return w ? w : ""; }
static int num(void) { return atoi(word()); }
static float flt(void) {
	char *w = word();
	if (*w == 'x') { unsigned u = strtoul(w + 1, NULL, 16); float f; memcpy(&f, &u, 4); return f; }
	return atof(w);
}
static void vec(vec3_t v) { v[0] = flt(); v[1] = flt(); v[2] = flt(); }
static const char *opt(void) { char *w = word(); return strcmp(w, "-") ? w : ""; }

static soundInterface_t si;
static void special(const char *cmd);	// init, update and dump
static struct { char name[64]; sfxHandle_t h; } seen[1024];
static int num_seen;
static sfxHandle_t reg(const char *name) {
	sfxHandle_t h = si.RegisterSound(name, qtrue);
	int i = 0;
	while (i < num_seen && strcmp(seen[i].name, name)) i++;
	if (i == num_seen) { strcpy(seen[num_seen++].name, name); seen[i].h = h; }
	return h;
}
static sfxHandle_t handle(const char *name) {
	for (int i = 0; i < num_seen; i++) if (!strcmp(seen[i].name, name)) return seen[i].h;
	return 0;
}

int main(int argc, char **argv) {
	static char line[4096];
	game_dir = argv[1];
	s_volume = Cvar_Get("s_volume", "0.8", 0);
	s_musicVolume = Cvar_Get("s_musicvolume", "0.25", 0);
	s_muted = Cvar_Get("s_muted", "0", 0);
	s_doppler = Cvar_Get("s_doppler", "1", 0);
	cl_aviFrameRate = Cvar_Get("cl_aviFrameRate", "25", 0);
	while (fgets(line, sizeof line, stdin)) {
		char *c = strtok(line, " \n");
		if (!c || *c == '#') continue;
		if (!strcmp(c, "synth")) {
			char n[64]; strcpy(n, word());
			int r = num(), w = num(), ch = num(), fr = num(), seed = num();
			file_synth(n, r, w, ch, fr, seed);
		} else if (!strcmp(c, "reg")) { char *n = word(); printf("reg %s %d\n", n, reg(n) != 0); }
		else if (!strcmp(c, "time")) now_ms = num();
		else if (!strcmp(c, "cvar")) { char n[64]; strcpy(n, word()); Cvar_Set(n, word()); }
		else if (!strcmp(c, "megs")) Cvar_Set("com_soundMegs", word());
		else if (!strcmp(c, "compress")) { char *w = word(); snd_mode = *w == 'a' ? 1 : *w == 'w' ? 2 : 3; }
		else if (!strcmp(c, "again")) { int e = num(), ch = num(); si.StartSound(NULL, e, ch, handle(word())); }
		else if (!strcmp(c, "badhandle")) {
			vec3_t z = { 0, 0, 0 };
			si.StartSound(NULL, 5, 0, 9999); si.StartLocalSound(-1, 0);
			si.AddLoopingSound(5, z, z, 9999); si.AddRealLoopingSound(5, z, z, 9999);
		} else if (!strcmp(c, "list")) si.SoundList();
		else if (!strcmp(c, "info")) si.SoundInfo();
		else if (!strcmp(c, "video")) { char *w = word(); recording = atof(w) > 0; Cvar_Set("cl_aviFrameRate", w); }
		else if (!strcmp(c, "ent")) { int e = num(); vec3_t v; vec(v); si.UpdateEntityPosition(e, v); }
		else if (!strcmp(c, "listen")) {
			int e = num(); vec3_t v, a[3]; vec(v); vec(a[0]); vec(a[1]); vec(a[2]);
			si.Respatialize(e, v, a, 0);
		} else if (!strcmp(c, "start")) { int e = num(), ch = num(); si.StartSound(NULL, e, ch, reg(word())); }
		else if (!strcmp(c, "startat")) { int e = num(), ch = num(); int h = reg(word()); vec3_t v; vec(v); si.StartSound(v, e, ch, h); }
		else if (!strcmp(c, "local")) { int ch = num(); si.StartLocalSound(reg(word()), ch); }
		else if (!strcmp(c, "loop") || !strcmp(c, "real")) {
			int real = *c == 'r', e = num(), h = reg(word()); vec3_t o, v; vec(o); vec(v);
			(real ? si.AddRealLoopingSound : si.AddLoopingSound)(e, o, v, h);
		} else if (!strcmp(c, "stoploop")) si.StopLoopingSound(num());
		else if (!strcmp(c, "clear")) si.ClearLoopingSounds(num());
		else if (!strcmp(c, "music")) { const char *a = opt(); si.StartBackgroundTrack(a, opt()); }
		else if (!strcmp(c, "stopmusic")) si.StopBackgroundTrack();
		else if (!strcmp(c, "stopall")) si.StopAllSounds();
		else if (!strcmp(c, "clearbuf")) si.ClearSoundBuffer();
		else if (!strcmp(c, "disable")) si.DisableSounds();
		else if (!strcmp(c, "begin")) si.BeginRegistration();
		else if (!strcmp(c, "raw")) {
			int st = num(), n = num(), r = num(), w = num(), ch = num(); float v = flt(); int e = num();
			static byte d[1 << 18]; lcg = num();
			for (int i = 0; i < n * w * ch; i++) d[i] = rnd();
			si.RawSamples(st, n, r, w, ch, d, v, e);
		} else special(c);
	}
	return 0;
}

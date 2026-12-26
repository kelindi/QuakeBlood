// Runs a scenario through the real snd_openal.c on top of a small OpenAL that behaves like the one
// the browser build uses: Emscripten's libopenal.js feeding Web Audio nodes. Sources are advanced
// and mixed here in double precision, straight from the Web Audio specification:
//   mono buffers go through a PannerNode (equalpower, inverse distance), stereo ones do not;
//   sample rates are converted by linear interpolation; the destination clips.
#include "common.h"
#include "snd_openal.c"
#include <math.h>

typedef struct { short *data; int frames, channels, rate, used; } buf_t;
typedef struct {
	int used, state, looping, relative, nq, processed, q[64];
	float gain, pitch, ref, rolloff, pos[3], vel[3];
	double offset;		// frames into q[processed]
} source_t;
static buf_t bufs[8192];
static source_t srcs[256];
static float lpos[3], lfwd[3] = { 0, 0, -1 }, lup[3] = { 0, 1, 0 };
static double doppler_factor = 1, sound_speed = 343.3;
static int out_rate, painted;

ALenum alGetError(void) { return AL_NO_ERROR; }
const ALchar *alGetString(ALenum p) {
	static char mixer[64];
	sprintf(mixer, "built-in mixer, %d Hz", out_rate);
	return p == AL_VENDOR ? "quake-blood" : p == AL_VERSION ? "1.1" : p == AL_RENDERER ? mixer : "";
}
const ALCchar *alcGetString(ALCdevice *d, ALCenum p) { return ""; }
ALCboolean alcIsExtensionPresent(ALCdevice *d, const ALCchar *n) { return 0; }
ALCdevice *alcOpenDevice(const ALCchar *n) { return (ALCdevice *)1; }
ALCcontext *alcCreateContext(ALCdevice *d, const ALCint *a) { return (ALCcontext *)1; }
ALCboolean alcMakeContextCurrent(ALCcontext *c) { return 1; }
void alcDestroyContext(ALCcontext *c) {}
ALCboolean alcCloseDevice(ALCdevice *d) { return 1; }
qboolean QAL_Init(const char *n) { return qtrue; }
void QAL_Shutdown(void) {}
void alDistanceModel(ALenum m) {}
void alDopplerFactor(ALfloat v) { doppler_factor = v; }
void alSpeedOfSound(ALfloat v) { sound_speed = v; }
static float listener_gain = 1;
void alListenerf(ALenum p, ALfloat v) { if (p == AL_GAIN) listener_gain = v; }
void alListenerfv(ALenum p, const ALfloat *v) {
	if (p == AL_POSITION) memcpy(lpos, v, 12);
	if (p == AL_ORIENTATION) { memcpy(lfwd, v, 12); memcpy(lup, v + 3, 12); }
}
void alGenBuffers(ALsizei n, ALuint *o) {
	for (int k = 0; k < n; k++) for (int i = 1; i < 8192; i++) if (!bufs[i].used) { bufs[i].used = 1; o[k] = i; break; }
}
void alDeleteBuffers(ALsizei n, const ALuint *o) { while (n--) { free(bufs[o[n]].data); memset(&bufs[o[n]], 0, sizeof(buf_t)); } }
void alBufferData(ALuint b, ALenum f, const ALvoid *d, ALsizei size, ALsizei rate) {
	buf_t *o = &bufs[b];
	int width = f == AL_FORMAT_MONO8 || f == AL_FORMAT_STEREO8 ? 1 : 2;
	o->channels = f == AL_FORMAT_MONO8 || f == AL_FORMAT_MONO16 ? 1 : 2;
	o->rate = rate; o->frames = size / width / o->channels;
	free(o->data); o->data = malloc(size * 2 + 2);
	for (int i = 0; i < size / width; i++) o->data[i] = width == 2 ? ((short *)d)[i] : (((byte *)d)[i] - 128) * 256;
}
void alGenSources(ALsizei n, ALuint *o) {
	for (int i = 1; i < 256; i++) if (!srcs[i].used) { srcs[i].used = 1; srcs[i].state = AL_INITIAL; srcs[i].pitch = srcs[i].gain = srcs[i].ref = srcs[i].rolloff = 1; *o = i; return; }
}
void alDeleteSources(ALsizei n, const ALuint *o) { srcs[*o].used = 0; }
void alSourcef(ALuint s, ALenum p, ALfloat v) {
	source_t *o = &srcs[s];
	if (p == AL_GAIN) o->gain = v;
	if (p == AL_REFERENCE_DISTANCE) o->ref = v;
	if (p == AL_ROLLOFF_FACTOR) o->rolloff = v;
	if (p == AL_SEC_OFFSET) o->offset = v * (double)bufs[o->q[0]].rate;
}
void alSourcefv(ALuint s, ALenum p, const ALfloat *v) { memcpy(p == AL_POSITION ? srcs[s].pos : srcs[s].vel, v, 12); }
void alSource3f(ALuint s, ALenum p, ALfloat x, ALfloat y, ALfloat z) {
	float v[3] = { x, y, z };
	if (p != AL_DIRECTION) alSourcefv(s, p, v);
}
void alSourcei(ALuint s, ALenum p, ALint v) {
	source_t *o = &srcs[s];
	if (p == AL_LOOPING) o->looping = v;
	if (p == AL_SOURCE_RELATIVE) o->relative = v;
	if (p == AL_SAMPLE_OFFSET) o->offset = v;
	if (p == AL_BUFFER && o->state != AL_PLAYING) { o->nq = v != 0; o->q[0] = v; o->processed = 0; o->offset = 0; }
}
void alSourcePlay(ALuint s) {
	source_t *o = &srcs[s];
	if (o->state == AL_PLAYING || o->state == AL_STOPPED) { o->processed = 0; o->offset = 0; }
	o->state = AL_PLAYING;
}
void alSourceStop(ALuint s) {
	source_t *o = &srcs[s];
	if (o->state != AL_INITIAL) { o->state = AL_STOPPED; o->processed = o->nq; o->offset = 0; }
}
void alSourceQueueBuffers(ALuint s, ALsizei n, const ALuint *b) { for (int i = 0; i < n; i++) srcs[s].q[srcs[s].nq++] = b[i]; }
void alSourceUnqueueBuffers(ALuint s, ALsizei n, ALuint *b) {
	source_t *o = &srcs[s];
	*b = o->q[0]; memmove(o->q, o->q + 1, sizeof o->q - sizeof o->q[0]); o->nq--; o->processed--;
}
void alGetSourcef(ALuint s, ALenum p, ALfloat *v) { *v = srcs[s].offset / bufs[srcs[s].q[0]].rate; }
void alGetSourcei(ALuint s, ALenum p, ALint *v) {
	source_t *o = &srcs[s];
	if (p == AL_BUFFERS_QUEUED) *v = o->nq;
	if (p == AL_BUFFERS_PROCESSED) *v = o->looping ? 0 : o->processed;
	if (p == AL_SOURCE_STATE) *v = o->state;
	if (p == AL_SOURCE_RELATIVE) *v = o->relative;
	if (p == AL_SAMPLE_OFFSET) *v = o->offset;
}

static double dot(const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross(const double *a, const double *b, double *o) {
	o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
}
static double unit(double *v) { double n = sqrt(dot(v, v)); if (n) for (int i = 0; i < 3; i++) v[i] /= n; return n; }

// Web Audio 1.1, "Azimuth and Elevation" and "Panner equalpower"
static void pan(source_t *s, double *l, double *r) {
	double p[3], f[3], u[3], right[3], up[3], g;
	for (int i = 0; i < 3; i++) { p[i] = s->relative ? 0 : (double)s->pos[i] - lpos[i]; f[i] = lfwd[i]; u[i] = lup[i]; }
	double d = unit(p), az = 0;
	if (d > 0) {
		cross(f, u, right); unit(right); unit(f); cross(right, f, up);
		double k = dot(p, up);
		for (int i = 0; i < 3; i++) p[i] -= up[i] * k;
		unit(p);
		az = 180 * acos(fmax(-1, fmin(1, dot(p, right)))) / M_PI;
		if (dot(p, f) < 0) az = 360 - az;
		az = az >= 0 && az <= 270 ? 90 - az : 450 - az;
	}
	if (az < -90) az = -180 - az; else if (az > 90) az = 180 - az;
	double x = (az + 90) / 180;
	g = s->ref / (s->ref + s->rolloff * (fmax(d, s->ref) - s->ref));
	*l = g * cos(x * M_PI / 2); *r = g * sin(x * M_PI / 2);
}
// libopenal.js updateSourceSpace; the listener never moves as far as OpenAL knows
static double doppler(source_t *s) {
	double sl[3], v[3];
	for (int i = 0; i < 3; i++) { sl[i] = lpos[i] - (s->relative ? lpos[i] : s->pos[i]); v[i] = s->vel[i]; }
	double n = sqrt(dot(sl, sl));
	if (n == 0 || (v[0] == 0 && v[1] == 0 && v[2] == 0)) return 1;
	double vss = dot(sl, v) / n;
	vss = fmin(vss, sound_speed / doppler_factor);
	return sound_speed / (sound_speed - doppler_factor * vss);
}

#define ROUNDING 1e-6	// a buffer this close to its end has ended
static double out[1 << 16][2];
static void mix(int n) {
	memset(out, 0, sizeof out);
	for (int k = 1; k < 256; k++) {
		source_t *s = &srcs[k];
		if (!s->used || s->state != AL_PLAYING) continue;
		double l = 1, r = 1;
		buf_t *panned = NULL;
		double dop = doppler(s);
		for (int i = 0; i < n; i++) {
			buf_t *b = NULL;
			while (s->processed < s->nq) {
				b = &bufs[s->q[s->processed]];
				if (s->offset < b->frames - ROUNDING) break;
				s->offset = fmax(0, s->offset - b->frames);
				if (s->looping) break;
				s->processed++;
				b = NULL;
			}
			if (!b) { s->state = AL_STOPPED; s->offset = 0; break; }
			if (b != panned) { l = r = 1; if (b->channels == 1) pan(s, &l, &r); panned = b; }
			int at = s->offset, c = b->channels;
			double frac = s->offset - at;
			short *p = b->data + at * c, *q = p + c;
			if (at + 1 == b->frames) q = s->looping ? b->data : s->processed + 1 < s->nq ? bufs[s->q[s->processed + 1]].data : p;
			out[i][0] += (p[0] + (q[0] - p[0]) * frac) / 32768 * s->gain * l;
			out[i][1] += (p[c - 1] + (q[c - 1] - p[c - 1]) * frac) / 32768 * s->gain * r;
			s->offset += (double)b->rate / out_rate * dop;
		}
		// a buffer that has just run out counts as played
		while (s->state == AL_PLAYING && !s->looping && s->processed < s->nq && s->offset >= bufs[s->q[s->processed]].frames - ROUNDING) {
			s->offset = fmax(0, s->offset - bufs[s->q[s->processed++]].frames);
			if (s->processed == s->nq) { s->state = AL_STOPPED; s->offset = 0; }
		}
		if (s->looping && s->nq) s->offset = fmod(s->offset, bufs[s->q[0]].frames);
	}
	for (int i = 0; i < n; i++) for (int c = 0; c < 2; c++) out[i][c] = fmax(-1, fmin(1, out[i][c] * listener_gain));
}

static unsigned bits(float f) { unsigned u; if (f == 0) f = 0; memcpy(&u, &f, 4); return u; }
static void state(FILE *o, int offsets) {
	for (int i = 0; i < srcCount; i++) {
		src_t *c = &srcList[i];
		source_t *s = &srcs[c->alSource];
		if (!c->isActive) continue;
		int stream = c->isStream || c->isLocked;
		fprintf(o, "a %d %s %d %d %d %d %d %08x %d %d", i, stream ? "*stream" : knownSfx[c->sfx].filename, c->priority,
			c->entity, c->channel, c->isPlaying, s->state == AL_PLAYING, bits(s->gain), s->relative, s->looping);
		if (!s->relative) for (int k = 0; k < 3; k++) fprintf(o, " %08x %08x", bits(s->pos[k]), bits(s->vel[k]));
		if (offsets && !stream) fprintf(o, " @ %.4f", s->offset);
		fputc('\n', o);
	}
}
static void special(const char *c) {
	if (!strcmp(c, "init")) {
		out_rate = num();
		S_AL_Init(&si); si.BeginRegistration(); started = 1;
	} else if (!strcmp(c, "frame")) ;
	else if (!strcmp(c, "gain")) alListenerf(AL_GAIN, flt());	// S_AL_MasterGain
	else if (!strcmp(c, "update")) {
		int to = num(); to += num();
		si.Update();
		// console changes are seen once
		int n = to > painted ? to - painted : 0;
		mix(n); painted += n;
		char *b; size_t z; FILE *m = open_memstream(&b, &z);
		state(m, 0); fclose(m);
		double l = 0, r = 0;
		for (int i = 0; i < n; i++) { l += fabs(out[i][0]); r += fabs(out[i][1]); }
		printf("u %d %08x @ %.5f %.5f", painted, fnv(FNV0, b, z), n ? l / n : 0, n ? r / n : 0);
		for (int i = 0; i < 6; i++) printf(" %.6f", n ? out[(n - 1) * i / 5][i & 1] : 0);
		printf("\n");
		free(b);
	} else if (!strcmp(c, "dump")) state(stdout, 1);
	else { fprintf(stderr, "bad command %s\n", c); exit(1); }
}

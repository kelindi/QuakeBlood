// Runs a scenario through the real snd_dma.c, snd_mix.c and snd_mem.c.
#include "common.h"

static byte dma_buffer[1 << 20];
static int played, mix_start, mixed;

qboolean SNDDMA_Init(void) { dma.buffer = dma_buffer; return qtrue; }
int SNDDMA_GetDMAPos(void) { return played % dma.fullsamples * dma.channels; }
void SNDDMA_Shutdown(void) {}
void SNDDMA_BeginPainting(void) { mix_start = s_paintedtime; }
void SNDDMA_Submit(void) { mixed = 1; }

static void state(FILE *o) {
	for (int i = 0; i < MAX_CHANNELS; i++) {
		channel_t *c = &s_channels[i];
		if (c->thesfx) fprintf(o, "c %d %s %d %d %d %d %d\n", i, c->thesfx->soundName, c->entnum, c->entchannel, c->startSample, c->leftvol, c->rightvol);
	}
	for (int i = 0; i < numLoopChannels; i++) {
		channel_t *c = &loop_channels[i];
		fprintf(o, "l %d %s %d %d %d\n", i, c->thesfx->soundName, c->leftvol, c->rightvol, c->doppler);
	}
}

static void special(const char *c) {
	if (!strcmp(c, "init")) {
		dma.speed = num(); dma.submission_chunk = num(); dma.fullsamples = num(); dma.isfloat = num();
		dma.samplebits = dma.isfloat ? 32 : 16;
		dma.channels = 2; dma.samples = dma.fullsamples * 2;
		cls.framecount = 1;
		S_Base_Init(&si); si.BeginRegistration(); started = 1;
	} else if (!strcmp(c, "frame")) cls.framecount++;
	else if (!strcmp(c, "update")) {
		played = num(); mixed = 0;
		si.Update();
		if (!mixed || mix_start == s_paintedtime) { printf("u none\n"); return; }
		unsigned h = FNV0;
		int width = dma.samplebits / 8 * 2, peak = 0;
		for (int t = mix_start; t < s_paintedtime; t++) {
			byte *p = dma_buffer + t % dma.fullsamples * width;
			h = fnv(h, p, width);
			if (!dma.isfloat && abs(((short *)p)[0]) > peak) peak = abs(((short *)p)[0]);
		}
		char *b; size_t n; FILE *m = open_memstream(&b, &n);
		state(m); fclose(m);
		printf("u %d %d %08x %d s %08x\n", mix_start, s_paintedtime, h, peak, fnv(FNV0, b, n));
		free(b);
	} else if (!strcmp(c, "dump")) state(stdout);
	else { fprintf(stderr, "bad command %s\n", c); exit(1); }
}

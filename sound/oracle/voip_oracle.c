// Runs a voice chat scenario through ioquake3's own code: one client, number 3, and a server with
// eight. build.sh copies the functions and blocks out of cl_main.c, cl_parse.c, cl_input.c, cl_cgame.c,
// cl_scrn.c, sv_client.c, sv_snapshot.c and common.c into voip_parts.h; messages go through msg.c.
#define USE_VOIP
#include "../server/server.h"
#include "client.h"
#include <ctype.h>
#include <stdarg.h>

clientStatic_t cls; clientConnection_t clc; clientActive_t cl; serverStatic_t svs; server_t sv; vm_t *cgvm;
cvar_t *cl_voipSend, *cl_voipSendTarget, *cl_voipGainDuringCapture, *cl_voipCaptureMult, *cl_voipUseVAD, *cl_voipVADThreshold,
	*cl_voipShowMeter, *cl_voip, *cl_rate, *sv_voip, *sv_maxclients, *cl_shownet;

static cvar_t vars[32];
static int nvars;
cvar_t *Cvar_Get(const char *name, const char *value, int flags) {
	for (int i = 0; i < nvars; i++) if (!Q_stricmp(vars[i].name, name)) return &vars[i];
	cvar_t *c = &vars[nvars++];
	c->name = strdup(name); c->string = strdup(value); c->value = atof(value); c->integer = atoi(value); c->modified = qtrue;
	return c;
}
void Cvar_Set(const char *name, const char *value) {
	cvar_t *c = Cvar_Get(name, value, 0);
	if (!strcmp(c->string, value)) return;
	c->string = strdup(value); c->value = atof(value); c->integer = atoi(value); c->modified = qtrue;
}
float Cvar_VariableValue(const char *name) { return Cvar_Get(name, "0", 0)->value; }
void QDECL Com_Printf(const char *f, ...) { va_list a; va_start(a, f); fputs("p ", stdout); vprintf(f, a); va_end(a); }
void QDECL Com_DPrintf(const char *f, ...) {}
void QDECL Com_Error(int code, const char *f, ...) { va_list a; va_start(a, f); vfprintf(stderr, f, a); va_end(a); exit(1); }
void *Z_MallocDebug(int n, char *l, char *f, int li) { return calloc(1, n); }
void Z_Free(void *p) { free(p); }

static char *args[8];
static int nargs;
int Cmd_Argc(void) { return nargs; }
char *Cmd_Argv(int i) { return i < nargs ? args[i] : ""; }
void Cmd_AddCommand(const char *n, xcommand_t f) {}
void Cmd_RemoveCommand(const char *n) {}
static char reliable[1024];	// printed when the command is done
void CL_AddReliableCommand(const char *s, qboolean d) { sprintf(reliable + strlen(reliable), "reliable %s\n", s); }
static int attacker = -1, crosshair = -1;
intptr_t QDECL VM_Call(vm_t *v, int n, ...) { return n == CG_LAST_ATTACKER ? attacker : crosshair; }

// the microphone
static short mic[1 << 20];
static int nmic, capturing;
static float gain = 1;
static unsigned lcg;
void S_MasterGain(float g) { gain = g; }
void S_StartCapture(void) { capturing = 1; nmic = 0; }
void S_StopCapture(void) { capturing = 0; }
int S_AvailableCaptureSamples(void) { return nmic; }
void S_Capture(int n, byte *d) { memcpy(d, mic, n * 2); nmic -= n; memmove(mic, mic + n, nmic * 2); }
void S_RawSamples(int stream, int n, int rate, int width, int ch, const byte *d, float vol, int ent) { printf("raw %d %d %f %d\n", stream, n, vol, ent); }

static unsigned fnv(unsigned h, const void *p, int n) { const byte *b = p; while (n--) h = (h ^ *b++) * 16777619u; return h; }
#define FNV0 2166136261u

// A codec that shows what went through it. An encoder numbers its packets since the last reset.
struct OpusEncoder { int n; };
struct OpusDecoder { int client; };
static OpusEncoder enc;
static OpusDecoder dec[MAX_CLIENTS];
OpusEncoder *opus_encoder_create(int r, int c, int a, int *e) { *e = 0; enc.n = 0; return &enc; }
OpusDecoder *opus_decoder_create(int r, int c, int *e) { static int n; *e = 0; dec[n % MAX_CLIENTS].client = n % MAX_CLIENTS; return &dec[n++ % MAX_CLIENTS]; }
void opus_encoder_destroy(OpusEncoder *e) {}
void opus_decoder_destroy(OpusDecoder *e) {}
int opus_encoder_ctl(OpusEncoder *e, int r, ...) { e->n = 0; return 0; }
int opus_decoder_ctl(OpusDecoder *d, int r, ...) { printf("reset %d\n", d->client); return 0; }
int opus_encode(OpusEncoder *e, const short *pcm, int n, unsigned char *out, int max) {
	unsigned h = fnv(FNV0, pcm, n * 2);
	int size = 30 + h % 200;
	for (int i = 0; i < size; i++) out[i] = (h >> (i % 4 * 8)) + i + e->n;
	e->n++;
	return size;
}
int opus_decode(OpusDecoder *d, const unsigned char *data, int len, short *pcm, int max, int fec) {
	if (!data) { printf("lost %d\n", d->client); return max < 2880 ? max : 2880; }
	printf("decode %d %d %08x\n", d->client, len, fnv(FNV0, data, len));
	return 960;
}
void SCR_DrawStringExt(int x, int y, float size, const char *s, float *c, qboolean f, qboolean n) { printf("meter %d %d %s\n", x, y, s); }
void CL_WriteDemoMessage(msg_t *m, int h) { printf("demo %d %08x\n", m->cursize, fnv(FNV0, m->data, m->cursize)); }

#include "voip_parts.h"

static void show(void) {
	printf("c %d %d %s %.6f %d %d %d %d %d %d %.2f %d ", cl_voipSend->integer, cl_voip->integer, Cvar_Get("cl_voipProtocol", "opus", 0)->string,
		clc.voipPower, clc.voipOutgoingDataSize, clc.voipOutgoingDataFrames, clc.voipOutgoingSequence, clc.voipOutgoingGeneration, nmic, capturing, gain, clc.voipFlags);
	for (int i = 0; i < 8; i++) printf("%02x", clc.voipTargets[i]);
	printf("\n");
}
static void queues(void) { printf("q"); for (int i = 0; i < 8; i++) printf(" %d", svs.clients[i].queuedVoipPackets); printf("\n"); }

int main(void) {
	static char line[1024];
	static byte data[1 << 17];	// cleared, as the last byte of a message can be a leftover
	msg_t m;
	svs.clients = calloc(8, sizeof(client_t));
	sv_maxclients = Cvar_Get("sv_maxclients", "8", 0); sv_voip = Cvar_Get("sv_voip", "1", 0); cl_shownet = Cvar_Get("cl_shownet", "0", 0);
	cl_voipSend = Cvar_Get("cl_voipSend", "0", 0); cl_voipSendTarget = Cvar_Get("cl_voipSendTarget", "spatial", 0);
	cl_voipGainDuringCapture = Cvar_Get("cl_voipGainDuringCapture", "0.2", 0); cl_voipCaptureMult = Cvar_Get("cl_voipCaptureMult", "2.0", 0);
	cl_voipUseVAD = Cvar_Get("cl_voipUseVAD", "0", 0); cl_voipVADThreshold = Cvar_Get("cl_voipVADThreshold", "0.25", 0);
	cl_voipShowMeter = Cvar_Get("cl_voipShowMeter", "1", 0); cl_voip = Cvar_Get("cl_voip", "1", 0); cl_rate = Cvar_Get("rate", "25000", 0);
	Cvar_Get("cl_voipProtocol", "opus", 0);
	clc.clientNum = 3;
	while (fgets(line, sizeof line, stdin)) {
		nargs = 0;
		for (char *w = strtok(line, " \n"); w; w = strtok(NULL, " \n")) args[nargs++] = w;
		if (!nargs) continue;
		const char *c = args[0];
		int a = atoi(Cmd_Argv(1)), b = atoi(Cmd_Argv(2));
		if (!strcmp(c, "set")) { char v[256] = ""; for (int i = 2; i < nargs; i++) { if (i > 2) strcat(v, " "); strcat(v, args[i]); } Cvar_Set(args[1], v); }
		else if (!strcmp(c, "state")) { clc.state = a ? CA_ACTIVE : CA_CONNECTED; clc.voipEnabled = b; clc.demoplaying = atoi(Cmd_Argv(3)); }
		else if (!strcmp(c, "asks")) { attacker = a; crosshair = b; }
		else if (!strcmp(c, "start")) { start_voip(); show(); }
		else if (!strcmp(c, "disconnect")) { stop_voip(); show(); }
		else if (!strcmp(c, "wipe")) { memset(&clc, 0, sizeof clc); clc.clientNum = 3; show(); }
		else if (!strcmp(c, "mic")) {
			lcg = atoi(Cmd_Argv(3));
			// as sound's own buffer: the oldest go when there are more than 11520
			if (capturing) {
				for (int i = 0; i < a; i++) { lcg = lcg * 1103515245u + 12345u; mic[nmic++] = (int)((lcg >> 16) & 0xffff) % (2 * b + 1) - b; }
				if (nmic > 11520) { memmove(mic, mic + nmic - 11520, 11520 * 2); nmic = 11520; }
			}
		} else if (!strcmp(c, "capture")) { CL_CaptureVoip(); show(); }
		else if (!strcmp(c, "meter")) SCR_DrawVoipMeter();
		else if (!strcmp(c, "voip")) CL_Voip_f();
		else if (!strcmp(c, "write")) {
			memset(data, 0, sizeof data); MSG_Init(&m, data, sizeof data); MSG_Bitstream(&m);
			clc.demorecording = a;
			write_voip(&m);
			printf("w %d %08x\n", m.cursize, fnv(FNV0, m.data, m.cursize));
			show();
			if (m.cursize) { MSG_BeginReading(&m); if (MSG_ReadByte(&m) == clc_voipOpus) SV_UserVoip(&svs.clients[3], &m, qfalse); }
			queues();
		} else if (!strcmp(c, "talk")) {	// sender generation sequence frames size flags targets cut
			memset(data, 0, sizeof data); MSG_Init(&m, data, sizeof data); MSG_Bitstream(&m);
			int size = atoi(Cmd_Argv(5));
			MSG_WriteByte(&m, b); MSG_WriteLong(&m, atoi(Cmd_Argv(3))); MSG_WriteByte(&m, atoi(Cmd_Argv(4)));
			MSG_WriteByte(&m, atoi(Cmd_Argv(7))); for (int i = 0; i < 7; i++) MSG_WriteByte(&m, 0);
			MSG_WriteByte(&m, atoi(Cmd_Argv(6)) & 3); MSG_WriteShort(&m, size);
			for (int i = 0; i < size; i++) MSG_WriteByte(&m, i * 7 + b);
			MSG_BeginReading(&m); SV_UserVoip(&svs.clients[a], &m, atoi(Cmd_Argv(6)) > 3); queues();
		} else if (!strcmp(c, "join")) { client_t *o = &svs.clients[a]; memset(o, 0, sizeof *o); o->state = CS_ACTIVE; o->hasVoip = b; }
		else if (!strcmp(c, "load")) svs.clients[a].downloadName[0] = b;
		else if (!strcmp(c, "server")) { args[1] = args[2]; args[2] = args[3]; nargs--; SV_Voip_f(&svs.clients[a]); }
		else if (!strcmp(c, "snap")) {
			memset(data, 0, sizeof data); MSG_Init(&m, data, b); MSG_Bitstream(&m);
			SV_WriteVoipToClient(&svs.clients[a], &m);
			printf("s %d %08x\n", m.cursize, fnv(FNV0, m.data, m.cursize));
			queues();
			int size = m.cursize;
			MSG_BeginReading(&m);
			if (a == 3) while (m.readcount < size && MSG_ReadByte(&m) == svc_voipOpus) CL_ParseVoip(&m, !clc.voipEnabled);
		} else { fprintf(stderr, "bad command %s\n", c); return 1; }
		fputs(reliable, stdout); *reliable = 0;
	}
	return 0;
}

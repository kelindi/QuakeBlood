/* Runs the unmodified C server against a script, on a made-up clock and without sockets, and
 * prints a line of hashes for every second of the match.
 *   oracle SCRIPT BASEPATH HOMEPATH [CLOCK]      with a line for every frame, entity and packet from CLOCK on
 * match_tests.blood does the same with the Blood server and must get the same lines.
 * Console text goes to stderr. */
#include "../server/server.h"
#include "../qcommon/vm_local.h"
#include "../sys/sys_local.h"

typedef unsigned long long u64;
static int clock_ms = 1000, full, full_from;
static char *base_path, *home_path;

/* ---- what sys_main.c and the host provide ---- */
int Sys_Milliseconds(void) { return clock_ms; }
static u64 seed = 1;
static unsigned bits(void) {
	seed ^= seed >> 12; seed ^= seed << 25; seed ^= seed >> 27;
	return (unsigned)((seed * 0x2545F4914F6CDD1Dull) >> 32);
}
int oracle_rand(void) { return bits() & 0x7fffffff; }
void oracle_srand(unsigned s) {}
static u64 bot_seed;
int oracle_bot_rand(void) { bot_seed = 6364136223846793005ull * bot_seed + 1; return bot_seed >> 33; }
time_t oracle_time(time_t *t) { if (t) *t = 0; return 0; }
qboolean Sys_RandomBytes(byte *s, int len) {
	static int first = 1; unsigned v;
	if (first) { first = 0; memset(s, 1, len); return qtrue; }
	v = bits(); memcpy(s, &v, len); return qtrue;
}
void Sys_Print(const char *m) { fputs(m, stderr); }
Q_NO_RETURN void Sys_Error(const char *f, ...) { va_list a; va_start(a, f); printf("fatal "); vprintf(f, a); printf("\n"); exit(3); }
Q_NO_RETURN void Sys_Quit(void) { printf("quit\n"); exit(0); }
void Sys_Init(void) { Cvar_Set("arch", "oracle"); Cvar_Get("username", "", CVAR_ROM); }
char *Sys_ConsoleInput(void) { return NULL; }
void Sys_InitPIDFile(const char *d) {}
void Sys_RemovePIDFile(const char *d) {}
cpuFeatures_t Sys_GetProcessorFeatures(void) { return 0; }
char *Sys_DefaultInstallPath(void) { return base_path; }
char *Sys_DefaultAppPath(void) { return base_path; }
char *Sys_HomeConfigPath(void) { return home_path; }
char *Sys_HomeDataPath(void) { return home_path; }
char *Sys_HomeStatePath(void) { return home_path; }
char *Sys_DefaultHomeConfigPath(void) { return home_path; }
char *Sys_DefaultHomeDataPath(void) { return home_path; }
char *Sys_DefaultHomeStatePath(void) { return home_path; }
qboolean Sys_MigrateToXDG(void) { return qfalse; }
void Sys_SetBinaryPath(const char *p) {}
char *Sys_BinaryPath(void) { return base_path; }
char *Sys_ParseProtocolUri(const char *u) { return NULL; }
qboolean Sys_OpenFolderInFileManager(const char *p, qboolean c) { return qfalse; }
void Sys_UnloadDll(void *h) {}
void *Sys_LoadGameDll(const char *n, vmMainProc *e, intptr_t (*c)(intptr_t, ...)) { return NULL; }
char *Sys_SteamPath(void) { return ""; }
char *Sys_GogPath(void) { return ""; }
char *Sys_MicrosoftStorePath(void) { return ""; }
void Sys_AnsiColorPrint(const char *m) { Sys_Print(m); }
void Sys_Sleep(int m) {}
unsigned int CON_LogRead(char *out, unsigned int size) { return 0; }
void Sys_SigHandler(int s) { exit(4); }

/* ---- hashes ---- */
static u64 hash(u64 h, const void *data, int len) {
	const byte *p = data; unsigned w; int i;
	for (i = 0; i + 4 <= len; i += 4) { memcpy(&w, p + i, 4); h = (h ^ w) * 1099511628211ull; }
	for (; i < len; i++) h = (h ^ p[i]) * 1099511628211ull;
	return h;
}
#define START 14695981039346656037ull

/* The second player's packets take the way of the internet, but never leave: they wait here. */
typedef struct { int length; byte data[MAX_MSGLEN]; } wire_t;
typedef struct { int first, count; wire_t packets[256]; } queue_t;
static queue_t to_server, to_second;
static netadr_t server_adr, second_adr;
static int keep_packet(int length, const void *data, netadr_t to) {
	queue_t *q = NET_CompareAdr(to, server_adr) ? &to_server : NET_CompareAdr(to, second_adr) ? &to_second : NULL;
	if (!q) return 0;
	if (q->count == 256 || length > MAX_MSGLEN) { printf("queue full\n"); exit(5); }
	wire_t *w = &q->packets[(q->first + q->count++) & 255];
	memcpy(w->data, data, length); w->length = length;
	return 1;
}
static int next_packet(queue_t *q, msg_t *m) {
	wire_t *w = &q->packets[q->first];
	if (!q->count) return 0;
	MSG_Clear(m); memcpy(m->data, w->data, w->length); m->cursize = w->length;
	q->first = (q->first + 1) & 255; q->count--; return 1;
}
static void deliver(void) {
	msg_t m; static byte data[MAX_MSGLEN];
	MSG_Init(&m, data, sizeof data);
	while (next_packet(&to_server, &m)) if (com_sv_running->integer) Com_RunAndTimeServerPacket(&second_adr, &m);
}

/* Packets for other machines. */
void oracle_send(int length, const void *data, netadr_t to) {
	int i; const byte *p = data;
	if (keep_packet(length, data, to)) return;
	printf("out %s ", NET_AdrToStringwPort(to));
	for (i = 0; i < length; i++) if (p[i] >= 32 && p[i] < 127 && p[i] != '%') putchar(p[i]); else printf("%%%02x", p[i]);
	printf("\n");
}

/* Com_Frame waits by calling this. */
void oracle_sleep(int wait, int needed) { clock_ms += wait > 0 ? wait : needed > 0 ? 1 : 0; }

/* ---- two clients, the first over loopback ---- */
typedef struct {
	int state;	/* 0 none, 1 waits for connectResponse, 2 connected, 3 has a gamestate */
	netchan_t chan;
	char info[1024];
	int challenge, server_id, feed, sequence, commands, snapshot, reliable, acked, frame, count;
	char serverCommands[64][MAX_STRING_CHARS], reliableCommands[64][MAX_STRING_CHARS];
	int legacy, voice[5], voices; netadr_t server;
	usercmd_t last;
	u64 wire, download;
	int downloaded;
} player_t;
static player_t players[2], *who = players;
#define cl (*who)
#define clc (*who)
#include "cl_net_chan.inc"

static void client_ask(void) {
	char line[MAX_INFO_STRING + 20];
	cl.state = 1;
	Com_sprintf(line, sizeof line, "connect \"%s\\protocol\\%d\\qport\\77\\challenge\\%d\"", cl.info, cl.legacy ? 68 : 71, cl.challenge);
	NET_OutOfBandData(NS_CLIENT, cl.server, (byte *)line, strlen(line));
}

static void client_connect(const char *info, int legacy) {
	u64 wire = cl.wire;
	memset(&cl, 0, sizeof cl);
	cl.wire = wire; cl.download = START;
	cl.legacy = legacy;
	Q_strncpyz(cl.info, info, sizeof cl.info);
	if (who == players) cl.server.type = NA_LOOPBACK;
	else { cl.server = server_adr; cl.state = 4; NET_OutOfBandPrint(NS_CLIENT, cl.server, "getchallenge 0 Quake3Arena"); return; }
	client_ask();
}

static void client_command(const char *s);
static void read_download(msg_t *m) {
	static byte data[MAX_MSGLEN]; int size, block = MSG_ReadShort(m);
	if (!block && (size = MSG_ReadLong(m)) < 0) { printf("download refused: %s\n", MSG_ReadString(m)); return; }
	size = MSG_ReadShort(m);
	MSG_ReadData(m, data, size);
	cl.download = hash(cl.download, data, size); cl.downloaded += size;
	client_command(va("nextdl %d", block));
	if (!size) { client_command("donedl"); printf("downloaded %d %llx\n", cl.downloaded, cl.download); }
}

/* What a real client says to a pure server. */
static void client_pure(void) {
	int cgame = 0, ui = 0, sum = sv.checksumFeed, n = 0; char paks[BIG_INFO_STRING], out[MAX_STRING_CHARS], *p;
	FS_FileIsInPAK("vm/cgame.qvm", &cgame); FS_FileIsInPAK("vm/ui.qvm", &ui);
	Q_strncpyz(paks, FS_LoadedPakPureChecksums(), sizeof paks);
	Com_sprintf(out, sizeof out, "cp %d %d %d @", cl.server_id, cgame, ui);
	for (p = strtok(paks, " "); p; p = strtok(NULL, " ")) { sum ^= atoi(p); n++; Q_strcat(out, sizeof out, va(" %s", p)); }
	Q_strcat(out, sizeof out, va(" %d", sum ^ n));
	printf("pure %s\n", out);
	client_command(out);
}

/* A message of nonsense after a proper header. */
static void client_noise(const char *s) {
	msg_t m; byte data[MAX_MSGLEN]; unsigned x = atoi(s); int n = atoi(strchr(s, ' ')), bits = atoi(strrchr(s, ' '));
	if (cl.state < 2) return;
	MSG_Init(&m, data, sizeof data); MSG_Bitstream(&m);
	MSG_WriteLong(&m, cl.server_id); MSG_WriteLong(&m, cl.sequence); MSG_WriteLong(&m, cl.commands);
	if (bits) MSG_WriteByte(&m, bits);
	while (n--) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; MSG_WriteByte(&m, x >> 24); }
	CL_Netchan_Transmit(&cl.chan, &m);
}

static void client_packet(msg_t *m) {
	cl.wire = hash(cl.wire, m->data, m->cursize);
	if (full && clock_ms >= full_from) printf("  packet %d %llx\n", m->cursize, cl.wire);
	if (full && clock_ms >= full_from && m->cursize < 2000) { int k; printf("  bytes"); for (k = 0; k < m->cursize; k++) printf(" %x", m->data[k]); printf("\n"); }
	if (*(int *)m->data == -1) {
		if (cl.state == 1 && !strncmp((char *)m->data + 4, "connectResponse", 15)) {
			Netchan_Setup(NS_CLIENT, &cl.chan, cl.server, 77, cl.challenge, cl.legacy);
			cl.state = 2;
		} else if (cl.state == 4 && !strncmp((char *)m->data + 4, "challengeResponse ", 18)) {
			cl.challenge = atoi((char *)m->data + 22);
			client_ask();
		} else if (full && clock_ms >= full_from) if (0) { int k; printf("  oob "); for (k = 4; k < m->cursize; k++) putchar(m->data[k] == 10 ? 32 : m->data[k]); printf("\n"); };
		return;
	}
	if (cl.state != 2 && cl.state != 3) return;
	if ((*(int *)m->data & 0x7fffffff) % 37 == 5) return;	/* lost on the way */
	if (!CL_Netchan_Process(&cl.chan, m)) return;
	cl.sequence = LittleLong(*(int *)m->data);
	cl.snapshot = 0;
	MSG_Bitstream(m);
	cl.acked = MSG_ReadLong(m);
	for (;;) {
		int c = MSG_ReadByte(m);
		if (c == svc_serverCommand) {
			int n = MSG_ReadLong(m); char *s = MSG_ReadString(m);
			if (cl.commands >= n) continue;
			cl.commands = n;
			Q_strncpyz(cl.serverCommands[n & 63], s, MAX_STRING_CHARS);
			if (!strncmp(s, "disconnect", 10)) cl.state = 0;
			continue;
		}
		if (c == svc_gamestate) {
			cl.commands = MSG_ReadLong(m);
			cl.server_id = sv.serverId; cl.feed = sv.checksumFeed;
			cl.state = 3;
		} else if (c == svc_snapshot) cl.snapshot = 1;
		else if (c == svc_download) read_download(m);
		break;
	}
}

static void client_command(const char *s) { cl.reliable++; Q_strncpyz(cl.reliableCommands[cl.reliable & 63], s, MAX_STRING_CHARS); }

static void client_move(usercmd_t *c, int time) {
	int n = cl.count++;
	memset(c, 0, sizeof *c);
	c->serverTime = time;
	c->angles[0] = ((n / 64 % 5 - 2) * 1500) & 65535;
	c->angles[1] = (n * 137) & 65535;
	c->buttons = (n / 30) % 2;
	c->weapon = 1 + n / 200 % 8;
	c->forwardmove = n / 40 % 3 != 2 ? 127 : -127;
	c->rightmove = (n / 25 % 3 - 1) * 127;
	c->upmove = n % 50 < 3 ? 127 : 0;
}

static void client_frame(void) {
	msg_t m; byte data[MAX_MSGLEN]; int i, key; usercmd_t c; netadr_t from;
	MSG_Init(&m, data, sizeof data);
	cl.frame++;
	if (who == players) while (NET_GetLoopPacket(NS_CLIENT, &from, &m)) client_packet(&m);
	else while (next_packet(&to_second, &m)) client_packet(&m);
	if (cl.state != 2 && cl.state != 3) return;
	MSG_Init(&m, data, sizeof data);
	MSG_Bitstream(&m);
	MSG_WriteLong(&m, cl.server_id);
	MSG_WriteLong(&m, cl.sequence);
	MSG_WriteLong(&m, cl.commands);
	for (i = cl.acked + 1; i <= cl.reliable; i++) {
		MSG_WriteByte(&m, clc_clientCommand); MSG_WriteLong(&m, i); MSG_WriteString(&m, cl.reliableCommands[i & 63]);
	}
	if (cl.state == 3 && cl.voice[1]) {	/* CL_WritePacket's part for speech */
		byte targets[(MAX_CLIENTS + 7) / 8]; unsigned x = cl.voice[0]; int n = cl.voice[1], to = cl.voice[2];
		memset(targets, 0, sizeof targets); if (to >= 0) targets[to / 8] |= 1 << (to % 8);
		MSG_WriteByte(&m, clc_voipOpus); MSG_WriteByte(&m, 1); MSG_WriteLong(&m, cl.voices); MSG_WriteByte(&m, 3);
		MSG_WriteData(&m, targets, sizeof targets); MSG_WriteByte(&m, cl.voice[3]); MSG_WriteShort(&m, n);
		while (n--) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; MSG_WriteByte(&m, x >> 24); }
		cl.voices += 3; cl.voice[1] = 0;
	}
	if (cl.state == 3) {
		MSG_WriteByte(&m, cl.snapshot && cl.frame % 40 ? clc_move : clc_moveNoDelta);
		MSG_WriteByte(&m, 2);
		key = cl.feed ^ cl.sequence ^ MSG_HashKey(cl.serverCommands[cl.commands & 63], 32);
		for (i = 0; i < 2; i++) {
			usercmd_t old = cl.last;
			if (i == 0) memset(&old, 0, sizeof old);
			client_move(&c, sv.time - 25 + i * 25);
			MSG_WriteDeltaUsercmdKey(&m, key, &old, &c);
			cl.last = c;
		}
	}
	CL_Netchan_Transmit(&cl.chan, &m);
}

void oracle_client_packet(netadr_t from, msg_t *m) { who = players; client_packet(m); }

static void write_handles(void);
/* QB_TRACE=CLOCK lists every call of the game at that moment, with its answer and the game's memory after it. */
intptr_t real_game_calls(intptr_t *args);
static u64 memory_hash(void);
intptr_t SV_GameSystemCalls(intptr_t *args) {
	static int at = -2; intptr_t r; int number = args[0], a[4], i;
	if (at == -2) at = getenv("QB_TRACE") ? atoi(getenv("QB_TRACE")) : -1;
	for (i = 0; i < 4; i++) a[i] = args[i + 1];
	r = real_game_calls(args);
	if (at == clock_ms) printf("  call %d %x %x %x %x = %x %llx\n", number, a[0], a[1], a[2], a[3], (int)r, memory_hash());
	if (at == clock_ms && getenv("QB_STACK") && atoi(getenv("QB_STACK")) == number)
		for (i = gvm->dataMask + 1 - 0x10000; i <= gvm->dataMask; i += 4) printf("  stack %x %x\n", i, *(int *)(gvm->dataBase + i));
	return r;
}
/* ---- the script ---- */
static char *script;

static void run_script(void) {
	while (script && *script) {
		char *end = strchr(script, '\n'), line[MAX_STRING_CHARS], *what, *rest;
		int len = end ? end - script : strlen(script);
		if (len == 0 || script[0] == '#') { script += len + (end != NULL); continue; }
		Q_strncpyz(line, script, len + 1);
		if (atoi(line) + 1000 > clock_ms) return;
		script += len + (end != NULL);
		what = strchr(line, ' ') + 1; rest = strchr(what, ' ');
		if (rest) *rest++ = 0; else rest = "";
		who = players;
		if (!strcmp(what, "second")) { who++; what = rest; rest = strchr(what, ' '); if (rest) *rest++ = 0; else rest = ""; }
		if (!strcmp(what, "console")) { char *b = Z_Malloc(strlen(rest) + 1); strcpy(b, rest); Com_QueueEvent(0, SE_CONSOLE, 0, 0, strlen(rest) + 1, b); }
		else if (!strcmp(what, "connect")) client_connect(rest, 0);
		else if (!strcmp(what, "connect68")) client_connect(rest, 1);
		else if (!strcmp(what, "voice")) sscanf(rest, "%d %d %d %d", &cl.voice[0], &cl.voice[1], &cl.voice[2], &cl.voice[3]);
		else if (!strcmp(what, "client")) client_command(rest);
		else if (!strcmp(what, "pure")) client_pure();
		else if (!strcmp(what, "noise")) client_noise(rest);
		else if (!strcmp(what, "udp")) {
			netadr_t from; msg_t m; byte data[MAX_MSGLEN];
			char *text = strchr(rest, ' '); *text++ = 0;
			NET_StringToAdr(rest, &from, NA_IP);
			MSG_Init(&m, data, sizeof data);
			*(int *)data = -1; strcpy((char *)data + 4, text); m.cursize = 4 + strlen(text);
			if (com_sv_running->integer) Com_RunAndTimeServerPacket(&from, &m);
		} else if (!strcmp(what, "end")) { printf("end\n"); write_handles(); fflush(stdout); exit(0); }
		else Com_Error(ERR_FATAL, "bad script line %s", what);
	}
}

/* The number of a console variable depends on how many the host has, so it is left out of the hash of
 * the game's memory. Their addresses go to HOMEPATH/handles.txt, for the other side to leave out too. */
static int handles[4096], num_handles;
void oracle_register(vmCvar_t *v, const char *name, const char *value, int flags) {
	int i, at = v ? (byte *)v - gvm->dataBase : -1;
	Cvar_Register(v, name, value, flags);
	for (i = 0; i < num_handles; i++) if (handles[i] == at) return;
	if (at >= 0 && at < gvm->dataMask + 1 - 0x10000) handles[num_handles++] = at;
}
static u64 memory_hash(void) {
	int i, size = gvm->dataMask + 1 - 0x10000; u64 h;
	byte *copy = malloc(size); memcpy(copy, gvm->dataBase, size);
	for (i = 0; i < num_handles; i++) memset(copy + handles[i], 0, 4);
	h = hash(START, copy, size); free(copy); return h;
}
static void write_handles(void) {
	char path[1024]; FILE *f; int i;
	snprintf(path, sizeof path, "%s/handles.txt", home_path);
	if (!(f = fopen(path, "w"))) return;
	for (i = 0; i < num_handles; i++) fprintf(f, "%d\n", handles[i]);
	fclose(f);
}

/* ---- reports ---- */
static u64 string_hash(void) {
	u64 h = START; int i;
	for (i = 0; i < MAX_CONFIGSTRINGS; i++) if (sv.configstrings[i]) h = hash(h ^ i, sv.configstrings[i], strlen(sv.configstrings[i]));
	return h;
}

static void report(void) {
	static int last_id, last_second = -1, last_ten;
	int i;
	if (!com_sv_running->integer || !gvm) return;
	if (sv.serverId != last_id) {
		u64 b = START; char text[4096]; const char *p = CM_EntityString();
		last_id = sv.serverId;
		for (i = 0; i < MAX_GENTITIES; i++) b = hash(b, &sv.svEntities[i].baseline, sizeof(entityState_t));
		printf("map %s id=%d strings=%llx baselines=%llx text=%llx\n", sv_mapname->string, sv.serverId, string_hash(), b, hash(START, p, strlen(p)));
		if (full && clock_ms >= full_from) for (i = 0; i < MAX_CONFIGSTRINGS; i++) if (sv.configstrings[i] && *sv.configstrings[i]) printf("  string %d %s\n", i, sv.configstrings[i]);
	}
	if (full && clock_ms >= full_from) {
		printf("  frame clock=%d mem=%llx bots=%llx rand=%llx\n", clock_ms, svs.time % 1000 == 0 ? memory_hash() : 0, bot_seed, seed);
		for (i = 0; i < sv.num_entities; i++) printf("  e %d %llx\n", i, hash(START, SV_GentityNum(i), sv.gentitySize));
		if (getenv("QB_DUMP") && atoi(getenv("QB_DUMP")) == clock_ms) {	/* CLOCK:ADDRESS:SIZE, or CLOCK:-ENTITY */
			int at = atoi(strchr(getenv("QB_DUMP"), ':') + 1), n = 0;
			if (at < 0) { at = (byte *)SV_GentityNum(-at) - gvm->dataBase; n = sv.gentitySize; } else n = atoi(strrchr(getenv("QB_DUMP"), ':') + 1);
			for (i = 0; i < n; i += 4) printf("  d %d %08x\n", at + i, *(int *)(gvm->dataBase + at + i));
		}
		for (i = 0; i < sv_maxclients->integer; i++) if (svs.clients[i].state) {
			playerState_t *p = SV_GameClientNum(i);
			printf("  c %d %d time=%d at=%08x,%08x,%08x %llx\n", i, svs.clients[i].state, p->commandTime, *(int *)&p->origin[0], *(int *)&p->origin[1], *(int *)&p->origin[2], hash(START, p, sv.gameClientSize));
		}
	}
	if (svs.time / 1000 != last_second) {
		u64 e, c;
		last_second = svs.time / 1000;
		e = hash(START, sv.gentities, sv.num_entities * sv.gentitySize);
		c = hash(START, sv.gameClients, sv_maxclients->integer * sv.gameClientSize);
		printf("t %d n=%d entities=%llx clients=%llx strings=%llx wire=%llx", svs.time, sv.num_entities, e, c, string_hash(), players[0].wire);
		if (players[1].wire) printf(" second=%llx", players[1].wire);
		printf("\n");
		if (last_second / 10 != last_ten) {
			last_ten = last_second / 10;
			printf("memory %llx\n", memory_hash());
		}
	}
}

int main(int argc, char **argv) {
	static char line[MAX_STRING_CHARS], text[65536]; char *end;
	FILE *f = fopen(argv[1], "r");
	base_path = argv[2]; home_path = argv[3]; full = argc > 4; full_from = argc > 4 ? atoi(argv[4]) : 0;
	text[fread(text, 1, sizeof text - 1, f)] = 0;
	/* the first line is the command line */
	end = strchr(text, '\n'); *end = 0; script = end + 1;
	Q_strncpyz(line, text, sizeof line);
	Com_Init(line);
	NET_Init();
	/* no sockets, but numeric addresses are understood */
	Cvar_Get("net_enabled", "1", 0)->integer = 3;
	NET_StringToAdr("198.51.100.1:27960", &server_adr, NA_IP); NET_StringToAdr("203.0.113.7:27005", &second_adr, NA_IP);
	for (;;) {
		run_script(); deliver(); Com_Frame(); deliver();
		for (who = players; who < players + 2; who++) client_frame();
		report();
	}
}

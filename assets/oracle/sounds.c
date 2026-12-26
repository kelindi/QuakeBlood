/* Makes Ogg Vorbis and Ogg Opus files of every kind, whole and damaged, and records what the engine's
 * own codecs read from them in pieces. Writes sounds.bin and sounds_made.txt; see tests.
 * A line is name|offset|length, or read|number|damage|rate|channels|samples|sum of the pieces.
 * lost|number|channels|way|sum: the packets of an Opus file as speech over a bad line.
 * voice|kind|samples|bytes|sum: speech as packets, each after its length. */
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <math.h>
#include "client.h"
#include "snd_codec.h"
#include <ogg/ogg.h>
#include <opus.h>
#include <opus_multistream.h>
#include "zlib.h"
#define FORCE_MODE 11002

/* ---- a file system of one file ---- */
static byte *data; static long dataLen, dataAt;
long FS_FOpenFileRead(const char *name, fileHandle_t *f, qboolean unique) { *f = 1; dataAt = 0; return dataLen; }
int FS_Read(void *b, int n, fileHandle_t f) { if (n > dataLen - dataAt) n = dataLen - dataAt; memcpy(b, data + dataAt, n); dataAt += n; return n; }
int FS_Seek(fileHandle_t f, long o, int origin) {
	long to = origin == FS_SEEK_SET ? o : origin == FS_SEEK_CUR ? dataAt + o : dataLen + o;
	if (to < 0 || to > dataLen) return -1;
	dataAt = to; return 0;
}
int FS_FTell(fileHandle_t f) { return dataAt; }
void FS_FCloseFile(fileHandle_t f) {}
void *Z_Malloc(int n) { return calloc(1, n ? n : 1); }
void Z_Free(void *p) { free(p); }
void *Hunk_AllocateTempMemory(int n) { return calloc(1, n ? n : 1); }
void Hunk_FreeTempMemory(void *p) { free(p); }
void QDECL Com_Printf(const char *f, ...) {}
void QDECL Com_DPrintf(const char *f, ...) {}
void QDECL Com_Error(int c, const char *f, ...) { _exit(3); }
void *S_WAV_CodecLoad(const char *f, snd_info_t *i) { return NULL; }
snd_codec_t wav_codec;

/* ---- helpers ---- */
static unsigned seed;
static unsigned rnd(void) { seed = seed * 1664525u + 1013904223u; return seed >> 24; }
static unsigned below(unsigned n) { unsigned v = rnd() << 16; v |= rnd() << 8; v |= rnd(); return v % n; }
static FILE *bin, *txt; static long binAt; static int files;

static void readAll(char *out, snd_codec_t *codec) {
	snd_stream_t *s = codec->open("x"); static byte b[4001]; unsigned sum = 0; int i, n;
	if (!s) { strcpy(out, "none"); return; }
	for (i = 0; i < 3000; i++) {
		byte l[4];
		n = codec->read(s, sizeof b, b);
		if (n <= 0 && i == 0) { strcpy(out, "none"); return; } /* the engine would stop here */
		l[0] = n; l[1] = n >> 8; l[2] = l[3] = 0;
		sum = crc32(sum, l, 4); sum = crc32(sum, b, n > 0 ? n : 0);
	}
	sprintf(out, "%d|%d|%d|%08x", s->info.rate, s->info.channels, s->info.samples, sum);
}
static void readApart(char *out, snd_codec_t *codec) {
	int p[2], status, n; pid_t child; fflush(NULL); pipe(p);
	if (!(child = fork())) { char line[200]; alarm(2); close(p[0]); readAll(line, codec); write(p[1], line, strlen(line)); _exit(0); }
	close(p[1]); n = read(p[0], out, 199); out[n > 0 ? n : 0] = 0; close(p[0]); waitpid(child, &status, 0);
	if (!WIFEXITED(status) || WEXITSTATUS(status)) strcpy(out, "crash");
}

/* Pages of a whole file, by their lengths. */
static int pages(const byte *d, long len, long *starts) {
	int n = 0, i; long at = 0;
	while (at < len) { long l = 27 + d[at + 26]; for (i = 0; i < d[at + 26]; i++) l += d[at + 27 + i]; starts[n++] = at; at += l; }
	starts[n] = at; return n;
}
static void fixSum(byte *d, long from, long to) {
	ogg_page og; og.header = d + from; og.header_len = 27 + d[from + 26]; og.body = og.header + og.header_len; og.body_len = to - from - og.header_len;
	ogg_page_checksum_set(&og);
}
static long damage(byte *d, long len, int kind) {
	static long starts[20000]; int n = pages(d, len, starts), p;
	if (kind == 0) return len;
	if (kind == 1) return below(len);
	if (kind == 2) { long a = below(len); d[a] ^= 1 << (rnd() & 7); return len; }
	p = below(n);
	if (kind == 3) { memmove(d + starts[p], d + starts[p + 1], len - starts[p + 1]); return len - (starts[p + 1] - starts[p]); }
	{ long head = starts[p] + 27 + d[starts[p] + 26], size = starts[p + 1] - head; if (size) { long a = head + below(size); d[a] = rnd(); fixSum(d, starts[p], starts[p + 1]); } }
	return len;
}
static byte *kept[200]; static long keptLen[200];
static void add(const char *name, snd_codec_t *codec, byte *d, long len, int kinds) {
	int k; char line[256];
	fwrite(d, 1, len, bin); fprintf(txt, "%s|%ld|%ld\n", name, binAt, len); binAt += len;
	for (k = 0; k < kinds; k++) {
		data = malloc(len); memcpy(data, d, len); seed = files * 100 + k; rnd(); rnd();
		dataLen = damage(data, len, k < 4 ? k : 4);
		readApart(line, codec); fprintf(txt, "read|%d|%d|%s\n", files, k, line); free(data);
	}
	kept[files] = malloc(len); memcpy(kept[files], d, len); keptLen[files] = len;
	files++;
}

/* ---- pages ---- */
static byte *out; static long outLen; static ogg_stream_state os; static ogg_int64_t packetNo;
static void begin(int serial) { ogg_stream_init(&os, serial); if (!out) out = malloc(1 << 22); outLen = 0; packetNo = 0; }
static void takePages(int flush) {
	ogg_page og;
	while (flush ? ogg_stream_flush(&os, &og) : ogg_stream_pageout(&os, &og)) {
		memcpy(out + outLen, og.header, og.header_len); outLen += og.header_len;
		memcpy(out + outLen, og.body, og.body_len); outLen += og.body_len;
	}
}
static void put(const void *p, int n, ogg_int64_t granule, int last) {
	ogg_packet op; op.packet = (byte *)p; op.bytes = n; op.b_o_s = packetNo == 0; op.e_o_s = last; op.granulepos = granule; op.packetno = packetNo++;
	ogg_stream_packetin(&os, &op);
}

/* ---- made up Vorbis streams ---- */
static oggpack_buffer o;
static void w(unsigned v, int bits) { oggpack_write(&o, v, bits); }
static int bitsFor(unsigned v) { int n = 0; while (v) { n++; v >>= 1; } return n; }
static int bookDim[64], bookEntries[64], bookValues[64], books;
static void book(int dim, int entries, int kind) {
	static int len[4096]; int used = 1, i, k, sparse = rnd() % 3 == 0 && entries > 4, want = sparse ? entries * 2 / 3 : entries, ordered = rnd() % 4 == 0 && !sparse;
	memset(len, 0, sizeof len); len[0] = entries == 1 ? 1 : 0;
	while (used < want) { do i = rnd() % 3 ? below(used) : used - 1; while (len[i] >= 24); len[used] = ++len[i]; used++; }
	if (sparse) for (i = entries - 1; i > 0; i--) { int j = below(i + 1), t = len[i]; len[i] = len[j]; len[j] = t; }
	if (ordered) for (i = 0; i < entries; i++) for (k = i + 1; k < entries; k++) if (len[k] < len[i]) { int t = len[i]; len[i] = len[k]; len[k] = t; }
	w(0x564342, 24); w(dim, 16); w(entries, 24); w(ordered, 1);
	if (ordered) {
		int l = len[0]; w(l - 1, 5);
		for (i = 0; i < entries; l++) { for (k = i; k < entries && len[k] == l; k++) ; w(k - i, bitsFor(entries - i)); i = k; }
	} else {
		w(sparse, 1);
		for (i = 0; i < entries; i++) { if (sparse) { w(len[i] > 0, 1); if (!len[i]) continue; } w(len[i] - 1, 5); }
	}
	w(kind, 4);
	if (kind) {
		int bits = 2 + rnd() % 6, count = entries * dim, e = 788 - 8 - rnd() % 5;
		if (kind == 1) { count = 1; for (;;) { long c = 1; for (i = 0; i < dim; i++) c *= count + 1; if (c > entries) break; count++; } }
		w(0x80000000u | (unsigned)e << 21 | 1 << (bits - 1), 32); w((unsigned)e << 21 | 1, 32); w(bits - 1, 4); w(rnd() % 4 == 0, 1);
		for (i = 0; i < count; i++) w(rnd() & ((1 << bits) - 1), bits);
	}
	bookDim[books] = dim; bookEntries[books] = entries; bookValues[books] = kind; books++;
}
static void makeVorbis(int k) {
	int ch, small, large, i, j, floors, residues, maps, modes, modeLong[8], rate; byte head[64]; ogg_int64_t granule; int last = -1, packets; char name[64];
	int coupled;
	seed = 5000 + k; rnd(); rnd();
	ch = 1 + (k % 3 == 2 ? rnd() % 6 : rnd() % 2); small = 6 + rnd() % 4; large = small + rnd() % 4; if (k == 1) { small = 6; large = 13; }
	rate = 8000 + below(40000); books = 0;
	begin(1000 + k);
	oggpack_writeinit(&o); w(1, 8); for (i = 0; i < 6; i++) w("vorbis"[i], 8);
	w(0, 32); w(ch, 8); w(rate, 32); w(0, 32); w(0, 32); w(0, 32); w(small, 4); w(large, 4); w(1, 1);
	put(oggpack_get_buffer(&o), oggpack_bytes(&o), 0, 0); takePages(1); oggpack_writeclear(&o);
	oggpack_writeinit(&o); w(3, 8); for (i = 0; i < 6; i++) w("vorbis"[i], 8);
	w(3, 32); w('a', 8); w('b', 8); w('c', 8); w(1, 32); w(3, 32); w('x', 8); w('=', 8); w('y', 8); w(1, 1);
	put(oggpack_get_buffer(&o), oggpack_bytes(&o), 0, 0); oggpack_writeclear(&o);
	oggpack_writeinit(&o); w(5, 8); for (i = 0; i < 6; i++) w("vorbis"[i], 8);
	w(11 - 1, 8);
	book(1 + rnd() % 3, 65 + rnd() % 60, 0);          /* 0: classes of residues */
	book(1, 1 + rnd() % 60, 0); book(1, 64 + rnd() % 64, 0); book(1, 1, 0); /* 1-3: floors */
	for (i = 4; i < 11; i++) { int dim = 1 + rnd() % (i == 10 ? 8 : 4); book(dim, i == 9 ? 1 : dim == 1 ? 5 + rnd() % 20 : 17 + below(240), 1 + (rnd() % 3 == 0)); }
	w(0, 6); w(0, 16);
	floors = 1 + rnd() % 3; w(floors - 1, 6);
	for (i = 0; i < floors; i++) {
		int zero = (k % 2 == 0 && i == 0); w(zero ? 0 : 1, 16);
		if (zero) {
			int n = 1 + rnd() % 3; w(1 + rnd() % 30, 8); w(rate, 16); w(20 + below(300), 16); w(1 + rnd() % 8, 6); w(20 + rnd() % 100, 8); w(n - 1, 4);
			for (j = 0; j < n; j++) w(4 + rnd() % 7, 8);
		} else {
			int parts = rnd() % 8, cls[8], dims[4], most = -1, c, range = large - 1, seen[2048] = {0};
			w(parts, 5); for (j = 0; j < parts; j++) { cls[j] = rnd() % 3; if (cls[j] > most) most = cls[j]; w(cls[j], 4); }
			for (c = 0; c <= most; c++) { int subs = rnd() % 4; dims[c] = 1 + rnd() % 8; w(dims[c] - 1, 3); w(subs, 2); if (subs) w(1 + rnd() % 2, 8); for (j = 0; j < 1 << subs; j++) w(rnd() % 4 ? 1 + 1 + rnd() % 3 : 0, 8); }
			if (range > 10) range = 10; if (range < 7) range = 7;
			w(rnd() % 4, 2); w(range, 4); seen[0] = 1;
			for (j = 0; j < parts; j++) for (c = 0; c < dims[cls[j]]; c++) { int x; do x = below(1 << range); while (seen[x]); seen[x] = 1; w(x, range); }
		}
	}
	residues = 1 + rnd() % 3; w(residues - 1, 6);
	for (i = 0; i < residues; i++) {
		int classes = 1 + rnd() % 4, mask[4]; w((k + i) % 3, 16); w(rnd() % 3 ? 0 : rnd(), 24); w(rnd() % 3 ? (1 << (large - 1)) * ch : below(1 << large), 24); w(1 + rnd() % 40, 24); w(classes - 1, 6); w(0, 8);
		for (j = 0; j < classes; j++) { mask[j] = rnd() % 4 ? rnd() & (rnd() % 3 ? 7 : 255) : 0; w(mask[j] & 7, 3); w(mask[j] > 7, 1); if (mask[j] > 7) w(mask[j] >> 3, 5); }
		for (j = 0; j < classes; j++) { int b; for (b = 0; b < 8; b++) if (mask[j] >> b & 1) w(4 + rnd() % 7, 8); }
	}
	maps = 1 + rnd() % 2; w(maps - 1, 6);
	for (i = 0; i < maps; i++) {
		int subs = 1 + rnd() % 2; w(0, 16); w(subs > 1, 1); if (subs > 1) w(subs - 1, 4);
		coupled = ch > 1 && rnd() % 4; w(coupled, 1);
		if (coupled) { int steps = 1 + rnd() % ch; w(steps - 1, 8); for (j = 0; j < steps; j++) { int a = rnd() % ch, b; do b = rnd() % ch; while (b == a); w(a, bitsFor(ch - 1)); w(b, bitsFor(ch - 1)); } }
		w(0, 2); if (subs > 1) for (j = 0; j < ch; j++) w(rnd() % subs, 4);
		for (j = 0; j < subs; j++) { w(0, 8); w(rnd() % floors, 8); w(rnd() % residues, 8); }
	}
	modes = 2 + rnd() % 3; w(modes - 1, 6);
	for (i = 0; i < modes; i++) { modeLong[i] = i & 1; w(modeLong[i], 1); w(0, 16); w(0, 16); w(rnd() % maps, 8); }
	w(1, 1);
	put(oggpack_get_buffer(&o), oggpack_bytes(&o), 0, 0); oggpack_writeclear(&o); takePages(1);
	granule = k % 5 == 3 ? 1000 : 0; packets = 14 + rnd() % 10;
	for (i = 0; i < packets; i++) {
		int m = rnd() % modes, n = 6 + below(i % 7 == 6 ? 900 : 250), size = 1 << (modeLong[m] ? large : small);
		oggpack_writeinit(&o); w(0, 1); w(m, bitsFor(modes - 1)); if (modeLong[m]) w(rnd() & 3, 2);
		for (j = 0; j < n; j++) w(j ? rnd() : rnd() | 3, 8);
		if (last >= 0) granule += last / 4 + size / 4; last = size;
		put(oggpack_get_buffer(&o), i == 5 && k % 7 == 0 ? 0 : oggpack_bytes(&o), i == packets - 1 && granule > 40 ? granule - rnd() % 40 : granule, i == packets - 1); oggpack_writeclear(&o);
		takePages(rnd() % 3 == 0);
	}
	takePages(1); ogg_stream_clear(&os);
	sprintf(name, "ogg %d", k); add(name, &ogg_codec, out, outLen, 12);
}

/* ---- Opus ---- */
typedef struct { int ch, bitrate, app, mode, band, frame, complexity, fec, dtx, preskip, gain, loss, streams, coupled, family; } opus_t;
static void makeOpus(int k, opus_t *t) {
	int err, i, c, n = 0, total = 40000 + 300 * (k % 7), size = t->frame, pre = t->preskip; OpusMSEncoder *e; unsigned char map[8], h[64], pkt[8000]; ogg_int64_t granule = 0; float buf[2880 * 8]; char name[64];
	static const unsigned char order[8][8] = { {0},{0,1},{0,2,1},{0,1,2,3},{0,4,1,2,3},{0,4,1,2,3,5},{0,4,1,2,3,5,6},{0,6,1,2,3,4,5,7} };
	if (!t->streams) { t->streams = 1; t->coupled = t->ch - 1; }
	for (i = 0; i < 8; i++) map[i] = t->family == 255 ? i : order[t->ch - 1][i];
	if (t->family == 255) map[0] = 255 * (k & 1);
	e = opus_multistream_encoder_create(48000, t->ch, t->streams, t->coupled, t->family == 255 && (k & 1) ? (unsigned char *)"\0\1\2\3\4\5\6\7" : map, t->app, &err);
	if (!e) { fprintf(stderr, "opus %d: %s\n", k, opus_strerror(err)); return; }
	opus_multistream_encoder_ctl(e, OPUS_SET_BITRATE(t->bitrate)); opus_multistream_encoder_ctl(e, OPUS_SET_COMPLEXITY(t->complexity));
	if (t->band) opus_multistream_encoder_ctl(e, OPUS_SET_BANDWIDTH(t->band));
	opus_multistream_encoder_ctl(e, OPUS_SET_INBAND_FEC(t->fec)); opus_multistream_encoder_ctl(e, OPUS_SET_DTX(t->dtx)); opus_multistream_encoder_ctl(e, OPUS_SET_PACKET_LOSS_PERC(t->loss));
	for (i = 0; i < t->streams; i++) { OpusEncoder *s; opus_multistream_encoder_ctl(e, OPUS_MULTISTREAM_GET_ENCODER_STATE(i, &s)); if (t->mode) opus_encoder_ctl(s, FORCE_MODE, t->mode); }
	begin(7000 + k); seed = 9; if (outLen == 0) {
		memcpy(h, "OpusHead", 8); h[8] = 1; h[9] = t->ch; h[10] = pre; h[11] = pre >> 8; h[12] = 0x44; h[13] = 0xAC; h[14] = h[15] = 0; h[16] = t->gain; h[17] = t->gain >> 8; h[18] = t->family; i = 19;
		if (t->family) { h[19] = t->streams; h[20] = t->coupled; memcpy(h + 21, map, t->ch); i = 21 + t->ch; }
		put(h, i, 0, 0); takePages(1);
		put("OpusTags\3\0\0\0abc\0\0\0", 19, 0, 0); takePages(1);
	}
	for (n = 0; n < total; n += size) {
		int len;
		/* a sweep, a pause, then noise with clicks */
		for (i = 0; i < size; i++) for (c = 0; c < t->ch; c++) {
			double s = (n + i) / 48000.0, v = n < 20000 ? .4 * sin(2 * M_PI * (120 + 40 * c) * s * (1 + 9 * s)) + .2 * sin(2 * M_PI * 3100 * s) : n < 27000 ? 0 : ((int)rnd() - 128) / 900.0 * (1 + c) + ((n + i) % 3000 == 0 ? .8 : 0) + .3 * sin(2 * M_PI * 440 * (c + 1) * s);
			buf[i * t->ch + c] = (float)v;
		}
		len = opus_multistream_encode_float(e, buf, size, pkt, sizeof pkt);
		if (len < 0) { fprintf(stderr, "opus %d: %s\n", k, opus_strerror(len)); break; }
		granule += size;
		put(pkt, len, n + size >= total ? granule - 137 : granule, n + size >= total); takePages((n / size) % 9 == 8);
	}
	takePages(1); ogg_stream_clear(&os); opus_multistream_encoder_destroy(e);
	sprintf(name, "opus %d", k); add(name, &opus_codec, out, outLen, 10);
}
#define A OPUS_APPLICATION_AUDIO
#define V OPUS_APPLICATION_VOIP
#define L OPUS_APPLICATION_RESTRICTED_LOWDELAY
static opus_t opuses[] = {
	/* SILK 1000, both 1001, CELT 1002; bands 1101 to 1105 */
	{ 1, 12000, V, 1000, 1101, 960, 5, 0, 0, 312 }, { 1, 16000, V, 1000, 1102, 480, 5, 0, 0, 312 }, { 1, 20000, V, 1000, 1103, 960, 10, 0, 0, 312 },
	{ 2, 28000, V, 1000, 1103, 1920, 5, 0, 0, 312 }, { 2, 24000, V, 1000, 1101, 2880, 5, 0, 0, 0 }, { 2, 40000, V, 1000, 1102, 480, 0, 1, 0, 312, 0, 20 },
	{ 1, 24000, V, 1000, 1103, 960, 5, 1, 1, 312, -600, 30 }, { 1, 28000, V, 1001, 1104, 960, 5, 0, 0, 312 }, { 1, 36000, V, 1001, 1105, 480, 5, 0, 0, 312 },
	{ 2, 48000, V, 1001, 1105, 960, 10, 0, 0, 312 }, { 2, 36000, V, 1001, 1104, 480, 5, 1, 0, 312, 0, 15 }, { 1, 32000, A, 1002, 1101, 960, 5, 0, 0, 312 },
	{ 1, 64000, A, 1002, 1103, 480, 5, 0, 0, 312 }, { 2, 96000, A, 1002, 1105, 960, 10, 0, 0, 312 }, { 2, 256000, A, 1002, 1105, 960, 10, 0, 0, 312, 500 },
	{ 2, 64000, L, 1002, 1105, 120, 5, 0, 0, 120 }, { 1, 48000, L, 1002, 1104, 240, 5, 0, 0, 120 }, { 2, 32000, A, 1002, 1104, 480, 0, 0, 0, 312 },
	{ 2, 510000, A, 1002, 1105, 960, 5, 0, 0, 312, 2000 }, { 1, 9000, A, 1002, 1105, 960, 5, 0, 0, 312 }, { 2, 48000, A, 0, 0, 960, 9, 0, 1, 312 },
	{ 1, 18000, A, 0, 0, 1920, 9, 0, 0, 3840 }, { 2, 24000, A, 0, 0, 2880, 9, 0, 0, 312 }, { 1, 6000, V, 0, 0, 960, 9, 0, 1, 312 },
	{ 3, 128000, A, 0, 0, 960, 5, 0, 0, 312, 0, 0, 2, 1, 1 }, { 6, 256000, A, 0, 0, 960, 5, 0, 0, 312, 0, 0, 4, 2, 1 }, { 8, 300000, A, 0, 0, 480, 5, 0, 0, 312, 0, 0, 5, 3, 1 },
	{ 3, 128000, A, 0, 0, 960, 5, 0, 0, 312, 0, 0, 3, 0, 255 }, { 2, 64000, A, 0, 0, 960, 5, 0, 0, 312, -20000 },
};
static void makeSwitching(int k) {
	/* one stream that goes through every mode, band, frame size and channel count */
	static const int modes[] = { 1000, 1002, 1001, 1000, 1002, 1001, 1002 }, bands[] = { 1103, 1105, 1105, 1101, 1101, 1104, 1104 }, sizes[] = { 960, 960, 480, 1920, 240, 960, 120 };
	int err, i, j, n = 0; unsigned char h[19], pkt[8000]; float buf[2880 * 2]; OpusEncoder *e = opus_encoder_create(48000, 2, V, &err); ogg_int64_t granule = 0; char name[64];
	begin(8000 + k); memcpy(h, "OpusHead", 8); h[8] = 1; h[9] = 1 + (k & 1); h[10] = 56; h[11] = 1; h[12] = h[13] = h[14] = h[15] = h[16] = h[17] = h[18] = 0;
	put(h, 19, 0, 0); takePages(1); put("OpusTags\3\0\0\0abc\0\0\0", 19, 0, 0); takePages(1);
	opus_encoder_ctl(e, OPUS_SET_BITRATE(24000 + 20000 * k)); seed = 5;
	for (j = 0; j < 42; j++) {
		int m = (j / 2 + k) % 7, len, size = sizes[m];
		opus_encoder_ctl(e, FORCE_MODE, modes[m]); opus_encoder_ctl(e, OPUS_SET_BANDWIDTH(bands[m])); opus_encoder_ctl(e, OPUS_SET_FORCE_CHANNELS(1 + (j / 5 & 1)));
		for (i = 0; i < size; i++, n++) { buf[i * 2] = .5 * sin(n * .05) + ((int)rnd() - 128) / 2000.0; buf[i * 2 + 1] = .4 * sin(n * .031) * sin(n * .0004); }
		len = opus_encode_float(e, buf, size, pkt, sizeof pkt); if (len < 0) continue;
		granule += size; put(pkt, len, granule, j == 41); takePages(j % 8 == 7);
	}
	takePages(1); ogg_stream_clear(&os); opus_encoder_destroy(e);
	sprintf(name, "opus switching %d", k); add(name, &opus_codec, out, outLen, 14);
}

/* Packets one by one as the client decodes speech: some lost, some damaged (way 2), and a new start now and then. */
static void overBadLine(int file, int ch, int way) {
	int err, n = 0, got; unsigned sum = 0; OpusDecoder *d = opus_decoder_create(48000, ch, &err); static opus_int16 pcm[5760 * 2]; byte l[4];
	ogg_sync_state oy; ogg_stream_state s; ogg_page og; ogg_packet op; int begun = 0;
	ogg_sync_init(&oy); memcpy(ogg_sync_buffer(&oy, keptLen[file]), kept[file], keptLen[file]); ogg_sync_wrote(&oy, keptLen[file]); seed = file * 1000 + ch * 10 + way; rnd(); rnd();
	while (ogg_sync_pageout(&oy, &og) > 0) {
		if (!begun) { ogg_stream_init(&s, ogg_page_serialno(&og)); begun = 1; }
		ogg_stream_pagein(&s, &og);
		while (ogg_stream_packetout(&s, &op) > 0) {
			unsigned r = rnd();
			if (n++ < 2) continue;
			if (r < 8) opus_decoder_ctl(d, OPUS_RESET_STATE);
			if (r > 200) got = opus_decode(d, NULL, 0, pcm, r & 1 ? 2880 : 960, 0);
			else {
				if (way == 2 && r > 100 && op.bytes) { int k, m = 1 + rnd() % 3; for (k = 0; k < m; k++) { int a = below(op.bytes); op.packet[a] = rnd(); } }
				got = opus_decode(d, op.packet, op.bytes, pcm, 5760, 0);
			}
			if (got < 0) got = 0;
			l[0] = got; l[1] = got >> 8; l[2] = l[3] = 0; sum = crc32(sum, l, 4); sum = crc32(sum, (byte *)pcm, got * 2 * ch);
		}
	}
	fprintf(txt, "lost|%d|%d|%d|%08x\n", file, ch, way, sum); opus_decoder_destroy(d);
}
/* files one after the other */
static void makeChain(int k, int a, int b, int c) {
	char name[64]; int i, list[3]; list[0] = a; list[1] = b; list[2] = c; outLen = 0;
	for (i = 0; i < 3; i++) if (list[i] >= 0) { memcpy(out + outLen, kept[60 + list[i]], keptLen[60 + list[i]]); outLen += keptLen[60 + list[i]]; }
	sprintf(name, "opus chain %d", k); add(name, &opus_codec, out, outLen, 14);
}

/* Sounds to say, in whole numbers so that the tests can make the same. */
static int wave(int t, int period, int size) { return abs(t % period * 4 * size / period - 2 * size) - size; }
static int spoken(int kind, int t) {
	if (kind >= 100) {
		int seg = t / (1000 + kind % 7 * 977), g = (seg * 3 + kind) % 8;
		return (short)(spoken(1 + (seg * 7 + kind) % 9, t) * (g * g * 5 + 1) / 64);
	}
	if (kind == 1) { int a = rnd(); return (short)(a << 8 | rnd()); }
	if (kind == 2) return wave(t, 400 + t / 2000, 9000) * (wave(t, 19200, 256) + 256) / 512;
	if (kind == 3) return wave(t, 400 + t / 2000, 9000) * (wave(t, 19200, 256) + 256) / 512 + ((int)rnd() - 128) * 4;
	if (kind == 4) return t % 5000 < 20 ? (t & 1 ? 30000 : -30000) : 0;
	if (kind == 5) return wave(t, 20 + t / 300 % 900, 12000);
	if (kind == 6) return (int)(rnd() % 7) - 3;
	if (kind == 7) return t / 37 & 1 ? 32767 : -32768;
	if (kind == 8) return t / 9600 & 1 ? wave(t, 350, 6000) + wave(t, 90, 3000) + ((int)rnd() - 128) * 8 : 0;
	if (kind == 9) return wave(t, 110, 6000) + wave(t, 277, 5000) + wave(t, 1201, 4000);
	if (kind == 10) {
		static int a1, a2, b1, b2; int a, b, v = 0;
		if (!t) a1 = a2 = b1 = b2 = 0;
		if (t % 24000 < 16000) v = t % (300 + t / 4000 % 9 * 23) ? 0 : 3000; else if (t % 24000 < 20000) v = ((int)rnd() - 128) * 4;
		a = (32304 * a1 - 16058 * a2 >> 14) + v; a2 = a1; a1 = a; b = (31386 * b1 - 15896 * b2 >> 14) + v; b2 = b1; b1 = b;
		return (short)(a + b / 2);
	}
	return 0;
}
static void speak(int kind, int samples, int forced) {
	int err, i, k, n, many, t = 0; long bytes = 0; unsigned sum = 0; static opus_int16 pcm[2880]; byte b[1024], l[4] = {0};
	OpusEncoder *e = opus_encoder_create(48000, 1, OPUS_APPLICATION_VOIP, &err);
	opus_encoder_ctl(e, OPUS_SET_COMPLEXITY(6)); if (forced) opus_encoder_ctl(e, FORCE_MODE, 1002);
	seed = kind * 1000 + samples;
	for (k = 0; k < 60; k++) {
		if (k == 45) opus_encoder_ctl(e, OPUS_RESET_STATE);
		many = samples ? samples : 480 << (k * k / 3 & 1) << (k * k / 7 & 1); if (!samples && k % 5 == 4) many = 2880;
		for (i = 0; i < many; i++) pcm[i] = spoken(kind, t++);
		n = opus_encode(e, pcm, many, b, sizeof b);
		l[0] = n; l[1] = n >> 8; sum = crc32(sum, l, 4); sum = crc32(sum, b, n); bytes += n;
	}
	fprintf(txt, "%s|%d|%d|%ld|%08x\n", forced ? "voice" : "speech", kind, samples, bytes, sum); opus_encoder_destroy(e);
}

int main(int argc, char **argv) {
	char path[1024]; int i;
	snprintf(path, sizeof path, "%s/sounds.bin", argv[1]); bin = fopen(path, "wb");
	snprintf(path, sizeof path, "%s/sounds_made.txt", argv[1]); txt = fopen(path, "w");
	for (i = 0; i < 60; i++) makeVorbis(i);
	for (i = 0; i < ARRAY_LEN(opuses); i++) makeOpus(i, &opuses[i]);
	for (i = 0; i < 6; i++) makeSwitching(i);
	makeChain(0, 0, 11, -1); makeChain(1, 4, 3, -1); makeChain(2, 2, 16, 19); makeChain(3, 0, 0, -1); makeChain(4, 30, 5, 32); makeChain(5, 28, 9, 20);
	for (i = 60; i < 95; i++) if (i < 84 || i > 88) { int ch, way; for (ch = 1; ch < 3; ch++) for (way = 0; way < 3; way++) overBadLine(i, ch, way); }
	for (i = 0; i < 11; i++) { static const int sizes[] = { 120, 240, 480, 960, 1920, 2880 }; int k; for (k = 0; k < 6; k++) speak(i, sizes[k], 1); for (k = 0; k < 6; k++) speak(i, sizes[k], 0); speak(i, 0, 0); }
	speak(102, 1920, 0); speak(187, 1920, 0); speak(158, 2880, 0); speak(348, 2880, 0);
	fclose(bin); fclose(txt);
	return 0;
}

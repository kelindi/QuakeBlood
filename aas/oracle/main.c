/*
Runs the original bot navigation code on one map and prints hashes of what it answers.

usage: oracle MAPS_DIR MAP              every query section
       oracle MAPS_DIR MAP calc FLAGS   recalculate and hash the .aas file written
                                        FLAGS: c clusters, r reachabilities, g grapple, o optimize,
                                        s first take the reachabilities and clusters out of the file,
                                        e add made-up entities of every kind that gives reachabilities
       oracle MAPS_DIR MAP pads         AAS_BestReachableFromJumpPadArea with the made-up entities

Each output line is: MAP SECTION HASH HASH ..., one hash per block of queries. With ORACLE_DUMP=SECTION
the section's values are printed instead, one per line. oracle_tests.blood asks the same questions in
the same order; keep the two in step.
*/
#include "../qcommon/q_shared.h"
#include "l_libvar.h"
#include "aasfile.h"
#include "botlib.h"
#include "be_aas.h"
#include "be_aas_funcs.h"
#include "be_interface.h"
#include "be_aas_def.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>

float AAS_AreaVolume(int areanum);
float AAS_AreaGroundFaceArea(int areanum);
int AAS_AreaReachabilityToGoalArea(int areanum, vec3_t origin, int goalareanum, int travelflags);
int AAS_NearestHideArea(int srcnum, vec3_t origin, int areanum, int enemynum, vec3_t enemyorigin, int enemyareanum, int travelflags);
int AAS_NearestEntity(vec3_t origin, int modelindex);

/* ---- the numbers ---- */

static unsigned seed;
static unsigned r(void) { seed = seed * 1664525u + 1013904223u; return seed >> 8; }
static float rf(void) { return (r() & 0xffff) / 65536.0f; }
static float rs(float size) { return (rf() * 2.0f - 1.0f) * size; }

static const char *map, *section, *dump;
static unsigned hash = 2166136261u;
static int values;

static void vi(int v) {
	hash = (hash ^ (unsigned)v) * 16777619u;
	hash ^= hash >> 15;
	if (dump && !strcmp(dump, section)) printf("%d %d\n", values, v);
	values++;
}
static void vf(float f) {
	int i;
	memcpy(&i, &f, 4);
	hash = (hash ^ (unsigned)i) * 16777619u;
	hash ^= hash >> 15;
	if (dump && !strcmp(dump, section)) printf("%d %d %.9g\n", values, i, f);
	values++;
}
static void vv(vec3_t v) { vf(v[0]); vf(v[1]); vf(v[2]); }
static void begin(const char *name) {
	section = name;
	seed = 12345;
	values = 0;
	if (!dump) printf("%s %s", map, name);
}
static void block(void) {
	if (!dump) printf(" %08x", hash);
	hash = 2166136261u;
}
static void done(void) { block(); if (!dump) printf("\n"); }

/* ---- the engine side ---- */

static byte *aasfile, *bspfile;
static int aaslen, bsplen;
static char *entdata;
static byte *outfile;
static int outlen, outpos;
static int zonelimit = 48 * 1024 * 1024;
static vec3_t entmins[64], entmaxs[64];
static int verbose;

static int cachebytes(int *count) {
	aas_routingcache_t *c;
	int bytes = 0;
	*count = 0;
	/* sizes as the 32-bit engine has them */
	for (c = aasworld.oldestcache; c; c = c->time_next) {
		bytes += 64 + (c->size - (int)sizeof(aas_routingcache_t));
		(*count)++;
	}
	return bytes;
}
static int I_AvailableMemory(void) { int n; return zonelimit - cachebytes(&n); }
static void QDECL I_Print(int type, char *fmt, ...) {
	va_list ap;
	if (!verbose) return;
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
}
static void I_Trace(bsp_trace_t *t, vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end, int passent, int mask) {
	aas_trace_t a = AAS_TraceClientBBox(start, end, PRESENCE_CROUCH, -1);
	memset(t, 0, sizeof(*t));
	t->startsolid = t->allsolid = a.startsolid;
	t->fraction = a.fraction;
	VectorCopy(a.endpos, t->endpos);
	t->ent = ENTITYNUM_NONE;
	if (a.fraction < 1) {
		t->ent = ENTITYNUM_WORLD;
		t->contents = CONTENTS_SOLID;
		VectorCopy(aasworld.planes[a.planenum].normal, t->plane.normal);
		t->plane.dist = aasworld.planes[a.planenum].dist;
	}
}
static void I_EntityTrace(bsp_trace_t *t, vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end, int ent, int mask) {
	float lo, hi, d, a, b, tmin = 0, tmax = 1;
	int i, inside = 1, hit = 1;
	memset(t, 0, sizeof(*t));
	t->fraction = 1;
	t->ent = ENTITYNUM_NONE;
	VectorCopy(end, t->endpos);
	if (ent < 0 || ent >= 64) return;
	for (i = 0; i < 3; i++) {
		lo = entmins[ent][i] - maxs[i];
		hi = entmaxs[ent][i] - mins[i];
		d = end[i] - start[i];
		if (!(start[i] > lo && start[i] < hi)) inside = 0;
		if (d == 0) { if (start[i] < lo || start[i] > hi) hit = 0; continue; }
		a = (lo - start[i]) / d;
		b = (hi - start[i]) / d;
		if (a > b) { float x = a; a = b; b = x; }
		if (a > tmin) tmin = a;
		if (b < tmax) tmax = b;
	}
	if (!hit || tmin > tmax) return;
	t->ent = ent;
	t->startsolid = inside;
	t->fraction = inside ? 0 : tmin;
	for (i = 0; i < 3; i++) t->endpos[i] = inside ? start[i] : start[i] + (end[i] - start[i]) * tmin;
}
static int I_PointContents(vec3_t p) {
	int a = AAS_PointAreaNum(p), c, out = 0;
	if (!a) return CONTENTS_SOLID;
	c = aasworld.areasettings[a].contents;
	if (c & AREACONTENTS_WATER) out |= CONTENTS_WATER;
	if (c & AREACONTENTS_SLIME) out |= CONTENTS_SLIME;
	if (c & AREACONTENTS_LAVA) out |= CONTENTS_LAVA;
	return out;
}
static int I_inPVS(vec3_t a, vec3_t b) { return 1; }
static char *I_BSPEntityData(void) { return entdata; }
static int nummodels(void) { return ((int *)bspfile)[2 + 7 * 2 + 1] / 40; }
static void I_ModelBounds(int n, vec3_t angles, vec3_t mins, vec3_t maxs, vec3_t origin) {
	float *m = (float *)(bspfile + ((int *)bspfile)[2 + 7 * 2] + n * 40), max, made[6];
	vec3_t lo, hi;
	int i;
	/* the models of made-up entities */
	if (n >= 1000) {
		for (i = 0; i < 6; i++) made[i] = aasworld.areas[n - 1000].center[i % 3] + (i < 3 ? -24 : 24);
		m = made;
	}
	for (i = 0; i < 3; i++) { lo[i] = m[i] - 1; hi[i] = m[3 + i] + 1; }
	if (angles[0] || angles[1] || angles[2]) {
		max = RadiusFromBounds(lo, hi);
		for (i = 0; i < 3; i++) { lo[i] = -max; hi[i] = max; }
	}
	if (mins) VectorCopy(lo, mins);
	if (maxs) VectorCopy(hi, maxs);
	if (origin) VectorClear(origin);
}
/* a little extra, because AAS_Optimize writes one element out of an empty array */
static void *I_Get(int n) { return calloc(1, n + 64); }
static void I_Free(void *p) { free(p); }
static int filepos;
static int I_Open(const char *name, fileHandle_t *f, fsMode_t mode) {
	*f = 0;
	if (strstr(name, ".rcd") && mode == FS_WRITE) { *f = 2; outpos = outlen = 0; outfile = calloc(1, 256 << 20); return 0; }
	if (!strstr(name, ".aas")) return -1;
	if (mode == FS_WRITE) { *f = 2; outpos = 0; outfile = calloc(1, 64 << 20); return 0; }
	*f = 1;
	filepos = 0;
	return aaslen;
}
static int I_Read(void *b, int n, fileHandle_t f) {
	if (n > aaslen - filepos) n = aaslen - filepos;
	memcpy(b, aasfile + filepos, n);
	filepos += n;
	return n;
}
static int I_Write(const void *b, int n, fileHandle_t f) {
	memcpy(outfile + outpos, b, n);
	outpos += n;
	if (outpos > outlen) outlen = outpos;
	return n;
}
static void I_Close(fileHandle_t f) {}
static int I_Seek(fileHandle_t f, long o, int origin) {
	if (f == 2) outpos = o;
	else filepos = origin == FS_SEEK_CUR ? filepos + o : o;
	return 0;
}
/* debug drawing goes straight into the answers */
static int drawing, numlines;
static int I_Line(void) { return ++numlines; }
static void I_LineDelete(int n) {}
static void I_LineShow(int n, vec3_t a, vec3_t b, int c) { if (drawing) { vi(c); vv(a); vv(b); } }
static int I_Poly(int c, int n, vec3_t *p) {
	int i;
	if (drawing) { vi(c); vi(n); for (i = 0; i < n; i++) vv(p[i]); }
	return 1;
}

void QDECL Com_Error(int code, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	exit(1);
}
void QDECL Com_Printf(const char *fmt, ...) {}
char *Cvar_VariableString(const char *name) { return ""; }
char *FS_BuildOSPath(const char *base, const char *game, const char *path) { return "/dev/null"; }

static int randvalue;
int oracle_rand(void) { return randvalue; }

static byte *slurp(const char *dir, const char *name, const char *ext, int *len) {
	char path[1024];
	FILE *f;
	byte *b;
	snprintf(path, sizeof(path), "%s/%s.%s", dir, name, ext);
	f = fopen(path, "rb");
	if (!f) { perror(path); exit(1); }
	fseek(f, 0, SEEK_END);
	*len = ftell(f);
	rewind(f);
	b = calloc(1, *len + 1);
	fread(b, 1, *len, f);
	fclose(f);
	return b;
}

/* ---- the questions ---- */

static const int tfls[6] = {
	0x11C0FBE, 0x11C0FBE | TFL_ROCKETJUMP | TFL_GRAPPLEHOOK | TFL_LAVA | TFL_SLIME, 0x7fffffff,
	TFL_WALK | TFL_AIR, 0x11C0FBE & ~TFL_JUMP, 0x11C0FBE & ~(TFL_JUMPPAD | TFL_WALKOFFLEDGE)
};

static int ra(void) { return 1 + (int)(r() % (unsigned)(aasworld.numareas - 1)); }
static void inarea(int a, vec3_t p) {
	int i;
	for (i = 0; i < 3; i++) p[i] = aasworld.areas[a].mins[i] + (aasworld.areas[a].maxs[i] - aasworld.areas[a].mins[i]) * rf();
}
static void rpoint(vec3_t p) {
	int i;
	if (aasworld.numareas < 2) { for (i = 0; i < 3; i++) p[i] = rs(2048); return; }
	inarea(ra(), p);
	if (r() % 4 == 0) for (i = 0; i < 3; i++) p[i] += rs(64);
}
static void vtrace(aas_trace_t *t) {
	vi(t->startsolid); vf(t->fraction); vv(t->endpos); vi(t->ent); vi(t->lastarea); vi(t->area); vi(t->planenum);
}

static void do_bsp(void) {
	static char *keys[8] = {"classname", "origin", "angle", "targetname", "target", "model", "spawnflags", "wait"};
	char s[1024], *c;
	int e, k, n;
	float f;
	vec3_t v;
	begin("bsp");
	for (e = AAS_NextBSPEntity(0); e; e = AAS_NextBSPEntity(e)) {
		vi(e);
		for (k = 0; k < 8; k++) {
			vi(AAS_ValueForBSPEpairKey(e, keys[k], s, sizeof(s)));
			for (c = s; *c; c++) vi((byte)*c);
			AAS_FloatForBSPEpairKey(e, keys[k], &f); vf(f);
			AAS_IntForBSPEpairKey(e, keys[k], &n); vi(n);
			AAS_VectorForBSPEpairKey(e, keys[k], v); vv(v);
		}
	}
	done();
}
static void do_point(void) {
	int i, a;
	vec3_t p, q;
	begin("point");
	vi(AAS_PointReachabilityAreaIndex(NULL));
	for (i = 0; i < 2000; i++) {
		rpoint(p);
		a = AAS_PointAreaNum(p);
		vi(a);
		vi(AAS_PointPresenceType(p));
		/* for portals the C code reads outside its table */
		if (AAS_AreaCluster(a) >= 0) vi(AAS_PointReachabilityAreaIndex(p));
		if (a) vi(AAS_AreaGroundFace(a, p) != NULL);
		vi(AAS_AgainstLadder(p));
		vi(AAS_OnGround(p, PRESENCE_NORMAL, -1));
		vi(AAS_Swimming(p));
		VectorCopy(p, q);
		vi(AAS_DropToFloor(q, vec3_origin, vec3_origin));
		vv(q);
		if (i % 100 == 99) block();
	}
	done();
}
static void do_area(void) {
	int a, n;
	aas_reachability_t reach;
	vec3_t p;
	begin("area");
	for (a = 1; a < aasworld.numareas; a++) {
		vi(AAS_AreaReachability(a));
		vi(AAS_AreaCluster(a));
		vi(AAS_AreaContentsTravelFlags(a));
		vf(aasworld.areas[a].numfaces ? AAS_AreaVolume(a) : 0);
		vf(AAS_AreaGroundFaceArea(a));
		for (n = AAS_NextAreaReachability(a, 0); n; n = AAS_NextAreaReachability(a, n)) {
			if (!AAS_AreaReachability(a)) break;
			AAS_ReachabilityFromNum(n, &reach);
			vi(n); vi(reach.areanum); vi(reach.facenum); vi(reach.edgenum); vv(reach.start); vv(reach.end); vi(reach.traveltype); vi(reach.traveltime);
			vi(AAS_TravelFlagForType(reach.traveltype));
			if ((reach.traveltype & TRAVELTYPE_MASK) == TRAVEL_JUMP) { AAS_JumpReachRunStart(&reach, p); vv(p); }
		}
		if (a % 50 == 0) block();
	}
	for (n = 0; n < 40; n++) { a = 0; do { a = AAS_NextModelReachability(a, n); vi(a); } while (a); }
	done();
}
static void do_trace(void) {
	int i, j, n, areas[40];
	vec3_t a, b, points[40], mins, maxs, goal;
	aas_trace_t t;
	begin("trace");
	for (i = 0; i < 3000; i++) {
		rpoint(a);
		if (i % 3 == 0) rpoint(b); else for (j = 0; j < 3; j++) b[j] = a[j] + rs(i % 3 == 1 ? 32 : 300);
		t = AAS_TraceClientBBox(a, b, i % 2 ? PRESENCE_NORMAL : PRESENCE_CROUCH, -1);
		vtrace(&t);
		if (!t.startsolid) vi(AAS_TraceEndFace(&t) != NULL);
		n = AAS_TraceAreas(a, b, areas, points, 1 + i % 40);
		vi(n);
		for (j = 0; j < n; j++) { vi(areas[j]); vv(points[j]); }
		VectorSet(mins, -15, -15, -15);
		VectorSet(maxs, 15, 15, 15);
		VectorClear(goal);
		vi(AAS_BestReachableArea(a, mins, maxs, goal));
		vv(goal);
		for (j = 0; j < 3; j++) { mins[j] = a[j] - rf() * 80; maxs[j] = a[j] + rf() * 80; }
		n = AAS_BBoxAreas(mins, maxs, areas, 1 + i % 40);
		vi(n);
		for (j = 0; j < n; j++) vi(areas[j]);
		if (i % 100 == 99) block();
	}
	done();
}
/* big maps get fewer questions, as each new goal takes a pass over the map */
static int few(int count) { return aasworld.numareas > 1500 ? count / 20 : count; }
static void routes(int count) {
	int i, a, g, f, tt, rn;
	vec3_t p;
	for (i = 0; i < count; i++) {
		a = ra();
		g = ra();
		f = tfls[r() % 6];
		inarea(a, p);
		aasworld.time += 0.01f;
		tt = rn = 0;
		vi(AAS_AreaTravelTimeToGoalArea(a, p, g, f));
		vi(AAS_AreaReachabilityToGoalArea(a, p, g, f));
		vi(AAS_AreaTravelTimeToGoalArea(a, NULL, g, f));
		if (i % 100 == 99) block();
	}
}
static void vcaches(void) {
	int n, bytes = cachebytes(&n);
	vi(n); vi(bytes);
	vi(aasworld.oldestcache ? aasworld.oldestcache->areanum : 0);
	vi(aasworld.newestcache ? aasworld.newestcache->areanum : 0);
}
/* the file AAS_WriteRouteCache makes, with each structure turned into its 32-bit form */
static void vbytes(byte *b, int n) { while (n-- > 0) vi(*b++); }
static void do_rcd(void) {
	int at, i, n, size, before = 0, zero[6] = {0};
	begin("rcd");
	AAS_WriteRouteCache();
	vbytes(outfile, 32);
	for (at = 32; at < outlen; at += size) {
		aas_routingcache_t *c = (aas_routingcache_t *)(outfile + at);
		size = c->size;
		n = (size - (int)sizeof(*c)) / 3;
		i = 64 + n * 3;
		vbytes((byte *)c, 8);
		vbytes((byte *)&i, 4);
		vbytes((byte *)c + 12, 28);
		vbytes((byte *)zero, 20);
		vbytes((byte *)c->traveltimes, n * 2);
		vbytes((byte *)zero, 4);
		vbytes((byte *)c + sizeof(*c) + n * 2, n);
		if (values / 1000000 != before) { before = values / 1000000; block(); }
	}
	done();
}
static void do_route(void) {
	int i, a;
	begin("route");
	routes(few(6000));
	vcaches();
	done();
	do_rcd();
	begin("lowmem");
	zonelimit = 1024 * 1024 + 60000;
	for (i = 0; i < few(20); i++) { seed += 77; routes(100); vcaches(); }
	zonelimit = 48 * 1024 * 1024;
	done();
	begin("disable");
	for (i = 0; i < few(20); i++) {
		a = ra();
		vi(AAS_EnableRoutingArea(a, 0));
		vi(AAS_EnableRoutingArea(a, -1));
		routes(100);
		vi(AAS_EnableRoutingArea(a, 1));
	}
	vcaches();
	done();
}
static void do_predict(void) {
	int i, j, n, a, g, f, maxareas, maxtime, ev, contents, tfl, stop;
	vec3_t p, q;
	aas_predictroute_t t;
	aas_altroutegoal_t goals[32];
	begin("predict");
	for (i = 0; i < few(1500); i++) {
		a = ra(); g = ra(); f = tfls[r() % 6];
		inarea(a, p);
		maxareas = r() % 3 ? 0 : 1 + r() % 20;
		maxtime = r() % 3 ? 0 : 1 + r() % 1500;
		ev = (r() % 8) << 1;
		contents = 1 << (r() % 11);
		tfl = 1 << (r() % 24);
		stop = ra();
		vi(AAS_PredictRoute(&t, a, p, g, f, maxareas, maxtime, ev, contents, tfl, stop));
		vv(t.endpos); vi(t.endarea); vi(t.stopevent); vi(t.endcontents); vi(t.endtravelflags); vi(t.time);
		if (i % 100 == 99) block();
	}
	done();
	begin("alternative");
	for (i = 0; i < few(40); i++) {
		a = ra(); g = ra(); f = tfls[r() % 6];
		inarea(a, p);
		VectorCopy(aasworld.areas[g].center, q);
		j = 1 + i % 32;
		n = AAS_AlternativeRouteGoals(p, a, q, g, f, goals, j, 1 << (i % 3));
		vi(n);
		for (j = 0; j < n; j++) {
			vv(goals[j].origin); vi(goals[j].areanum); vi(goals[j].starttraveltime); vi(goals[j].goaltraveltime); vi(goals[j].extratraveltime);
		}
		if (i % 10 == 9) block();
	}
	done();
	begin("goal");
	/* the C code makes this array too small for NearestHideArea, which indexes it by area */
	aasworld.areaupdate = calloc(aasworld.numareas, sizeof(aas_routingupdate_t));
	for (i = 0; i < few(300); i++) {
		a = ra(); f = tfls[r() % 6];
		VectorClear(q);
		n = 0;
		randvalue = r() & 0x7fff;
		vi(AAS_RandomGoalArea(a, f, &n, q)); vi(n); vv(q);
		a = ra(); g = ra();
		inarea(a, p);
		inarea(g, q);
		if (AAS_AreaReachability(a)) vi(AAS_NearestHideArea(0, p, a, 0, q, g, f));
		if (i % 20 == 19) block();
	}
	done();
}
static void do_entity(void) {
	int frame, e, i, j;
	bot_entitystate_t s;
	aas_entityinfo_t info;
	aas_trace_t t;
	vec3_t a, b;
	begin("entity");
	for (frame = 0; frame < 12; frame++) {
		AAS_StartFrame(1000 + frame * 0.05f);
		for (e = 0; e < 40; e++) {
			i = r() % 8;
			if (i == 0) continue;
			if (i == 1) { AAS_UpdateEntity(e, NULL); continue; }
			memset(&s, 0, sizeof(s));
			s.type = r() % 6;
			s.solid = r() % 4;
			s.modelindex = nummodels() > 1 ? 1 + r() % (nummodels() - 1) : 0;
			if (r() % 3) VectorCopy(aasworld.entities[e].i.origin, s.origin); else rpoint(s.origin);
			for (j = 0; j < 3; j++) { s.mins[j] = -8 - (float)(r() % 3) * 8; s.maxs[j] = 8 + (float)(r() % 3) * 8; }
			if (r() % 4 == 0) s.angles[1] = r() % 360;
			AAS_UpdateEntity(e, &s);
			VectorAdd(s.origin, aasworld.entities[e].i.mins, entmins[e]);
			VectorAdd(s.origin, aasworld.entities[e].i.maxs, entmaxs[e]);
		}
		for (e = AAS_NextEntity(-1); e; e = AAS_NextEntity(e)) {
			AAS_EntityInfo(e, &info);
			vi(e); vi(info.type); vi(info.solid); vv(info.origin); vv(info.lastvisorigin); vv(info.mins); vv(info.maxs); vv(info.angles);
			vf(info.ltime); vf(info.update_time);
			vi(AAS_BestReachableEntityArea(e));
			vi(AAS_NearestEntity(info.origin, info.modelindex));
			vi(AAS_OriginOfMoverWithModelNum(info.modelindex, a));
		}
		for (i = 0; i < 100; i++) {
			e = r() % 40;
			rpoint(a);
			for (j = 0; j < 3; j++) b[j] = aasworld.entities[e].i.origin[j] + rs(40);
			t = AAS_TraceClientBBox(a, b, PRESENCE_CROUCH, r() % 40);
			vtrace(&t);
			for (j = 0; j < 3; j++) a[j] = b[j] + rs(100);
			t = AAS_TraceClientBBox(a, b, PRESENCE_NORMAL, r() % 40);
			vtrace(&t);
		}
		block();
	}
	done();
}
static void do_move(void) {
	int i, j, ent, presence, ground, cmdframes, maxframes, ev, area;
	float dt, speed;
	vec3_t p, q, vel, cmd, mins, maxs, dir;
	aas_clientmove_t m;
	begin("move");
	for (i = 0; i < 1500; i++) {
		ent = r() % 2 ? -1 : (int)(r() % 40);
		rpoint(p);
		presence = r() % 3 ? PRESENCE_NORMAL : PRESENCE_CROUCH;
		ground = r() % 2;
		for (j = 0; j < 3; j++) vel[j] = rs(400);
		cmd[0] = rs(400);
		cmd[1] = rs(400);
		j = r() % 4;
		cmd[2] = j == 0 ? 300 : j == 1 ? -400 : 0;
		cmdframes = r() % 12;
		maxframes = 1 + r() % 20;
		dt = r() % 2 ? 0.1f : 0.05f;
		ev = r() & r() & 0x17ff;
		area = ra();
		if (i % 5 == 0) {
			rpoint(q);
			for (j = 0; j < 3; j++) { q[j] = p[j] + vel[j] * 0.5f; mins[j] = q[j] - 32; maxs[j] = q[j] + 32; }
			vi(AAS_ClientMovementHitBBox(&m, ent, p, presence, ground, vel, cmd, cmdframes, maxframes, dt, mins, maxs, qfalse));
		}
		else vi(AAS_PredictClientMovement(&m, ent, p, presence, ground, vel, cmd, cmdframes, maxframes, dt, ev, area, qfalse));
		vv(m.endpos); vi(m.endarea); vv(m.velocity); vtrace(&m.trace); vi(m.presencetype); vi(m.stopevent); vi(m.endcontents); vf(m.time); vi(m.frames);
		rpoint(q);
		speed = rf() * 600;
		vi(AAS_HorizontalVelocityForJump(speed, p, q, &speed)); vf(speed);
		vf(AAS_RocketJumpZVelocity(p));
		for (j = 0; j < 3; j++) dir[j] = (float)((int)(r() % 25) - 12) * 15;
		if (i % 7 == 0) { dir[0] = dir[2] = 0; dir[1] = -1 - (float)(i % 2); }
		AAS_SetMovedir(dir, q);
		/* sines may differ in the last bits between math libraries */
		for (j = 0; j < 3; j++) vi((int)floorf(q[j] * 10000 + 0.5f));
		if (i % 100 == 99) block();
	}
	done();
}

/* A file as it is before reachabilities and clusters are first worked out. */
static void xorhead(void) { int i; for (i = 8; i < 124; i++) aasfile[i] ^= (byte)((i - 8) * 119); }
static void strip(void) {
	int i, k, *lump;
	xorhead();
	lump = (int *)(aasfile + 12);
	for (i = 0; i < lump[8 * 2 + 1] / 28; i++) for (k = 3; k < 7; k++) ((int *)(aasfile + lump[8 * 2]))[i * 7 + k] = 0;
	lump[9 * 2 + 1] = lump[11 * 2 + 1] = lump[12 * 2 + 1] = lump[13 * 2 + 1] = 0;
	xorhead();
}

/* ---- made-up entities: jump pads, teleporters, bobbers and lifts around random areas ---- */

static int madeareas[20];
static int standarea(void) {
	int i, a = 0;
	for (i = 0; i < 50; i++) { a = ra(); if (AAS_AreaGrounded(a)) break; }
	return a;
}
static void makeentities(void) {
	static char *names[5] = {"trigger_push", "trigger_teleport", "trigger_multiple", "func_bobbing", "func_plat"};
	char *text = calloc(1, strlen(entdata) + 20000), *p;
	int k, kind, b, x, y, z;
	strcpy(text, entdata);
	p = text + strlen(text);
	seed = 777;
	for (k = 0; k < 20; k++) {
		kind = k % 5;
		madeareas[k] = standarea();
		b = standarea();
		x = (int)aasworld.areas[b].center[0];
		y = (int)aasworld.areas[b].center[1];
		z = (int)aasworld.areas[b].center[2] + (kind == 0 ? (int)(r() % 300) : 0);
		p += sprintf(p, "{\n\"classname\" \"%s\"\n\"model\" \"*%d\"\n\"target\" \"made%d\"\n\"height\" \"%d\"\n\"spawnflags\" \"%d\"\n\"bot_notteam\" \"%d\"\n}\n",
			names[kind], 1000 + madeareas[k], k, (int)(r() % 200), (int)(r() % 3), (int)(r() % 4));
		if (kind == 2) p += sprintf(p, "{\n\"classname\" \"target_teleporter\"\n\"targetname\" \"made%d\"\n\"target\" \"madeb%d\"\n}\n", k, k);
		p += sprintf(p, "{\n\"classname\" \"info_notnull\"\n\"targetname\" \"made%s%d\"\n\"origin\" \"%d %d %d\"\n\"angle\" \"%d\"\n}\n",
			kind == 2 ? "b" : "", k, x, y, z, (int)(r() % 4) * 90);
	}
	entdata = text;
}
static void markareas(void) {
	int k, i, n, areas[256];
	vec3_t mins, maxs;
	for (k = 0; k < 20; k++) {
		if (k % 5 > 2) continue;
		I_ModelBounds(1000 + madeareas[k], vec3_origin, mins, maxs, NULL);
		n = AAS_BBoxAreas(mins, maxs, areas, 256);
		for (i = 0; i < n; i++) aasworld.areasettings[areas[i]].contents |= k % 5 ? AREACONTENTS_TELEPORTER : AREACONTENTS_JUMPPAD;
	}
}
int AAS_BestReachableFromJumpPadArea(vec3_t origin, vec3_t mins, vec3_t maxs);
static void do_pads(void) {
	int i, j;
	vec3_t p, mins, maxs;
	begin("pads");
	for (i = 0; i < 200; i++) {
		rpoint(p);
		for (j = 0; j < 3; j++) { mins[j] = -15 - rf() * 200; maxs[j] = 15 + rf() * 200; }
		vi(AAS_BestReachableFromJumpPadArea(p, mins, maxs));
	}
	done();
}

void AAS_ShowReachability(aas_reachability_t *reach);
void AAS_FloodAreas(vec3_t origin);
void AAS_TestMovementPrediction(int entnum, vec3_t origin, vec3_t dir);
static void do_debug(void) {
	int i, j, a;
	vec3_t p, q, dir;
	aas_plane_t *plane;
	begin("debug");
	drawing = 1;
	for (i = 0; i < 100; i++) {
		AAS_ClearShownDebugLines();
		AAS_ClearShownPolygons();
		a = ra();
		rpoint(p);
		rpoint(q);
		AAS_DrawPermanentCross(p, 4, 1);
		AAS_DrawCross(q, 6, 2);
		AAS_DrawArrow(p, q, 3, 4);
		plane = &aasworld.planes[r() % aasworld.numplanes];
		AAS_DrawPlaneCross(p, plane->normal, plane->dist, plane->type, 5);
		AAS_ShowBoundingBox(p, plane->normal, q);
		if (aasworld.areas[a].numfaces) AAS_ShowFace(abs(aasworld.faceindex[aasworld.areas[a].firstface]));
		AAS_ShowArea(a, i % 2);
		AAS_ShowAreaPolygons(a, i % 8, i % 3 == 0);
		aasworld.time += i % 2 ? 1 : 2;
		if (r() % 2) a = 1 + i % (aasworld.numareas - 1);
		/* before its first time it shows an empty reachability, which the C code can't draw either */
		AAS_ShowReachableAreas(a);
		if (aasworld.reachabilitysize > 1) AAS_ShowReachability(&aasworld.reachability[1 + r() % (aasworld.reachabilitysize - 1)]);
		if (i % 20 == 0) { AAS_ClearShownPolygons(); AAS_FloodAreas(p); }
		for (j = 0; j < 3; j++) dir[j] = rs(1);
		AAS_TestMovementPrediction(-1, p, dir);
		if (i % 10 == 9) block();
	}
	drawing = 0;
	done();
}

int main(int argc, char **argv) {
	botlib_import_t in;
	char sum[32];
	int i, *lump, calc = argc > 4, pads = argc == 4;
	byte head[12];
	if (argc < 3) return 1;
	dump = getenv("ORACLE_DUMP");
	verbose = getenv("ORACLE_VERBOSE") != NULL;
	map = argv[2];
	aasfile = slurp(argv[1], map, "aas", &aaslen);
	bspfile = slurp(argv[1], map, "bsp", &bsplen);
	lump = (int *)(bspfile + 8);
	entdata = calloc(1, lump[1] + 1);
	memcpy(entdata, bspfile + lump[0], lump[1]);
	if (calc && strchr(argv[4], 's')) strip();
	for (i = 8; i < 12; i++) head[i] = aasfile[i] ^ (byte)((i - 8) * 119);
	memset(&in, 0, sizeof(in));
	in.Print = I_Print;
	in.Trace = I_Trace;
	in.EntityTrace = I_EntityTrace;
	in.PointContents = I_PointContents;
	in.inPVS = I_inPVS;
	in.BSPEntityData = I_BSPEntityData;
	in.BSPModelMinsMaxsOrigin = I_ModelBounds;
	in.GetMemory = I_Get;
	in.FreeMemory = I_Free;
	in.AvailableMemory = I_AvailableMemory;
	in.HunkAlloc = I_Get;
	in.FS_FOpenFile = I_Open;
	in.FS_Read = I_Read;
	in.FS_Write = I_Write;
	in.FS_FCloseFile = I_Close;
	in.FS_Seek = I_Seek;
	in.DebugLineCreate = I_Line;
	in.DebugLineDelete = I_LineDelete;
	in.DebugLineShow = I_LineShow;
	in.DebugPolygonCreate = I_Poly;
	in.DebugPolygonDelete = I_LineDelete;
	GetBotLibAPI(BOTLIB_API_VERSION, &in);
	snprintf(sum, sizeof(sum), "%d", *(int *)(head + 8));
	LibVarSet("sv_mapChecksum", sum);
	if (calc) {
		if (strchr(argv[4], 'c')) LibVarSet("forceclustering", "1");
		if (strchr(argv[4], 'r')) LibVarSet("forcereachability", "1");
		if (strchr(argv[4], 'g')) LibVarSet("grapplereach", "1");
		if (strchr(argv[4], 'o')) LibVarSet("aasoptimize", "1");
	}
	AAS_Setup();
	if (AAS_LoadMap(map) != BLERR_NOERROR) { fprintf(stderr, "%s: can't load\n", map); return 1; }
	if (aasworld.numareas > 1 && (pads || (calc && strchr(argv[4], 'e')))) {
		makeentities();
		AAS_LoadMap(map);
		markareas();
	}
	for (i = 1; !aasworld.initialized; i++) AAS_StartFrame(i * 0.1f);
	if (calc) {
		char name[32];
		snprintf(name, sizeof(name), "calc-%s", argv[4]);
		if (getenv("ORACLE_FILE")) {
			FILE *f = fopen(getenv("ORACLE_FILE"), "wb");
			fwrite(outfile, 1, outlen, f);
			fclose(f);
		}
		begin(name);
		for (i = 0; i < outlen; i++) { vi(outfile[i]); if (i % 65536 == 65535) block(); }
		done();
		return 0;
	}
	if (pads) {
		if (aasworld.numareas > 1) do_pads();
		return 0;
	}
	do_bsp();
	do_point();
	do_trace();
	if (aasworld.numareas > 1) {
		do_area();
		do_route();
		do_predict();
		do_entity();
		do_move();
		do_debug();
	}
	return 0;
}

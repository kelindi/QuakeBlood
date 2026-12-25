/* Navigation that makes up its answers, so that the decision code can be compared call by call:
   every call mixes its number and arguments into one hash, and draws its answer from that hash.
   nav_tests.blood does the same. */
#include "oracle.h"

static unsigned long long h;
static float now;
static int loaded;

typedef struct { char *key, *value; } pair_t;
static struct { int numpairs; pair_t pairs[64]; } ents[512];
static int numents;

static void M(unsigned v) { h = (h ^ v) * 1099511628211ULL; }
static void F(float f) { M(bits(f)); }
static void V(const float *v) { if (v) { F(v[0]); F(v[1]); F(v[2]); } else { F(0); F(0); F(0); } }
static unsigned next(unsigned long long *s, unsigned n) { *s = *s * 6364136223846793005ULL + 1; return (unsigned) (*s >> 33) % n; }
static float nextf(unsigned long long *s, float lo, float hi) { return lo + (float) next(s, 4096) * (hi - lo) / 4096.0f; }
static unsigned draw(unsigned n) { return next(&h, n); }
static float drawf(float lo, float hi) { return nextf(&h, lo, hi); }

unsigned long long nav_digest(void) { return h; }

static char *quoted(char **p) {
	char *start = strchr(*p, '"') + 1, *end = strchr(start, '"');
	*end = 0;
	*p = end + 1;
	return start;
}
void nav_reset(unsigned seed, char *entities) {
	char *p = strdup(entities);
	h = seed;
	now = 0;
	loaded = 0;
	numents = 0;
	for (;;) {
		p += strcspn(p, "{\"}");
		if (!*p) break;
		if (*p == '{') { ents[numents++].numpairs = 0; p++; }
		else if (*p == '}') p++;
		else {
			pair_t *e = &ents[numents - 1].pairs[ents[numents - 1].numpairs++];
			e->key = quoted(&p);
			e->value = quoted(&p);
		}
	}
}

int AAS_Setup(void) { M(40); return draw(12) ? 0 : 3; }
int AAS_LoadMap(const char *name) { M(41); while (*name) M((unsigned char) *name++); loaded = draw(8) != 0; return loaded ? 0 : 3; }
int AAS_StartFrame(float time) { M(42); F(time); now = time; return 0; }
int AAS_UpdateEntity(int ent, bot_entitystate_t *state) {
	int i;
	M(43); M(ent);
	if (state) for (i = 0; i < sizeof *state; i++) M(((unsigned char *) state)[i]);
	return 0;
}
void AAS_Shutdown(void) { M(44); loaded = 0; }

float AAS_Time(void) { return now; }
int AAS_Loaded(void) { return loaded; }
int AAS_Initialized(void) { return loaded; }

int AAS_PointAreaNum(vec3_t p) { M(1); V(p); return draw(6) ? 1 + draw(49) : 0; }
int AAS_AreaReachability(int a) { M(2); M(a); return draw(5) ? 1 + draw(4) : 0; }
int AAS_AreaPresenceType(int a) { M(3); M(a); return draw(3) ? 6 : 4; }
int AAS_AreaLava(int a) { M(4); M(a); return draw(8) == 0; }
int AAS_AreaSlime(int a) { M(5); M(a); return draw(8) == 0; }
int AAS_AreaJumpPad(int a) { M(6); M(a); return draw(3) == 0; }
int AAS_AreaDoNotEnter(int a) { M(7); M(a); return draw(6) == 0; }
int AAS_AreaContentsTravelFlags(int a) { M(8); M(a); return draw(4) ? 2 : 1 << draw(27); }
int AAS_TravelFlagForType(int t) {
	static const int flags[20] = { TFL_INVALID, TFL_INVALID, TFL_WALK, TFL_CROUCH, TFL_BARRIERJUMP, TFL_JUMP, TFL_LADDER,
		TFL_WALKOFFLEDGE, TFL_SWIM, TFL_WATERJUMP, TFL_TELEPORT, TFL_ELEVATOR, TFL_ROCKETJUMP, TFL_BFGJUMP, TFL_GRAPPLEHOOK,
		TFL_DOUBLEJUMP, TFL_RAMPJUMP, TFL_STRAFEJUMP, TFL_JUMPPAD, TFL_FUNCBOB };
	int tfl = 0;
	if (t & TRAVELFLAG_NOTTEAM1) tfl |= TFL_NOTTEAM1;
	if (t & TRAVELFLAG_NOTTEAM2) tfl |= TFL_NOTTEAM2;
	t &= TRAVELTYPE_MASK;
	return tfl | (t < 20 ? flags[t] : TFL_INVALID);
}
int AAS_TraceAreas(vec3_t start, vec3_t end, int *areas, vec3_t *points, int max) {
	int i, n;
	M(10); V(start); V(end); M(max);
	n = draw(6);
	if (n > max) n = max;
	for (i = 0; i < n; i++) {
		vec3_t p;
		areas[i] = 1 + draw(49);
		p[0] = drawf(-200, 200); p[1] = drawf(-200, 200); p[2] = drawf(-50, 50);
		if (points) VectorCopy(p, points[i]);
	}
	return n;
}
int AAS_BestReachableArea(vec3_t origin, vec3_t mins, vec3_t maxs, vec3_t goal) {
	vec3_t at;
	int area;
	VectorCopy(origin, at);
	M(11); V(origin); V(mins); V(maxs);
	area = draw(8) ? 1 + draw(49) : 0;
	goal[0] = at[0] + drawf(-8, 8);
	goal[1] = at[1];
	goal[2] = at[2] + drawf(-8, 8);
	return area;
}
int AAS_BestReachableFromJumpPadArea(vec3_t origin, vec3_t mins, vec3_t maxs) {
	M(12); V(origin); V(mins); V(maxs);
	return draw(2) ? 1 + draw(49) : 0;
}
int AAS_NextAreaReachability(int a, int n) { M(13); M(a); M(n); return draw(3) ? 1 + draw(200) : 0; }
int AAS_NextModelReachability(int n, int model) { M(14); M(n); M(model); return draw(3) ? 1 + draw(200) : 0; }
void AAS_ReachabilityFromNum(int num, aas_reachability_t *r) {
	unsigned long long s = num;
	int i;
	M(15); M(num);
	memset(r, 0, sizeof *r);
	if (num <= 0) return;
	r->areanum = 1 + next(&s, 49);
	i = next(&s, 8);
	r->facenum = i | next(&s, 4) << 16;
	i = (int) next(&s, 200) - 100;
	r->edgenum = (unsigned) i << 16;
	i = (int) next(&s, 200) - 100;
	r->edgenum |= i & 0xffff;
	r->start[0] = nextf(&s, -100, 100);
	r->start[1] = nextf(&s, -100, 100);
	r->start[2] = nextf(&s, -40, 40);
	r->end[0] = r->start[0] + nextf(&s, -120, 120);
	r->end[1] = r->start[1] + nextf(&s, -120, 120);
	r->end[2] = r->start[2] + nextf(&s, -60, 60);
	r->traveltype = 2 + next(&s, 18);
	if (!next(&s, 16)) r->traveltype |= TRAVELFLAG_NOTTEAM1;
	r->traveltime = 1 + next(&s, 1000);
}
int AAS_AreaTravelTimeToGoalArea(int a, vec3_t origin, int goal, int tfl) {
	M(16); M(a); V(origin); M(goal); M(tfl);
	return draw(6) ? 1 + draw(2000) : 0;
}
int AAS_OnGround(vec3_t origin, int p, int e) { M(17); V(origin); M(p); M(e); return draw(4) != 0; }
int AAS_Swimming(vec3_t origin) { M(18); V(origin); return draw(5) == 0; }
int AAS_AgainstLadder(vec3_t origin) { M(19); V(origin); return draw(10) == 0; }
aas_trace_t AAS_TraceClientBBox(vec3_t start, vec3_t end, int p, int e) {
	aas_trace_t t;
	int i;
	M(20); V(start); V(end); M(p); M(e);
	memset(&t, 0, sizeof t);
	t.startsolid = draw(10) == 0;
	t.fraction = draw(2) ? 1 : drawf(0, 1);
	for (i = 0; i < 3; i++) t.endpos[i] = start[i] + t.fraction * (end[i] - start[i]);
	return t;
}
int AAS_PredictClientMovement(struct aas_clientmove_s *move, int ent, vec3_t origin, int p, int onground, vec3_t velocity,
	vec3_t cmdmove, int cmdframes, int maxframes, float frametime, int stopevent, int stoparea, int visualize) {
	M(21); M(ent); V(origin); M(p); M(onground != 0); V(velocity); V(cmdmove); M(cmdframes); M(maxframes); F(frametime); M(stopevent);
	memset(move, 0, sizeof *move);
	move->endpos[0] = origin[0] + drawf(-200, 200);
	move->endpos[1] = origin[1] + drawf(-200, 200);
	move->endpos[2] = origin[2] + drawf(-100, 50);
	move->velocity[0] = drawf(-300, 300);
	move->velocity[1] = drawf(-300, 300);
	move->velocity[2] = drawf(-300, 300);
	move->stopevent = draw(3) ? 1 << draw(13) & stopevent : 0;
	move->frames = draw(maxframes + 1);
	return qtrue;
}
void AAS_JumpReachRunStart(aas_reachability_t *r, vec3_t start) {
	M(22); V(r->start); V(r->end);
	start[0] = r->start[0] + drawf(-80, 80);
	start[1] = r->start[1] + drawf(-80, 80);
	start[2] = r->start[2];
}
int AAS_HorizontalVelocityForJump(float z, vec3_t start, vec3_t end, float *velocity) {
	int ok;
	M(23); F(z); V(start); V(end);
	ok = draw(4) != 0;
	*velocity = drawf(0, 400);
	return ok;
}
int AAS_DropToFloor(vec3_t origin, vec3_t mins, vec3_t maxs) {
	M(24); V(origin); V(mins); V(maxs);
	if (!draw(8)) return 0;
	origin[2] -= drawf(0, 20);
	return 1;
}
bsp_trace_t AAS_Trace(vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end, int ent, int mask) {
	bsp_trace_t t;
	int i;
	M(25); V(start); V(mins); V(maxs); V(end); M(ent); M(mask);
	memset(&t, 0, sizeof t);
	t.allsolid = draw(24) == 0;
	t.startsolid = draw(12) == 0;
	t.fraction = draw(2) ? 1 : drawf(0, 1);
	for (i = 0; i < 3; i++) t.endpos[i] = start[i] + t.fraction * (end[i] - start[i]);
	i = draw(4);
	t.ent = i == 0 ? 1023 : i == 1 ? 1022 : draw(64);
	return t;
}
static void Trace(bsp_trace_t *t, vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end, int ent, int mask) {
	*t = AAS_Trace(start, mins, maxs, end, ent, mask);
}
int AAS_PointContents(vec3_t p) { static const int c[4] = { 0, 8, 16, 32 }; M(26); V(p); return c[draw(4)]; }
void AAS_BSPModelMinsMaxsOrigin(int model, vec3_t angles, vec3_t mins, vec3_t maxs, vec3_t origin) {
	unsigned long long s = model;
	int i;
	M(27); M(model);
	for (i = 0; i < 3; i++) {
		float a = -(16 + (float) next(&s, 60)), b = 16 + (float) next(&s, 60);
		if (mins) mins[i] = a;
		if (maxs) maxs[i] = b;
		if (origin) origin[i] = 0;
	}
}
int AAS_NextEntity(int ent) { M(28); M(ent); ent += 1 + draw(3); return ent < 64 ? ent : 0; }
void AAS_EntityInfo(int ent, aas_entityinfo_t *info) {
	int i;
	vec3_t v;
	M(29); M(ent);
	memset(info, 0, sizeof *info);
	info->valid = 1;
	if (draw(2) && numents) {
		i = draw(numents);
		AAS_VectorForBSPEpairKey(i, "origin", v);
		info->origin[0] = v[0] + drawf(-20, 20);
		info->origin[1] = v[1];
		info->origin[2] = v[2];
	} else {
		info->origin[0] = drawf(-100, 100);
		info->origin[1] = drawf(-100, 100);
		info->origin[2] = drawf(-100, 100);
	}
	VectorCopy(info->origin, info->lastvisorigin);
	if (!draw(4)) info->lastvisorigin[0] += 1;
	info->ltime = now - drawf(0, 1);
	info->weapon = draw(3) ? draw(10) : 10;
}
int AAS_EntityType(int ent) { M(30); M(ent); return draw(5); }
int AAS_EntityModelindex(int ent) { M(31); M(ent); return draw(60); }
int AAS_EntityModelNum(int ent) { M(32); M(ent); return draw(8); }
int AAS_OriginOfMoverWithModelNum(int model, vec3_t origin) {
	M(33); M(model);
	if (!draw(6)) return 0;
	origin[0] = drawf(-60, 60);
	origin[1] = drawf(-60, 60);
	origin[2] = drawf(-60, 60);
	return 1;
}

int AAS_NextBSPEntity(int ent) { return ent + 1 < numents ? ent + 1 : 0; }
static char *value_of(int ent, char *key) {
	int i;
	for (i = 0; i < ents[ent].numpairs; i++) if (!strcmp(ents[ent].pairs[i].key, key)) return ents[ent].pairs[i].value;
	return NULL;
}
int AAS_ValueForBSPEpairKey(int ent, char *key, char *value, int size) {
	char *v = value_of(ent, key);
	value[0] = 0;
	if (!v) return 0;
	Q_strncpyz(value, v, size);
	return 1;
}
int AAS_VectorForBSPEpairKey(int ent, char *key, vec3_t v) {
	double x = 0, y = 0, z = 0;
	char *text = value_of(ent, key);
	VectorClear(v);
	if (!text) return 0;
	sscanf(text, "%lf %lf %lf", &x, &y, &z);
	v[0] = x; v[1] = y; v[2] = z;
	return 1;
}
int AAS_FloatForBSPEpairKey(int ent, char *key, float *f) { char *v = value_of(ent, key); *f = v ? atof(v) : 0; return v != NULL; }
int AAS_IntForBSPEpairKey(int ent, char *key, int *n) { char *v = value_of(ent, key); *n = v ? atoi(v) : 0; return v != NULL; }

void AAS_PresenceTypeBoundingBox(int p, vec3_t mins, vec3_t maxs) {
	VectorSet(mins, -15, -15, -24);
	VectorSet(maxs, 15, 15, p == PRESENCE_NORMAL ? 32 : 8);
}
void AAS_ProjectPointOntoVector(vec3_t point, vec3_t vStart, vec3_t vEnd, vec3_t vProj) {
	vec3_t pVec, vec;
	VectorSubtract(point, vStart, pVec);
	VectorSubtract(vEnd, vStart, vec);
	VectorNormalize(vec);
	VectorMA(vStart, DotProduct(pVec, vec), vec, vProj);
}

/* Only exported by the library; nothing here calls these. */
int AAS_PointReachabilityAreaIndex(vec3_t p) { abort(); }
int AAS_BBoxAreas(vec3_t a, vec3_t b, int *c, int d) { abort(); }
int AAS_AreaInfo(int a, aas_areainfo_t *i) { abort(); }
int AAS_EnableRoutingArea(int a, int b) { abort(); }
int AAS_PredictRoute(struct aas_predictroute_s *r, int a, vec3_t b, int c, int d, int e, int f, int g, int i, int j, int k) { abort(); }
int AAS_AlternativeRouteGoals(vec3_t a, int b, vec3_t c, int d, int e, aas_altroutegoal_t *f, int g, int i) { abort(); }

void nav_import(botlib_import_t *import) { import->Trace = Trace; }

/* Bots walking through real maps with the real navigation and collision code. Every frame each of
   four bots chooses goals, moves and is moved on by the navigation's own movement prediction. */
#include "oracle.h"
#include "be_aas_def.h"
#include "oracle_world.h"

#define WALKERS 4
#define FIRST_MOVER 16
#define FIRST_ITEM 100
#define FRAMES 150
#define PLAYER_MASK 0x2010001

typedef struct {
	int goals, moves, flags, until, teleported, crouched;
	vec3_t origin, velocity, view;
} walker_t;

static botlib_export_t *lib;
static walker_t walkers[WALKERS];
static int inventory[256], clocktick;
static bot_moveresult_t result;
static struct { int model, ent; float height; } movers[NUM_SOLIDS];
static int nummovers, numitems;
static struct { vec3_t origin; int model; } items[256];

static void Trace(bsp_trace_t *b, vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end, int pass, int mask);
static void fill(bsp_trace_t *b, trace_t *t) {
	memset(b, 0, sizeof *b);
	b->allsolid = t->allsolid;
	b->startsolid = t->startsolid;
	b->fraction = t->fraction;
	VectorCopy(t->endpos, b->endpos);
	b->plane.dist = t->plane.dist;
	VectorCopy(t->plane.normal, b->plane.normal);
	b->plane.signbits = t->plane.signbits;
	b->plane.type = t->plane.type;
	b->surface.flags = t->surfaceFlags;
	b->ent = t->entityNum;
}
static float zeros[3];
static void Trace(bsp_trace_t *b, vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end, int pass, int mask) {
	trace_t t;
	world_trace(&t, start, mins ? mins : zeros, maxs ? maxs : zeros, end, pass, mask);
	fill(b, &t);
}
static void EntityTrace(bsp_trace_t *b, vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end, int ent, int mask) {
	trace_t t;
	world_clip(ent, &t, start, mins ? mins : zeros, maxs ? maxs : zeros, end, mask);
	fill(b, &t);
}
static int InPVS(vec3_t a, vec3_t b) { return 1; }
static void ModelBounds(int model, vec3_t angles, vec3_t outmins, vec3_t outmaxs, vec3_t origin) {
	vec3_t mins, maxs;
	float max;
	world_bounds(model, mins, maxs);
	if (angles[0] || angles[1] || angles[2]) {
		max = RadiusFromBounds(mins, maxs);
		VectorSet(mins, -max, -max, -max);
		VectorSet(maxs, max, max, max);
	}
	if (outmins) VectorCopy(mins, outmins);
	if (outmaxs) VectorCopy(maxs, outmaxs);
	if (origin) VectorClear(origin);
}
/* What the routing caches leave of 48 MB, with sizes as the 32-bit engine has them. */
int AvailableMemory(void) {
	aas_routingcache_t *c;
	int bytes = 0;
	for (c = aasworld.oldestcache; c; c = c->time_next) bytes += 64 + (c->size - (int) sizeof(aas_routingcache_t));
	return 48 * 1024 * 1024 - bytes;
}
void PrintMemoryLabels(void) { }
void PrintUsedMemorySize(void) { }
static void *HunkAlloc(int size) { return calloc(1, size + 64); }
static int Line(void) { return 1; }
static void LineDelete(int n) { }
static void LineShow(int n, vec3_t a, vec3_t b, int c) { }
static int Polygon(int c, int n, vec3_t *p) { return 1; }

static void put_goal(bot_goal_t *g) {
	out(" %d %d %d %x %d", g->areanum, g->entitynum, g->number, g->flags, g->iteminfo);
	put_vec(g->origin); put_vec(g->mins); put_vec(g->maxs);
}

/* Movers go up and down by up to their height; items stay; now and then a grapple hook flies. */
static void entities(void) {
	bot_entitystate_t state;
	int i, phase;
	vec3_t mins, maxs;
	for (i = 0; i < nummovers; i++) {
		phase = (clocktick + i * 7) % 80;
		if (phase > 40) phase = 80 - phase;
		VectorSet(solids[movers[i].ent].origin, 0, 0, -movers[i].height * (float) phase / 40.0f);
		memset(&state, 0, sizeof state);
		state.type = 4;
		VectorCopy(solids[movers[i].ent].origin, state.origin);
		VectorCopy(state.origin, state.old_origin);
		world_bounds(movers[i].model, mins, maxs);
		VectorCopy(mins, state.mins);
		VectorCopy(maxs, state.maxs);
		state.solid = 3;
		state.modelindex = movers[i].model;
		out(" %d", lib->BotLibUpdateEntity(movers[i].ent, &state));
	}
	for (i = 0; i < WALKERS; i++) {
		memset(&state, 0, sizeof state);
		state.type = 1;
		VectorCopy(walkers[i].origin, state.origin);
		VectorCopy(walkers[i].origin, solids[i].origin);
		VectorCopy(solids[i].mins, state.mins);
		VectorCopy(solids[i].maxs, state.maxs);
		state.solid = 2;
		state.weapon = i;
		out(" %d", lib->BotLibUpdateEntity(i, &state));
	}
	if (clocktick % 10 == 0) for (i = 0; i < numitems; i++) {
		memset(&state, 0, sizeof state);
		state.type = 2;
		VectorCopy(items[i].origin, state.origin);
		VectorCopy(items[i].origin, state.old_origin);
		VectorSet(state.mins, -15, -15, -15);
		VectorSet(state.maxs, 15, 15, 15);
		state.solid = 1;
		state.modelindex = items[i].model;
		out(" %d", lib->BotLibUpdateEntity(FIRST_ITEM + i, (clocktick / 10 + i) % 5 ? &state : NULL));
	}
	if (clocktick % 16 == 0) {
		memset(&state, 0, sizeof state);
		state.type = 3;
		VectorCopy(walkers[0].origin, state.origin);
		state.weapon = 10;
		out(" %d", lib->BotLibUpdateEntity(90, clocktick % 32 ? &state : NULL));
	}
}

/* Puts a bot at the start of a random way of travelling, wanting its end, or in a random area. */
static void place(walker_t *w) {
	aas_reachability_t reach;
	bot_goal_t goal;
	int i, n, kind;
	w->until = clocktick + 20 + pick(30);
	VectorClear(w->velocity);
	VectorClear(w->view);
	lib->ai.BotEmptyGoalStack(w->goals);
	w->flags = pick(3) ? TFL_DEFAULT : 0x7fffffff;
	if (pick(3) && aasworld.reachabilitysize > 1) {
		n = 1 + pick(aasworld.reachabilitysize - 1);
		kind = 2 + pick(18);
		for (i = 1; i < aasworld.reachabilitysize; i++) {
			AAS_ReachabilityFromNum(n, &reach);
			if ((reach.traveltype & TRAVELTYPE_MASK) == kind) break;
			if (++n >= aasworld.reachabilitysize) n = 1;
		}
		AAS_ReachabilityFromNum(n, &reach);
		VectorCopy(reach.start, w->origin);
		if (pick(2)) { w->origin[0] += pickf(-60, 60); w->origin[1] += pickf(-60, 60); }
		memset(&goal, 0, sizeof goal);
		goal.areanum = reach.areanum;
		VectorCopy(reach.end, goal.origin);
		VectorSet(goal.mins, -8, -8, -8);
		VectorSet(goal.maxs, 8, 8, 8);
		lib->ai.BotPushGoal(w->goals, &goal);
		w->flags = 0x7fffffff;
		out("place %d %d", n, reach.traveltype);
	} else {
		n = 1 + pick(aasworld.numareas - 1);
		VectorCopy(aasworld.areas[n].center, w->origin);
		out("place in %d %d", n, AAS_DropToFloor(w->origin, zeros, zeros));
	}
	put_vec(w->origin);
	out("\n");
}

static void choose_goal(walker_t *w) {
	bot_goal_t g, top;
	int i;
	memset(&g, 0, sizeof g);
	memset(&top, 0, sizeof top);
	i = lib->ai.BotGetTopGoal(w->goals, &top);
	if (i && lib->ai.BotTouchingGoal(w->origin, &top)) {
		out(" touching");
		lib->ai.BotSetAvoidGoalTime(w->goals, top.number, -1);
		lib->ai.BotPopGoal(w->goals);
		i = lib->ai.BotGetTopGoal(w->goals, &top);
	}
	if (i && pick(12)) return;
	{ int k; for (k = 0; k < 256; k++) inventory[k] = pick(3) ? pick(100) : 0; }
	if (!i) out(" ltg %d", lib->ai.BotChooseLTGItem(w->goals, w->origin, inventory, w->flags));
	else out(" nbg %d", lib->ai.BotChooseNBGItem(w->goals, w->origin, inventory, w->flags, &top, pickf(100, 3000)));
	i = lib->ai.BotGetTopGoal(w->goals, &g);
	out(" %d", i);
	put_goal(&g);
}

/* The parts of the game's movement that the prediction leaves out. */
static void carry(walker_t *w) {
	aas_reachability_t reach;
	int area = AAS_PointAreaNum(w->origin), contents, n;
	if (!area) return;
	contents = aasworld.areasettings[area].contents;
	if (!(contents & (AREACONTENTS_TELEPORTER | AREACONTENTS_JUMPPAD))) return;
	for (n = AAS_NextAreaReachability(area, 0); n; n = AAS_NextAreaReachability(area, n)) {
		AAS_ReachabilityFromNum(n, &reach);
		if ((contents & AREACONTENTS_TELEPORTER) && (reach.traveltype & TRAVELTYPE_MASK) == TRAVEL_TELEPORT) {
			VectorCopy(reach.end, w->origin);
			VectorClear(w->velocity);
			w->teleported = 1;
			return;
		}
		if ((contents & AREACONTENTS_JUMPPAD) && (reach.traveltype & TRAVELTYPE_MASK) == TRAVEL_JUMPPAD) {
			w->velocity[0] = (reach.end[0] - reach.start[0]) * 0.5f;
			w->velocity[1] = (reach.end[1] - reach.start[1]) * 0.5f;
			w->velocity[2] = 700;
			return;
		}
	}
}

static void step(int client) {
	walker_t *w = &walkers[client];
	bot_initmove_t init;
	bot_goal_t g;
	bot_input_t in;
	aas_clientmove_t moved;
	vec3_t v, cmd;
	int i, ground, presence = w->crouched ? PRESENCE_CROUCH : PRESENCE_NORMAL;
	if (clocktick >= w->until) place(w);
	out("bot %d", client);
	choose_goal(w);
	ground = AAS_OnGround(w->origin, presence, client);
	memset(&init, 0, sizeof init);
	VectorCopy(w->origin, init.origin);
	VectorCopy(w->velocity, init.velocity);
	init.viewoffset[2] = w->crouched ? 12 : 26;
	init.entitynum = init.client = client;
	init.thinktime = 0.1f;
	init.presencetype = presence;
	VectorCopy(w->view, init.viewangles);
	init.or_moveflags = (ground ? MFL_ONGROUND : 0) | (w->teleported ? MFL_TELEPORTED : 0);
	if (!pick(30)) init.or_moveflags |= pick(2) ? MFL_WATERJUMP : MFL_WALK;
	if (!pick(30)) init.or_moveflags |= MFL_GRAPPLEPULL;
	w->teleported = 0;
	lib->ai.BotInitMoveState(w->moves, &init);
	if (!pick(60)) { VectorCopy(w->origin, v); v[0] += pickf(-100, 100); lib->ai.BotAddAvoidSpot(w->moves, v, pickf(20, 200), pick(3)); }
	i = lib->ai.BotGetTopGoal(w->goals, &g);
	lib->ai.BotMoveToGoal(&result, w->moves, i ? &g : NULL, w->flags);
	out(" result %d %d %d %d %d %x %d", result.failure, result.type, result.blocked, result.blockentity, result.traveltype, result.flags, result.weapon);
	put_vec(result.movedir); put_vec(result.ideal_viewangles);
	if (i && !pick(4)) {
		VectorClear(v);
		out(" view %d", lib->ai.BotMovementViewTarget(w->moves, &g, w->flags, pickf(50, 400), v));
		put_vec(v);
	}
	if (i && !pick(12)) {
		VectorClear(v);
		out(" seen %d", lib->ai.BotPredictVisiblePosition(w->origin, AAS_PointAreaNum(w->origin), &g, w->flags, v));
		put_vec(v);
	}
	if (!pick(10)) out(" at %d", lib->ai.BotReachabilityArea(w->origin, client));
	if (result.failure || result.blocked) {
		if (result.failure) lib->ai.BotResetAvoidReach(w->moves);
		VectorSet(v, pickf(-1, 1), pickf(-1, 1), 0);
		i = pick(3) ? MOVE_WALK : pick(2) ? MOVE_JUMP : MOVE_CROUCH;
		out(" aside %d", lib->ai.BotMoveInDirection(w->moves, v, 400, i));
	}
	if (result.flags & (MOVERESULT_MOVEMENTVIEW | MOVERESULT_MOVEMENTVIEWSET | MOVERESULT_SWIMVIEW)) VectorCopy(result.ideal_viewangles, w->view);
	memset(&in, 0, sizeof in);
	lib->ea.EA_GetInput(client, 0.1f, &in);
	lib->ea.EA_ResetInput(client);
	put_vec(in.dir);
	out(" %x %x %d", bits(in.speed), in.actionflags, in.weapon);
	put_vec(in.viewangles);
	VectorScale(in.dir, in.speed, cmd);
	w->crouched = (in.actionflags & ACTION_CROUCH) != 0;
	if (in.actionflags & (ACTION_JUMP | ACTION_MOVEUP)) cmd[2] = 400;
	if (w->crouched) cmd[2] = -400;
	memset(&moved, 0, sizeof moved);
	AAS_PredictClientMovement(&moved, client, w->origin, presence, ground, w->velocity, cmd, 1, 1, 0.1f, 0, 0, qfalse);
	VectorCopy(moved.endpos, w->origin);
	VectorCopy(moved.velocity, w->velocity);
	carry(w);
	out(" now");
	put_vec(w->origin); put_vec(w->velocity);
	out("\n");
	drain();
}

/* The solid movers of the map, and its items. */
static void find_entities(void) {
	static char *solid[] = { "func_plat", "func_bobbing", "func_door", "func_button", "func_train", "func_static" };
	char name[64], model[64];
	vec3_t mins, maxs;
	int e, i;
	memset(solids, 0, sizeof solids);
	for (i = 0; i < WALKERS; i++) {
		solids[i].contents = 0x2000000;
		VectorSet(solids[i].mins, -15, -15, -24);
		VectorSet(solids[i].maxs, 15, 15, 32);
	}
	for (e = AAS_NextBSPEntity(0); e; e = AAS_NextBSPEntity(e)) {
		if (!AAS_ValueForBSPEpairKey(e, "classname", name, sizeof name)) continue;
		for (i = 0; i < 6; i++) if (!strcmp(name, solid[i])) break;
		if (i < 6) {
			if (nummovers >= NUM_SOLIDS - FIRST_MOVER || !AAS_ValueForBSPEpairKey(e, "model", model, sizeof model) || model[0] != '*') continue;
			movers[nummovers].model = atoi(model + 1);
			movers[nummovers].ent = FIRST_MOVER + nummovers;
			world_bounds(movers[nummovers].model, mins, maxs);
			movers[nummovers].height = i < 2 ? maxs[2] - mins[2] : 0;
			solids[FIRST_MOVER + nummovers].contents = 1;
			solids[FIRST_MOVER + nummovers].model = movers[nummovers].model;
			nummovers++;
		} else if (numitems < 256 && AAS_VectorForBSPEpairKey(e, "origin", items[numitems].origin)) {
			if (!strncmp(name, "item_", 5) || !strncmp(name, "weapon_", 7) || !strncmp(name, "ammo_", 5)) items[numitems++].model = 1 + pick(51);
		}
	}
}

static void walk(char *path) {
	char name[64], text[16];
	int i, n;
	strcpy(name, path + 5);
	name[strlen(name) - 4] = 0;
	digest(1);
	n = world_load(va("maps/%s.bsp", name));
	pick_seed(n);
	oracle_srand(n);
	sprintf(text, "%d", n);
	lib->BotLibVarSet("sv_mapChecksum", text);
	lib->BotLibVarSet("maxclients", "16");
	lib->BotLibVarSet("g_gametype", strstr(name, "ctf") ? "4" : "0");
	lib->BotLibVarSet("itemconfig", "items.c");
	if (n & 1) lib->BotLibVarSet("offhandgrapple", "1");
	out("setup %d", lib->BotLibSetup());
	i = lib->BotLibLoadMap(name);
	out(" map %d\n", i);
	drain();
	if (i || aasworld.numareas < 2) { mark(name); return; }
	find_entities();
	for (i = 0; !AAS_Initialized() && i < 100000; i++) lib->BotLibStartFrame(i * 0.001f);
	for (i = 0; i < WALKERS; i++) {
		walkers[i].goals = lib->ai.BotAllocGoalState(i);
		walkers[i].moves = lib->ai.BotAllocMoveState();
		out("weights %d\n", lib->ai.BotLoadItemWeights(walkers[i].goals, i & 1 ? "bots/major_i.c" : "bots/sarge_i.c"));
	}
	for (clocktick = 0; clocktick < FRAMES; clocktick++) {
		out("frame %d %d", clocktick, lib->BotLibStartFrame(100 + clocktick * 0.1f));
		entities();
		if (clocktick % 5 == 0) lib->ai.BotUpdateEntityItems();
		out("\n");
		for (i = 0; i < WALKERS; i++) step(i);
	}
	mark(name);
}

void nav_import(botlib_import_t *import) {
	import->Trace = Trace;
	import->EntityTrace = EntityTrace;
	import->PointContents = world_contents;
	import->inPVS = InPVS;
	import->BSPEntityData = world_entities;
	import->BSPModelMinsMaxsOrigin = ModelBounds;
	import->GetMemory = HunkAlloc;
	import->FreeMemory = free;
	import->AvailableMemory = AvailableMemory;
	import->HunkAlloc = HunkAlloc;
	import->DebugLineCreate = Line;
	import->DebugLineDelete = LineDelete;
	import->DebugLineShow = LineShow;
	import->DebugPolygonCreate = Polygon;
	import->DebugPolygonDelete = LineDelete;
}

/* MAP picks one map. */
void run_maps(void) {
	botlib_import_t import = botimport;
	char *only = getenv("MAP"), path[64];
	int i;
	lib = GetBotLibAPI(BOTLIB_API_VERSION, &import);
	for (i = 0; i < numfiles; i++) {
		if (strncmp(files[i], "maps/", 5)) continue;
		if (only) { snprintf(path, sizeof path, "maps/%s.aas", only); if (strcmp(path, files[i])) continue; }
		isolated(walk, files[i]);
	}
}

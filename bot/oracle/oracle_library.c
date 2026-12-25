/* The whole library through its exported functions, on made-up navigation. Each line ends with
   the navigation's hash, which shows that the same questions were asked in the same order. */
#include "oracle.h"

static botlib_export_t *lib;
static int inventory[256];
static bot_moveresult_t result;

static void end(void) { out(" %llx\n", nav_digest()); drain(); }
static void put_goal(bot_goal_t *g) {
	out(" %d %d %d %x %d", g->areanum, g->entitynum, g->number, g->flags, g->iteminfo);
	put_vec(g->origin); put_vec(g->mins); put_vec(g->maxs);
}
static void pick_vec(float *v, float size) { v[0] = pickf(-size, size); v[1] = pickf(-size, size); v[2] = pickf(-size, size); }
static void pick_goal(bot_goal_t *g) {
	memset(g, 0, sizeof *g);
	pick_vec(g->origin, 150);
	g->areanum = pick(50);
	pick_vec(g->mins, 20);
	pick_vec(g->maxs, 20);
	g->entitynum = pick(4) ? pick(64) : 0;
	g->number = pick(90);
	g->flags = pick(8);
	g->iteminfo = pick(30);
}
static int pick_flags(void) { return pick(4) ? 0x7fffffff : TFL_DEFAULT; }

static void goal_call(int s) {
	static char *items[] = { "Rocket Launcher", "Armor", "Mega Health", "Quad Damage", "Red Flag", "5 Health", "rocket launcher", "nothing" };
	ai_export_t *ai = &lib->ai;
	bot_goal_t g, g2;
	vec3_t v;
	char name[64];
	int i;
	memset(&g, 0, sizeof g);
	switch (pick(24)) {
		case 0: ai->BotResetGoalState(s); break;
		case 1: ai->BotResetAvoidGoals(s); break;
		case 2: ai->BotRemoveFromAvoidGoals(s, pick(100)); break;
		case 3: case 4: pick_goal(&g); ai->BotPushGoal(s, &g); break;
		case 5: ai->BotPopGoal(s); break;
		case 6: ai->BotEmptyGoalStack(s); break;
		case 7: ai->BotDumpAvoidGoals(s); break;
		case 8: ai->BotDumpGoalStack(s); break;
		case 9: strcpy(name, "-"); ai->BotGoalName(pick(100), name, pick(2) ? 64 : 6); out(" %s", name); break;
		case 10: out(" %d", ai->BotGetTopGoal(s, &g)); put_goal(&g); break;
		case 11: out(" %d", ai->BotGetSecondGoal(s, &g)); put_goal(&g); break;
		case 12: case 13: case 14:
			for (i = 0; i < 256; i++) inventory[i] = pick(3) ? pick(100) : 0;
			pick_vec(v, 150);
			out(" %d", ai->BotChooseLTGItem(s, v, inventory, pick_flags()));
			ai->BotGetTopGoal(s, &g); put_goal(&g);
			break;
		case 15: case 16: case 17:
			for (i = 0; i < 256; i++) inventory[i] = pick(3) ? pick(100) : 0;
			pick_vec(v, 150);
			pick_goal(&g2);
			i = pick(3);
			out(" %d", ai->BotChooseNBGItem(s, v, inventory, pick_flags(), i ? &g2 : NULL, pickf(100, 3000)));
			ai->BotGetTopGoal(s, &g); put_goal(&g);
			break;
		case 18: pick_goal(&g); pick_vec(v, 60); VectorAdd(v, g.origin, v); out(" %d", ai->BotTouchingGoal(v, &g)); break;
		case 19: pick_goal(&g); pick_vec(v, 150); out(" %d", ai->BotItemGoalInVisButNotVisible(pick(8), v, v, &g)); break;
		case 20: i = pick(2) ? -1 : pick(60); out(" %d", ai->BotGetLevelItemGoal(i, items[pick(8)], &g)); put_goal(&g); break;
		case 21:
			i = (int) pick(6) - 1;
			out(" %d", ai->BotGetNextCampSpotGoal(i, &g)); put_goal(&g);
			out(" %d", ai->BotGetMapLocationGoal(pick(2) ? "Red Base" : "The Pit", &g)); put_goal(&g);
			break;
		case 22: i = pick(100); out(" %x", bits(ai->BotAvoidGoalTime(s, i))); break;
		case 23: i = pick(100); ai->BotSetAvoidGoalTime(s, i, pick(3) ? pickf(0, 40) : -1); break;
	}
}

static void put_input(int client) {
	bot_input_t in;
	memset(&in, 0, sizeof in);
	lib->ea.EA_GetInput(client, 0.1f, &in);
	put_vec(in.dir);
	out(" %x %x %d", bits(in.speed), in.actionflags, in.weapon);
	put_vec(in.viewangles);
	lib->ea.EA_ResetInput(client);
}
static void put_result(void) {
	out(" %d %d %d %d %d %x %d", result.failure, result.type, result.blocked, result.blockentity, result.traveltype, result.flags, result.weapon);
	put_vec(result.movedir); put_vec(result.ideal_viewangles);
}

static void move_call(int s, int client) {
	static const int kinds[4] = { MFL_TELEPORTED, MFL_WATERJUMP, MFL_WALK, MFL_GRAPPLEPULL };
	ai_export_t *ai = &lib->ai;
	bot_initmove_t init;
	bot_goal_t g;
	vec3_t v;
	int i;
	switch (pick(16)) {
		case 0: if (pick(4) == 0) ai->BotResetMoveState(s); break;
		case 1: pick_vec(v, 150); i = pick(3); ai->BotAddAvoidSpot(s, v, pickf(0, 200), i); break;
		case 2: ai->BotResetAvoidReach(s); break;
		case 3: ai->BotResetLastAvoidReach(s); break;
		case 4: pick_vec(v, 150); out(" %d", ai->BotReachabilityArea(v, client)); break;
		case 5: pick_goal(&g); pick_vec(v, 100); i = pick_flags(); out(" %d", ai->BotMovementViewTarget(s, pick(9) ? &g : NULL, i, pickf(50, 400), v)); put_vec(v); break;
		case 6: {
			vec3_t target = { 0, 0, 0 };
			pick_goal(&g); pick_vec(v, 150); i = pick(50);
			out(" %d", ai->BotPredictVisiblePosition(v, i, pick(9) ? &g : NULL, pick_flags(), target)); put_vec(target);
			break;
		}
		case 7: case 8:
			pick_vec(v, 1);
			i = pick(8);
			out(" %d", ai->BotMoveInDirection(s, v, pickf(0, 500), i));
			put_input(client);
			break;
		default:
			memset(&init, 0, sizeof init);
			pick_vec(init.origin, 100);
			pick_vec(init.velocity, 300);
			init.viewoffset[2] = 26;
			init.entitynum = init.client = client;
			init.thinktime = 0.1f;
			init.presencetype = pick(3) ? PRESENCE_NORMAL : PRESENCE_CROUCH;
			pick_vec(init.viewangles, 180);
			init.or_moveflags = pick(5) ? pick(2) ? MFL_ONGROUND : 0 : kinds[pick(4)];
			ai->BotInitMoveState(s, &init);
			pick_goal(&g);
			i = pick_flags();
			ai->BotMoveToGoal(&result, s, pick(40) ? &g : NULL, i);
			put_result();
			put_input(client);
	}
}

/* One game: setup, a map, frames of random calls, shutdown. */
static void game(int number, char *entities) {
	int goals[4], moves[4], i, k, n;
	char text[16];
	bot_entitystate_t state;
	pick_seed(number);
	oracle_srand(number);
	nav_reset(number, entities);
	memset(&result, 0, sizeof result);
	out("%d", lib->BotLibStartFrame(1)); out(" %d", lib->BotLibLoadMap("early"));
	out(" %d", lib->BotLibUpdateEntity(1, NULL)); out(" %d", lib->BotLibShutdown());
	end();
	sprintf(text, "%d", number % 8);
	lib->BotLibVarSet("g_gametype", text);
	lib->BotLibVarSet("bot_developer", number % 3 ? "1" : "0");
	lib->BotLibVarSet("log", number % 2 ? "1" : "0");
	lib->BotLibVarSet("maxclients", "16");
	if (number % 5 == 0) lib->BotLibVarSet("max_levelitems", "20");
	if (number % 4 == 0) lib->BotLibVarSet("offhandgrapple", "1");
	if (number % 7 == 0) { lib->BotLibVarSet("sv_step", "24"); lib->BotLibVarSet("sv_maxbarrier", "50"); lib->BotLibVarSet("sv_gravity", "600"); }
	if (number % 6 == 0) { lib->BotLibVarSet("cmd_grappleon", "hook"); lib->BotLibVarSet("cmd_grappleoff", "unhook"); lib->BotLibVarSet("weapindex_grapple", "3"); lib->BotLibVarSet("entitytypemissile", "2"); }
	lib->BotLibVarSet("itemconfig", number % 9 == 4 ? "none.c" : "items.c");
	i = lib->BotLibSetup();
	out("setup %d", i);
	end();
	if (i) return;
	out("map %d", lib->BotLibLoadMap("some_map"));
	end();
	for (i = 0; i < 4; i++) {
		goals[i] = lib->ai.BotAllocGoalState(i);
		moves[i] = lib->ai.BotAllocMoveState();
		n = lib->ai.BotLoadItemWeights(goals[i], number % 10 == 3 && i == 1 ? "bots/none_i.c" : i & 1 ? "bots/major_i.c" : "bots/sarge_i.c");
		out("bot %d %d %d", goals[i], moves[i], n);
		end();
	}
	for (n = 0; n < 60; n++) {
		out("frame %d", lib->BotLibStartFrame(n * 1.7f));
		memset(&state, 0, sizeof state);
		state.type = pick(5); pick_vec(state.origin, 100); state.modelindex = pick(50);
		out(" %d", lib->BotLibUpdateEntity(pick(1030), pick(4) ? &state : NULL));
		if (n % 3 == 0) lib->ai.BotUpdateEntityItems();
		if (n == 30) { lib->ai.BotMutateGoalFuzzyLogic(goals[0], 1); lib->ai.BotInterbreedGoalFuzzyLogic(goals[0], goals[2], goals[2]); lib->ai.BotSaveGoalFuzzyLogic(goals[0], "x"); }
		if (n == 40) lib->ai.BotInitLevelItems();
		end();
		for (k = 0; k < 24; k++) {
			i = pick(4);
			if (pick(3)) { out("move"); move_call(moves[i], i); }
			else { out("goal"); goal_call(goals[i]); }
			end();
		}
	}
	lib->ai.BotFreeGoalState(goals[1]); lib->ai.BotFreeGoalState(goals[1]); lib->ai.BotFreeGoalState(0); lib->ai.BotFreeGoalState(99);
	lib->ai.BotFreeMoveState(moves[1]); lib->ai.BotFreeMoveState(moves[1]); lib->ai.BotFreeMoveState(0); lib->ai.BotFreeMoveState(99);
	lib->ai.BotPopGoal(goals[1]); lib->ai.BotResetAvoidReach(moves[1]);
	for (i = 0; i < 66; i++) { k = lib->ai.BotAllocGoalState(1); out("%d ", k); k = lib->ai.BotAllocMoveState(); out("%d ", k); }
	end();
	lib->BotLibVarGet("sv_step", text, 2);
	out("shutdown %s %d %d", text, lib->Test(0, NULL, NULL, NULL), lib->PC_LoadSourceHandle("edge/basic.txt"));
	out(" %d", lib->BotLibShutdown());
	out(" %d", lib->PC_FreeSourceHandle(1));
	end();
}

#define GROUP 20

static void games(char *first) {
	char name[32], *entities = NULL;
	int i, n = atoi(first);
	remove("botlib.log");
	for (i = 0; i < numcases; i++) if (!strcmp(cases[i], "entities")) entities = casetext[i];
	for (i = n; i < n + GROUP; i++) {
		sprintf(name, "game %d", i);
		game(i, entities);
		mark(name);
	}
}

/* Games run in groups, each in a process of its own because the memory is never freed.
   GAMES picks one group by its first game. */
void run_library(void) {
	botlib_import_t import = botimport;
	char first[16], *only = getenv("GAMES");
	int i;
	lib = GetBotLibAPI(BOTLIB_API_VERSION, &import);
	digest(1);
	for (i = 1; i <= 200; i += GROUP) {
		sprintf(first, "%d", i);
		if (!only || !strcmp(only, first)) isolated(games, first);
	}
}

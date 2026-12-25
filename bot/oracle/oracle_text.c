/* Library variables, struct layouts, elementary actions, genetic selection, the log, characters,
   weights and weapons. */
#include "oracle.h"

static void put_bytes(const void *p, int n) {
	const unsigned char *b = p;
	while (n--) out("%02x", *b++);
	out("\n");
}

static void variables(void) {
	static char *values[] = { "", "0", "1", "-3.25abc", "1e5", ".5", "-.75", "+2", "12.", "abc", "1.2.3", "00012.50",
		"16777217", "123456789.123456789", " 5", "-", ".", "0.1", 0 };
	int i;
	for (i = 0; values[i]; i++) {
		LibVarSet("x", values[i]);
		out("V %x %x %d", bits(LibVarGetValue("x")), bits(LibVarValue("X", "7")), LibVarChanged("x"));
		LibVarSetNotModified("x");
		out(" %d %s\n", LibVarChanged("x"), LibVarGetString("x"));
	}
	out("V %x [%s] %d\n", bits(LibVarGetValue("none")), LibVarGetString("none"), LibVarChanged("none"));
	out("V %x %s\n", bits(LibVarValue("made", "2.5")), LibVarString("made", "9"));
	LibVarDeAllocAll();
	out("V [%s]\n", LibVarGetString("made"));
}

static void layouts(void) {
	static unsigned char raw[2048];
	int i;
	for (i = 0; i < sizeof raw; i++) raw[i] = i * 7 + i / 256 + 1;
#define PAD(type) { type t; memcpy(&t, raw, sizeof t); out(#type " %d\n", (int) sizeof t); }
	PAD(bot_goal_t) PAD(bot_moveresult_t) PAD(bot_initmove_t) PAD(bot_input_t) PAD(bot_match_t) PAD(pc_token_t)
	PAD(weaponinfo_t) PAD(projectileinfo_t) PAD(bot_entitystate_t)
#define AT(type, field) out(#type "." #field " %d\n", (int) offsetof(type, field));
	AT(bot_goal_t, origin) AT(bot_goal_t, areanum) AT(bot_goal_t, mins) AT(bot_goal_t, maxs) AT(bot_goal_t, entitynum)
	AT(bot_goal_t, number) AT(bot_goal_t, flags) AT(bot_goal_t, iteminfo)
	AT(bot_moveresult_t, failure) AT(bot_moveresult_t, type) AT(bot_moveresult_t, blocked) AT(bot_moveresult_t, blockentity)
	AT(bot_moveresult_t, traveltype) AT(bot_moveresult_t, flags) AT(bot_moveresult_t, weapon) AT(bot_moveresult_t, movedir)
	AT(bot_moveresult_t, ideal_viewangles)
	AT(bot_initmove_t, origin) AT(bot_initmove_t, velocity) AT(bot_initmove_t, viewoffset) AT(bot_initmove_t, entitynum)
	AT(bot_initmove_t, client) AT(bot_initmove_t, thinktime) AT(bot_initmove_t, presencetype) AT(bot_initmove_t, viewangles)
	AT(bot_initmove_t, or_moveflags)
	AT(bot_input_t, thinktime) AT(bot_input_t, dir) AT(bot_input_t, speed) AT(bot_input_t, viewangles)
	AT(bot_input_t, actionflags) AT(bot_input_t, weapon)
	AT(bot_match_t, string) AT(bot_match_t, type) AT(bot_match_t, subtype) AT(bot_match_t, variables[0].offset)
	AT(bot_match_t, variables[0].length) AT(bot_match_t, variables[1].offset)
	AT(bot_consolemessage_t, handle) AT(bot_consolemessage_t, time) AT(bot_consolemessage_t, type) AT(bot_consolemessage_t, message)
	AT(pc_token_t, type) AT(pc_token_t, subtype) AT(pc_token_t, intvalue) AT(pc_token_t, floatvalue) AT(pc_token_t, string)
	AT(weaponinfo_t, valid) AT(weaponinfo_t, number) AT(weaponinfo_t, name) AT(weaponinfo_t, model) AT(weaponinfo_t, level)
	AT(weaponinfo_t, weaponindex) AT(weaponinfo_t, flags) AT(weaponinfo_t, projectile) AT(weaponinfo_t, numprojectiles)
	AT(weaponinfo_t, hspread) AT(weaponinfo_t, vspread) AT(weaponinfo_t, speed) AT(weaponinfo_t, acceleration)
	AT(weaponinfo_t, recoil) AT(weaponinfo_t, offset) AT(weaponinfo_t, angleoffset) AT(weaponinfo_t, extrazvelocity)
	AT(weaponinfo_t, ammoamount) AT(weaponinfo_t, ammoindex) AT(weaponinfo_t, activate) AT(weaponinfo_t, reload)
	AT(weaponinfo_t, spinup) AT(weaponinfo_t, spindown) AT(weaponinfo_t, proj)
	AT(projectileinfo_t, name) AT(projectileinfo_t, model) AT(projectileinfo_t, flags) AT(projectileinfo_t, gravity)
	AT(projectileinfo_t, damage) AT(projectileinfo_t, radius) AT(projectileinfo_t, visdamage) AT(projectileinfo_t, damagetype)
	AT(projectileinfo_t, healthinc) AT(projectileinfo_t, push) AT(projectileinfo_t, detonation) AT(projectileinfo_t, bounce)
	AT(projectileinfo_t, bouncefric) AT(projectileinfo_t, bouncestop)
}

static void actions(void) {
	int i, c;
	vec3_t v;
	bot_input_t in;
	pick_seed(5);
	EA_Setup();
	for (i = 0; i < 3000; i++) {
		c = pick(8);
		switch (pick(26)) {
			case 0: EA_Action(c, 1 << pick(20)); break;
			case 1: EA_Gesture(c); break;
			case 2: EA_Talk(c); break;
			case 3: EA_Attack(c); break;
			case 4: EA_Use(c); break;
			case 5: EA_Respawn(c); break;
			case 6: EA_Crouch(c); break;
			case 7: EA_MoveUp(c); break;
			case 8: EA_MoveDown(c); break;
			case 9: EA_MoveForward(c); break;
			case 10: EA_MoveBack(c); break;
			case 11: EA_MoveLeft(c); break;
			case 12: EA_MoveRight(c); break;
			case 13: EA_SelectWeapon(c, pick(12)); break;
			case 14: case 15: EA_Jump(c); break;
			case 16: case 17: EA_DelayedJump(c); break;
			case 18: v[0] = pickf(-1, 1); v[1] = pickf(-1, 1); v[2] = pickf(-1, 1); EA_Move(c, v, pickf(-600, 600)); break;
			case 19: v[0] = pickf(-90, 90); v[1] = pickf(-180, 180); v[2] = pickf(-1, 1); EA_View(c, v); break;
			case 20: case 21: EA_ResetInput(c); break;
			case 22: EA_EndRegular(c, 0.1f); break;
			case 23: EA_Walk(c); break;
			default: EA_GetInput(c, pickf(0, 0.2f), &in); out("I %d ", c); put_bytes(&in, sizeof in);
		}
	}
	mark("actions");
	EA_Say(1, "hello"); EA_SayTeam(2, "team"); EA_Command(3, "kill now"); EA_Tell(4, 5, "text"); EA_UseItem(1, "item");
	EA_DropItem(1, "item"); EA_UseInv(1, "item"); EA_DropInv(1, "item");
	drain();
	mark("commands");
	EA_Shutdown();
}

static void genetic(void) {
	static float ranks[300];
	int i, j, n, a, b, c, ok;
	pick_seed(6);
	for (i = 0; i < 1000; i++) {
		n = pick(12);
		if (i == 500) n = 257;
		for (j = 0; j < n; j++) ranks[j] = pick(4) ? pick(5) ? pickf(0, 5) : 0 : -1;
		ok = GeneticParentsAndChildSelection(n, ranks, &a, &b, &c);
		out("G %d %d %d %d\n", ok, a, b, c);
		drain();
	}
	mark("genetic");
}

static void logs(void) {
	Log_Open("botlib.log");
	Log_Write("not open");
	drain();
	LibVarSet("log", "1");
	Log_Open("");
	Log_Open("botlib.log");
	Log_Open("botlib.log");
	Log_Write("one %d", 1);
	botlibglobals.time = 3725.678f;
	Log_WriteTimeStamped("stamped %s", "text");
	botlibglobals.time = 7.05f;
	Log_WriteTimeStamped("again");
	drain();
	Log_Close();
	Log_Write("closed");
	Log_Shutdown();
	drain();
	LibVarDeAllocAll();
}

void run_basics(void) {
	variables();
	layouts();
	logs();
	digest(1);
	mark("begin");
	actions();
	genetic();
}

void run_characters(void) {
	static float skills[] = { 1, 2, 3.5f, 4, 4.7f, 5, 0, 9 };
	char text[64];
	int reload, i, j, k, h;
	digest(1);
	for (reload = 0; reload < 2; reload++) {
		LibVarSet("bot_reloadcharacters", reload ? "1" : "0");
		for (i = 0; i <= numfiles; i++) {
			char *name = i < numfiles ? files[i] : "botfiles/bots/none_c.c";
			if (!ends_with(name, "_c.c")) continue;
			for (j = 0; j < 8; j++) {
				h = BotLoadCharacter(name + 9, skills[j]);
				out("H %d\n", h);
				drain();
				if (!h) continue;
				for (k = -1; k < 82; k++) {
					strcpy(text, "-");
					out("K %x", bits(Characteristic_Float(h, k)));
					out(" %x", bits(Characteristic_BFloat(h, k, 0.25f, 0.75f)));
					out(" %d", Characteristic_Integer(h, k));
					out(" %d ", Characteristic_BInteger(h, k, 1, 3));
					Characteristic_String(h, k, text, sizeof text);
					put_text(text);
					out("\n");
				}
				out("K %x %d\n", bits(Characteristic_BFloat(h, 3, 1, 0)), Characteristic_BInteger(h, 3, 1, 0));
				drain();
				if (reload) BotFreeCharacter(h);
				drain();
			}
			mark(name);
		}
		BotShutdownCharacters();
	}
	out("K %x %x\n", bits(Characteristic_Float(0, 1)), bits(Characteristic_Float(65, 1)));
	BotFreeCharacter(0); BotFreeCharacter(9);
	drain();
	mark("handles");
}

static int inventory[256];
static void random_inventory(void) {
	int i;
	for (i = 0; i < 256; i++) inventory[i] = pick(4) ? pick(200) : 0;
}
static void weigh(weightconfig_t *c) {
	int i, k;
	for (k = 0; k < 4; k++) {
		random_inventory();
		for (i = 0; i < c->numweights; i++) {
			out("W %x", bits(FuzzyWeight(inventory, c, i)));
			out(" %x\n", bits(FuzzyWeightUndecided(inventory, c, i)));
		}
	}
}
static void write_out(weightconfig_t *c) {
	static char text[1 << 20];
	FILE *fp;
	WriteWeightConfig("weights.tmp", c);
	fp = fopen("weights.tmp", "rb");
	text[fread(text, 1, sizeof text - 1, fp)] = 0;
	fclose(fp);
	put_text(text);
	out("\n");
}
/* Everything there is to do with a weight file. */
void test_weights(weightconfig_t *c) {
	int i;
	for (i = 0; i < c->numweights; i++) out("N %s %d\n", c->weights[i].name, FindFuzzyWeight(c, c->weights[i].name));
	out("N %d\n", FindFuzzyWeight(c, "nothing"));
	weigh(c);
	write_out(c);
	for (i = 0; i < 5; i++) EvolveWeightConfig(c);
	weigh(c);
	write_out(c);
	if (c->numweights) {
		ScaleWeight(c, c->weights[0].name, 0.3f);
		ScaleWeight(c, c->weights[c->numweights - 1].name, 1.5f);
		ScaleWeight(c, "nothing", 1);
	}
	ScaleFuzzyBalanceRange(c, 0.5f);
	write_out(c);
	ScaleFuzzyBalanceRange(c, 3);
	write_out(c);
}

void run_weights(void) {
	weightconfig_t *c, *first = NULL, *second = NULL;
	int i;
	digest(1);
	pick_seed(7);
	oracle_srand(7);
	for (i = 0; i <= numfiles; i++) {
		char *name = i < numfiles ? files[i] : "botfiles/none_i.c";
		if (!ends_with(name, "_i.c") && !ends_with(name, "_w.c")) continue;
		c = ReadWeightConfig(name + 9);
		drain();
		if (c) test_weights(c);
		if (c && first) {
			InterbreedWeightConfigs(first, second, c);
			write_out(c);
		}
		if (c) { first = second; second = c; }
		drain();
		mark(name);
	}
	out("%d %d %d\n", ReadWeightConfig("bots/default_i.c") == NULL, first != NULL, second != NULL);
	LibVarSet("bot_reloadcharacters", "1");
	c = ReadWeightConfig("bots/default_i.c");
	if (c) { write_out(c); FreeWeightConfig(c); }
	c = ReadWeightConfig("bots/default_w.c");
	if (c) { write_out(c); FreeWeightConfig(c); }
	drain();
	mark("reload");
	BotShutdownWeights();
}

void test_weapons(void) {
	static char text[1 << 20];
	weaponinfo_t info;
	FILE *fp;
	int i, h = BotAllocWeaponState();
	for (i = -1; i < 40; i++) {
		/* one past the end is let through, and reads other memory */
		if (i == (int) LibVarGetValue("max_weaponinfo")) continue;
		memset(&info, 0, sizeof info);
		BotGetWeaponInfo(h, i, &info);
		drain();
		out("X %d ", i);
		put_bytes(&info, sizeof info);
	}
	fp = fopen("weapons.tmp", "wb");
	oracle_write_weapons(fp);
	fclose(fp);
	fp = fopen("weapons.tmp", "rb");
	text[fread(text, 1, sizeof text - 1, fp)] = 0;
	fclose(fp);
	put_text(text);
	out("\n");
	BotFreeWeaponState(h);
}

void run_weapons(void) {
	int i, j, h;
	digest(1);
	pick_seed(8);
	out("%d\n", BotSetupWeaponAI());
	drain();
	test_weapons();
	mark("infos");
	for (i = 0; i <= numfiles; i++) {
		char *name = i < numfiles ? files[i] : "botfiles/none_w.c";
		if (!ends_with(name, "_w.c")) continue;
		h = BotAllocWeaponState();
		out("H %d", h);
		out(" %d\n", BotLoadWeaponWeights(h, name + 9));
		for (j = 0; j < 20; j++) {
			random_inventory();
			out("B %d\n", BotChooseBestFightWeapon(h, inventory));
		}
		if (i % 3 == 0) BotFreeWeaponState(h);
		BotResetWeaponState(h);
		drain();
		mark(name);
	}
	for (i = 0; i < 70; i++) out("%d ", BotAllocWeaponState());
	BotFreeWeaponState(0); BotFreeWeaponState(65); BotFreeWeaponState(3); BotFreeWeaponState(3);
	out("%d %d\n", BotChooseBestFightWeapon(3, inventory), BotLoadWeaponWeights(3, "bots/default_w.c"));
	drain();
	BotShutdownWeaponAI();
	drain();
	mark("handles");
}

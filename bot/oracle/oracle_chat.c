/* Chat files, replies, matches and console messages, and the hand-written files of cases.txt. */
#include "oracle.h"

void test_weights(weightconfig_t *c);
void test_weapons(void);

static char *message[200];
static int nummessages;
static char *variable[8];

static char *case_text(char *name) {
	int i;
	for (i = 0; i < numcases; i++) if (!strcmp(cases[i], name)) return casetext[i];
	abort();
}
static void read_messages(void) {
	char *p = strtok(strdup(case_text("messages")), "\n");
	for (nummessages = 0; p; p = strtok(NULL, "\n")) message[nummessages++] = p;
}
static void pick_variables(void) {
	static char *names[] = { "Sarge", "the big gun", "", "someone else", "a", "Rocket Launcher", "oa_dm1", "[clan] X" };
	int i;
	for (i = 0; i < 8; i++) variable[i] = pick(4) ? names[pick(8)] : NULL;
}
static void initial_chat(int s, char *type) {
	pick_variables();
	BotInitialChat(s, type, 1 << pick(5), variable[0], variable[1], variable[2], variable[3], variable[4], variable[5], variable[6], variable[7]);
}
/* What the state is about to say, one way or another. */
static void said(int s) {
	char text[256];
	out("N %d ", BotChatLength(s));
	if (pick(2)) BotEnterChat(s, pick(8), pick(4));
	else {
		strcpy(text, "-");
		BotGetChatMessage(s, text, pick(3) ? 256 : 10);
		put_text(text);
	}
	out("\n");
	drain();
}
static void replies(int s, int first, int step) {
	int i;
	for (i = first; i < nummessages; i += step) {
		pick_variables();
		out("R %d\n", BotReplyChat(s, message[i], 1 << pick(5), 1 << pick(5), variable[0], variable[1], variable[2], variable[3],
			variable[4], variable[5], variable[6], variable[7]));
		said(s);
	}
}
static void find_match(char *text, unsigned context) {
	static bot_match_t m;
	char part[256];
	int i;
	out("M %d", BotFindMatch(text, &m, context));
	out(" %d %d ", m.type, m.subtype);
	put_text(m.string);
	for (i = 0; i < 8; i++) {
		out(" %d", m.variables[i].offset);
		if (m.variables[i].offset >= 0) out(":%d", m.variables[i].length);
	}
	for (i = -1; i < 9; i++) {
		BotMatchVariable(&m, i, part, i & 1 ? 256 : 5);
		out("|");
		put_text(part);
	}
	out("\n");
}
static void texts(void) {
	char text[1024];
	int i, k;
	for (i = 0; i < nummessages; i++) {
		for (k = 0; k < 12; k++) find_match(message[i], k == 0 ? 0xffffffff : 1u << k);
		for (k = 0; k < 7; k++) {
			strcpy(text, message[i]);
			BotReplaceSynonyms(text, k == 0 ? 0xffffffff : 1u << (k - 1));
			put_text(text);
			out("\n");
		}
		strcpy(text, message[i]);
		UnifyWhiteSpaces(text);
		put_text(text);
		out(" %d %d\n", StringContains(message[i], message[(i * 7 + 3) % nummessages], 0), StringContains(message[i], "The", i & 1));
	}
	drain();
}
/* The names after each `word "` in a chat file. */
static int names_after(char *text, char *word, char names[][64]) {
	int n = 0, i;
	while ((text = strstr(text, word)) && n < 100) {
		text += strlen(word);
		for (i = 0; text[i] && text[i] != '"' && i < 63; i++) names[n][i] = text[i];
		names[n++][i] = 0;
	}
	return n;
}
static char *read_file(char *name) {
	fileHandle_t f;
	int n = botimport.FS_FOpenFile(name, &f, FS_READ);
	char *text = calloc(1, n + 1);
	botimport.FS_Read(text, n, f);
	botimport.FS_FCloseFile(f);
	return text;
}

static void console(int a, int b) {
	bot_consolemessage_t m;
	int i, s;
	for (i = 0; i < 1500; i++) {
		s = pick(2) ? a : b;
		if (pick(20) == 0) AAS_StartFrame(i * 0.05f);
		switch (pick(5)) {
			case 0: case 1: BotQueueConsoleMessage(s, pick(3), message[pick(nummessages)]); break;
			case 2: BotRemoveConsoleMessage(s, pick(i + 1)); break;
			case 3:
				if (!BotNextConsoleMessage(s, &m)) break;
				out("Q %d %x %d ", m.handle, bits(m.time), m.type);
				put_text(m.message);
				out("\n");
				if (pick(2)) BotRemoveConsoleMessage(s, m.handle);
				break;
			case 4: out("Q %d\n", BotNumConsoleMessages(s));
		}
		drain();
	}
}

void run_chat(void) {
	static char chats[100][64], types[100][64];
	char *text;
	int i, j, k, s = 0, last = 0;
	digest(1);
	read_messages();
	pick_seed(9);
	oracle_srand(9);
	nav_reset(9, "");
	LibVarSet("log", "1");
	Log_Open("botlib.log");
	botDeveloper = 1;
	LibVarSet("max_messages", "100");
	out("%d\n", BotSetupChatAI());
	drain();
	mark("setup");
	oracle_dump_chat(0);
	drain();
	mark("dump");
	texts();
	mark("texts");
	for (i = 0; i <= numfiles; i++) {
		char *name = i < numfiles ? files[i] : "botfiles/bots/none_t.c";
		if (!ends_with(name, "_t.c")) continue;
		last = s;
		s = BotAllocChatState();
		text = i < numfiles ? read_file(name) : "";
		if (!names_after(text, "chat \"", chats)) strcpy(chats[0], "none");
		out("H %d", s);
		out(" %d", BotLoadChatFile(s, name + 9, "nobody"));
		out(" %d\n", BotLoadChatFile(s, name + 9, chats[0]));
		drain();
		BotSetChatGender(s, pick(4));
		BotSetChatName(s, "Tester", s);
		if (i % 5 == 0) oracle_dump_chat(s);
		k = names_after(text, "type \"", types);
		for (j = 0; j < k; j++) {
			AAS_StartFrame(i * 10 + j * 0.25f);
			out("Y %s %d\n", types[j], BotNumInitialChats(s, types[j]));
			initial_chat(s, types[j]);
			said(s);
			initial_chat(s, types[j]);
			said(s);
		}
		initial_chat(s, "no_such_type");
		said(s);
		replies(s, i % 4, 4);
		mark(name);
	}
	console(last, s);
	mark("console");
	LibVarSet("bot_testrchat", "1");
	replies(s, 0, 3);
	LibVarSet("bot_testichat", "1");
	replies(s, 1, 9);
	for (j = 0; j < 12; j++) { initial_chat(s, types[0]); said(s); }
	BotResetChatAI();
	mark("test");
	for (i = 0; i < 70; i++) out("%d ", BotAllocChatState());
	BotFreeChatState(s); BotFreeChatState(s); BotFreeChatState(0); BotFreeChatState(70);
	out("%d %d\n", BotNumConsoleMessages(s), BotChatLength(s));
	drain();
	BotShutdownChatAI();
	mark("end");
}

/* Every kind of field that a structure can have. */
#define OUTER 316
static fielddef_t inner_fields[] = {
	{ "ic", 0, FT_CHAR }, { "ii", 4, FT_INT }, { "if", 8, FT_FLOAT }, { NULL }
};
static structdef_t inner = { 12, inner_fields };
static fielddef_t outer_fields[] = {
	{ "c", 0, FT_CHAR }, { "uc", 1, FT_CHAR | FT_UNSIGNED }, { "cb", 2, FT_CHAR | FT_BOUNDED, 0, -5, 5 },
	{ "ca", 4, FT_CHAR | FT_ARRAY, 4 }, { "i", 8, FT_INT }, { "ui", 12, FT_INT | FT_UNSIGNED },
	{ "ib", 16, FT_INT | FT_BOUNDED, 0, 10.5f, 20 }, { "f", 20, FT_FLOAT }, { "fb", 24, FT_FLOAT | FT_BOUNDED, 0, 0.5f, 1.5f },
	{ "s", 28, FT_STRING }, { "sa", 108, FT_STRING | FT_ARRAY, 2 }, { "in", 268, FT_STRUCT, 0, 0, 0, &inner },
	{ "ina", 280, FT_STRUCT | FT_ARRAY, 2, 0, 0, &inner }, { "bug", 0, FT_STRUCT }, { "fa", 304, FT_FLOAT | FT_ARRAY, 3 }, { NULL }
};
static structdef_t outer = { OUTER, outer_fields };
static void structure(char *name) {
	static char text[1 << 16];
	unsigned char data[OUTER];
	source_t *s;
	FILE *fp;
	int i;
	memset(data, 0, sizeof data);
	PC_SetBaseFolder("botfiles");
	s = LoadSourceFile(name);
	out("%d\n", ReadStructure(s, &outer, (char *) data));
	drain();
	for (i = 0; i < OUTER; i++) out("%02x", data[i]);
	out("\n");
	outer_fields[13].name = NULL;	/* C can't write one without a definition */
	fp = fopen("struct.tmp", "wb");
	WriteStructure(fp, &outer, (char *) data);
	fclose(fp);
	fp = fopen("struct.tmp", "rb");
	text[fread(text, 1, sizeof text - 1, fp)] = 0;
	fclose(fp);
	put_text(text);
	out("\n");
}

/* A hand-written file, read by the part of the library that its folder names. */
static void run_case(char *path) {
	char *name = path + 9;
	int h, k;
	read_messages();
	pick_seed(10);
	oracle_srand(10);
	nav_reset(10, "");
	LibVarSet("log", "1");
	Log_Open("botlib.log");
	botDeveloper = 1;
	drain();
	if (!strncmp(name, "chat/", 5)) {
		static char *files[] = { "synfile", "rndfile", "matchfile", "rchatfile" };
		static char *begins[] = { "chat/syn", "chat/rnd", "chat/match", "chat/rchat" };
		for (k = 0; k < 4; k++) LibVarSet(files[k], strncmp(name, begins[k], strlen(begins[k])) ? "chat/none.c" : name);
		if (strstr(name, "full")) { LibVarSet("synfile", "chat/syn_full.c"); LibVarSet("rndfile", "chat/rnd_full.c"); }
		if (strstr(name, "quiet")) LibVarSet("nochat", "1");
		out("%d\n", BotSetupChatAI());
		drain();
		oracle_dump_chat(0);
		drain();
		h = BotAllocChatState();
		if (!strncmp(name, "chat/init", 9)) {
			out("%d\n", BotLoadChatFile(h, name, "tester"));
			drain();
			BotSetChatName(h, "Tester", 1);
			BotSetChatGender(h, 1);
			oracle_dump_chat(h);
			drain();
			for (k = 0; k < 12; k++) { initial_chat(h, k & 1 ? "greet" : "taunt"); said(h); }
		}
		if (strstr(name, "full")) { BotSetChatName(h, "Tester", 1); BotSetChatGender(h, 2); replies(h, 0, 1); texts(); }
		BotShutdownChatAI();
	} else if (!strncmp(name, "weight/", 7)) {
		weightconfig_t *c = ReadWeightConfig(name);
		drain();
		if (c) test_weights(c);
	} else if (!strncmp(name, "weapon/", 7)) {
		LibVarSet("weaponconfig", name);
		LibVarSet("max_weaponinfo", strstr(name, "few") ? "2" : strstr(name, "minus") ? "-5" : "32");
		LibVarSet("max_projectileinfo", strstr(name, "few") ? "2" : strstr(name, "minus") ? "-5" : "32");
		h = BotSetupWeaponAI();
		out("%d\n", h);
		drain();
		if (!h) test_weapons();
		BotShutdownWeaponAI();
	} else if (!strncmp(name, "struct/", 7)) {
		structure(name);
	} else if (!strncmp(name, "item/", 5)) {
		LibVarSet("itemconfig", name);
		LibVarSet("max_iteminfo", strstr(name, "few") ? "2" : strstr(name, "minus") ? "-5" : "256");
		out("%d\n", BotSetupGoalAI());
	} else if (!strncmp(name, "char/", 5)) {
		for (k = 1; k < 6; k += 2) {
			h = BotLoadCharacter(name, k);
			out("%d\n", h);
			drain();
			if (h) out("%x %d\n", bits(Characteristic_Float(h, 1)), Characteristic_Integer(h, 2));
			drain();
		}
		BotShutdownCharacters();
	}
	drain();
	mark(name);
}

void run_cases(void) {
	int i;
	digest(1);
	for (i = 0; i < numcases; i++) {
		if (strncmp(cases[i], "botfiles/", 9)) continue;
		isolated(run_case, cases[i]);
	}
}

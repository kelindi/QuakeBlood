/* Every token of sample and hand-written script files, with the messages in between. */
#include "oracle.h"

static void put_token(char kind, token_t *t) {
	drain();
	out("%c %d %d %u %x %d %d ", kind, t->type, t->subtype, (unsigned) t->intvalue, bits(t->floatvalue), t->line, t->linescrossed);
	put_text(t->string);
	out("\n");
}
static void dump_source(source_t *source) {
	token_t token;
	memset(&token, 0, sizeof token);
	while (PC_ReadToken(source, &token)) put_token('T', &token);
	drain();
	FreeSource(source);
}
static void dump(char *folder, char *name) {
	source_t *source;
	PC_SetBaseFolder(folder);
	out("F %s\n", name);
	source = LoadSourceFile(name);
	if (source) dump_source(source);
	else out("missing\n");
}

void run_scripts(void) {
	int i;
	digest(1);
	for (i = 0; i < numfiles; i++) {
		if (!strncmp(files[i], "botfiles/", 9)) dump("botfiles", files[i] + 9);
		else dump("", files[i]);
		mark(files[i]);
	}
}

static void handles(void) {
	char name[1024];
	int h[70], i, line, ret;
	pc_token_t t;
	for (i = 0; i < 65; i++) h[i] = PC_LoadSourceHandle("edge/basic.txt");
	out("H %d %d %d %d\n", h[0], h[62], h[63], h[64]);
	for (i = 0; i < 6; i++) {
		ret = PC_ReadTokenHandle(h[1], &t);
		PC_SourceFileAndLine(h[1], name, &line);
		out("R %d %d %d %d %x %s %d ", ret, t.type, t.subtype, t.intvalue, bits(t.floatvalue), name, line);
		put_text(t.string);
		out("\n");
	}
	for (i = 0; i < 65; i++) out("%d", PC_FreeSourceHandle(h[i]));
	out(" %d %d\n", PC_FreeSourceHandle(1), PC_ReadTokenHandle(1, &t));
	out("H %d\n", PC_LoadSourceHandle("edge/nothing.txt"));
	PC_AddGlobalDefine("ONE 11");
	PC_AddGlobalDefine("ONE 12");
	PC_AddGlobalDefine("TWICE(x) x x");
	out("D %d", PC_AddGlobalDefine("5"));
	out(" %d\n", PC_AddGlobalDefine(""));
	dump("edge", "globals.txt");
	out("D %d", PC_RemoveGlobalDefine("ONE"));
	out(" %d\n", PC_RemoveGlobalDefine("NONE"));
	dump("edge", "globals.txt");
	PC_LoadSourceHandle("edge/basic.txt");
	PC_CheckOpenSourceHandles();
	drain();
}

/* What no caller in the library uses, but a program built on the reader can. */
static void extras(void) {
	static char text[] = "__LINE__ __FILE__\n__DATE__ __TIME__ __LINE__\n#ifdef __TIME__\nyes\n#endif\n#undef __DATE__\nmore\n"
		"#include \"one.txt\"\n#include <one.txt>\n#define __LINE__ 5\nafter";
	static char words[] = "a b { c 12 \"d\" stop 1.5 0x10 7 name";
	source_t *source = LoadSourceMemory(text, strlen(text), "memory");
	token_t t;
	PC_AddBuiltinDefines(source);
	PC_SetIncludePath(source, "edge/inc");
	PC_SetBaseFolder("");
	dump_source(source);
	source = LoadSourceMemory(words, strlen(words), "words");
	memset(&t, 0, sizeof t);
	out("%d", PC_CheckTokenString(source, "a"));
	out("%d", PC_CheckTokenString(source, "a"));
	out("%d", PC_SkipUntilString(source, "{"));
	out("%d", PC_CheckTokenType(source, TT_NUMBER, 0, &t));
	out("%d", PC_CheckTokenType(source, TT_NAME, 0, &t));
	out("%d", PC_CheckTokenType(source, TT_NUMBER, TT_FLOAT, &t));
	out("%d", PC_ExpectTokenType(source, TT_NUMBER, TT_INTEGER, &t));
	out("%d\n", PC_SkipUntilString(source, "stop"));
	put_token('T', &t);
	out("%d", PC_ExpectTokenType(source, TT_NUMBER, TT_INTEGER, &t));
	out("%d", PC_ExpectTokenType(source, TT_NUMBER, TT_DECIMAL | TT_INTEGER, &t));
	out("%d", PC_ExpectTokenType(source, TT_STRING, 0, &t));
	out("%d", PC_ExpectTokenString(source, "word"));
	out("%d", PC_ExpectTokenString(source, "word"));
	out("%d", PC_ExpectAnyToken(source, &t));
	PC_UnreadLastToken(source);
	out("%d\n", PC_ExpectAnyToken(source, &t));
	put_token('T', &t);
	FreeSource(source);
}

static void dump_edge(char *name) { dump("edge", name); }

void run_edge(void) {
	static char *edge[] = { "basic.txt", "numbers.txt", "strings.txt", "macros.txt", "conditions.txt", "expressions.txt",
		"includes.txt", 0 };
	char name[64];
	int i;
	for (i = 0; edge[i]; i++) isolated(dump_edge, edge[i]);
	/* one mistake per file: errors end the reading */
	for (i = 1; i <= 60; i++) {
		sprintf(name, "bad%d.txt", i);
		isolated(dump_edge, name);
	}
	handles();
	extras();
}

/* Stands in for the server side of botlib: files, printing, memory and random numbers. */
#include <stdarg.h>
#include <signal.h>
#include <unistd.h>
#include <sys/wait.h>
#include "oracle.h"

static const char *roots[2];
int numfiles, numcases;
char *files[1000], *cases[1000], *casetext[1000];

#undef rand
#undef srand
#undef ctime
static unsigned long long seed;
void oracle_srand(unsigned s) { seed = s - 1; }
int oracle_rand(void) { seed = 6364136223846793005ULL * seed + 1; return seed >> 33; }
char *oracle_ctime(const time_t *t) { return strdup("Tue Dec 22 21:04:05 2026\n"); }

static unsigned long long picks;
void pick_seed(unsigned s) { picks = s; }
unsigned pick(unsigned n) { picks = 6364136223846793005ULL * picks + 1; return (unsigned) (picks >> 33) % n; }
float pickf(float lo, float hi) { return lo + (float) pick(4096) * (hi - lo) / 4096.0f; }

unsigned bits(float f) { unsigned u; memcpy(&u, &f, 4); return u; }

static int digesting, lines;
static unsigned long long hash = 14695981039346656037ULL;
static void emit(char c) {
	hash = (hash ^ (unsigned char) c) * 1099511628211ULL;
	if (c == '\n') lines++;
	if (!digesting) putchar(c);
}
void out(const char *fmt, ...) {
	static char text[1 << 20];
	char *p;
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(text, sizeof text, fmt, ap);
	va_end(ap);
	for (p = text; *p; p++) emit(*p);
}
void digest(int on) { digesting = on && !getenv("FULL"); }
void mark(const char *name) {
	if (digesting) printf("%s %d %llx\n", name, lines, hash);
	else if (getenv("FULL")) printf("== %s\n", name);
	lines = 0;
	hash = 14695981039346656037ULL;
}

void put_text(const char *s) {
	for (; *s; s++) {
		unsigned char c = *s;
		if (c < 32 || c > 126 || c == '\\') out("\\%02x", c);
		else out("%c", c);
	}
}
void put_vec(const float *v) { out(" %x %x %x", bits(v[0]), bits(v[1]), bits(v[2])); }

static char *printed[100000], *commanded[1000];
static int numprinted, numcommanded;
static long logged;

static void QDECL Print(int type, char *fmt, ...) {
	static char text[1 << 16];
	va_list ap;
	int n = sprintf(text, "%d ", type);
	va_start(ap, fmt);
	vsnprintf(text + n, sizeof text - n, fmt, ap);
	va_end(ap);
	/* The port's navigation hands over its messages after the call, so this one comes later. */
	if (!strcmp(text + n, "trigger_push start solid\n")) return;
	if (!strncmp(text + n, "Opened log", 10)) logged = 0;
	printed[numprinted++] = strdup(text);
}
static void ClientCommand(int client, char *command) {
	char *text = malloc(strlen(command) + 20);
	sprintf(text, "%d %s", client, command);
	commanded[numcommanded++] = text;
}
void drain(void) {
	FILE *fp;
	int i;
	for (i = 0; i < numprinted; i++) { out("P "); put_text(printed[i]); out("\n"); free(printed[i]); }
	for (i = 0; i < numcommanded; i++) { out("C "); put_text(commanded[i]); out("\n"); free(commanded[i]); }
	numprinted = numcommanded = 0;
	Log_Flush();
	if ((fp = fopen("botlib.log", "rb"))) {
		static char text[1 << 22];
		fseek(fp, logged, SEEK_SET);
		i = fread(text, 1, sizeof text - 1, fp);
		text[i] = 0;
		logged += i;
		if (i) { out("L "); put_text(text); out("\n"); }
		fclose(fp);
	}
}

typedef struct { char *data; int size, at; } open_file_t;
static open_file_t open_files[64];

char *load_file(const char *path, int *size) {
	char full[2048];
	int i, r;
	for (i = 0; i < numcases; i++) if (!strcmp(cases[i], path)) { *size = strlen(casetext[i]); return strdup(casetext[i]); }
	for (r = 0; r < 2; r++) {
		FILE *fp;
		char *data;
		snprintf(full, sizeof full, "%s/%s", roots[r], path);
		fp = fopen(full, "rb");
		if (!fp || !path[0]) continue;
		fseek(fp, 0, SEEK_END);
		*size = ftell(fp);
		if (*size < 0 || *size > 1 << 24) continue;
		fseek(fp, 0, SEEK_SET);
		data = calloc(1, *size + 1);
		*size = fread(data, 1, *size, fp);
		fclose(fp);
		return data;
	}
	return NULL;
}
static int FS_Open(const char *path, fileHandle_t *f, fsMode_t mode) {
	int i, size;
	char *data = load_file(path, &size);
	*f = 0;
	if (!data) return -1;
	for (i = 1; open_files[i].data; i++) ;
	open_files[i].data = data;
	open_files[i].size = size;
	open_files[i].at = 0;
	*f = i;
	return size;
}
static int FS_ReadFile(void *b, int n, fileHandle_t f) {
	if (n > open_files[f].size - open_files[f].at) n = open_files[f].size - open_files[f].at;
	memcpy(b, open_files[f].data + open_files[f].at, n);
	open_files[f].at += n;
	return n;
}
static void FS_Close(fileHandle_t f) { free(open_files[f].data); open_files[f].data = NULL; }

void *GetMemory(unsigned long size) { return calloc(1, size); }
void *GetClearedMemory(unsigned long size) { return calloc(1, size); }
void *GetHunkMemory(unsigned long size) { return calloc(1, size); }
void *GetClearedHunkMemory(unsigned long size) { return calloc(1, size); }
#ifdef MAPS
void FreeMemory(void *p) { free(p); }
#else
void FreeMemory(void *p) { }
#endif
void QDECL Com_Error(int level, const char *fmt, ...) { printf("Com_Error %s\n", fmt); exit(1); }
void QDECL Com_Printf(const char *fmt, ...) { }

char *Cvar_VariableString(const char *name) { return ""; }
char *FS_BuildOSPath(const char *base, const char *game, const char *path) { return strdup(path); }

int ends_with(const char *s, const char *end) { return strlen(s) >= strlen(end) && !strcmp(s + strlen(s) - strlen(end), end); }

/* "=== name" starts a file; it ends before the line end in front of the next one. */
static void read_cases(void) {
	int size;
	char *p = load_file("cases.txt", &size);
	while (p && (p = strstr(p, "=== "))) {
		char *name = p + 4, *text = strchr(name, '\n'), *next;
		*text++ = 0;
		cases[numcases] = name;
		casetext[numcases++] = text;
		next = strstr(text, "\n=== ");
		if (next) *next++ = 0;
		p = next;
	}
}
static void read_files(void) {
	int size;
	char *p = strtok(load_file("files.lst", &size), "\n");
	for (; p; p = strtok(NULL, "\n")) files[numfiles++] = p;
}

/* Runs f in a process of its own, because the C code crashes on some of the wrong files. */
void isolated(void (*f)(char *), char *arg) {
	int status = 0, pid;
	fflush(stdout);
	pid = fork();
	if (!pid) { alarm(60); f(arg); fflush(stdout); _exit(0); }
	waitpid(pid, &status, 0);
	if (status) printf("crash %s\n", arg);
}

void nav_import(botlib_import_t *import);

int main(int argc, char **argv) {
	botlib_import_t import;
	memset(&import, 0, sizeof import);
	roots[0] = argv[2];
	roots[1] = argv[3];
	import.Print = Print;
	import.FS_FOpenFile = FS_Open;
	import.FS_Read = FS_ReadFile;
	import.FS_FCloseFile = FS_Close;
	import.BotClientCommand = ClientCommand;
	nav_import(&import);
	GetBotLibAPI(BOTLIB_API_VERSION, &import);
	botlibglobals.maxclients = 64;
	botlibglobals.maxentities = 1024;
	read_files();
	read_cases();
	remove("botlib.log");
	oracle_srand(1);
#ifdef MAPS
	run_maps();
#else
	if (!strcmp(argv[1], "scripts")) run_scripts();
	else if (!strcmp(argv[1], "edge")) run_edge();
	else if (!strcmp(argv[1], "basics")) run_basics();
	else if (!strcmp(argv[1], "characters")) run_characters();
	else if (!strcmp(argv[1], "weights")) run_weights();
	else if (!strcmp(argv[1], "weapons")) run_weapons();
	else if (!strcmp(argv[1], "chat")) run_chat();
	else if (!strcmp(argv[1], "cases")) run_cases();
	else if (!strcmp(argv[1], "library")) run_library();
	else return 1;
#endif
	return 0;
}

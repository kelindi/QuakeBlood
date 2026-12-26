/* A small server world for oracle_maps.c: the real collision code with movers and boxes in it. */
#include "../qcommon/cm_local.h"
#include "oracle_world.h"

char *load_file(const char *path, int *size);

static struct { char name[32]; cvar_t v; } cvars[16];
cvar_t *Cvar_Get(const char *name, const char *value, int flags) {
	int i;
	for (i = 0; cvars[i].name[0]; i++) if (!strcmp(cvars[i].name, name)) return &cvars[i].v;
	strcpy(cvars[i].name, name);
	cvars[i].v.value = atof(value);
	cvars[i].v.integer = atoi(value);
	return &cvars[i].v;
}
/* One block, as in the engine: submodels keep their lists as offsets from others. */
static byte hunk[256 << 20] __attribute__((aligned(32)));
static size_t used;
void *Hunk_Alloc(int size, ha_pref p) {
	void *at = hunk + used;
	used += ((size_t) size + 31) & ~(size_t) 31;
	if (used > sizeof hunk) exit(5);
	return at;
}
void *Z_Malloc(int size) { return calloc(1, size); }
void Z_Free(void *p) { free(p); }
void QDECL Com_DPrintf(const char *fmt, ...) { }
void BotDrawDebugPolygons(void (*draw)(int, int, float *), int value) { }
long FS_ReadFile(const char *path, void **buf) {
	int size;
	*buf = load_file(path, &size);
	return *buf ? size : -1;
}
void FS_FreeFile(void *b) { free(b); }

box_t solids[NUM_SOLIDS];

int world_load(const char *name) {
	int checksum;
	CM_LoadMap(name, qfalse, &checksum);
	return checksum;
}
char *world_entities(void) { return CM_EntityString(); }
void world_bounds(int model, vec3_t mins, vec3_t maxs) { CM_ModelBounds(CM_InlineModel(model), mins, maxs); }

static clipHandle_t shape(box_t *s) { return s->model ? CM_InlineModel(s->model) : CM_TempBoxModel(s->mins, s->maxs, qfalse); }

/* SV_ClipToEntity */
void world_clip(int n, trace_t *t, vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end, int mask) {
	box_t *s = &solids[n];
	memset(t, 0, sizeof *t);
	t->fraction = 1;
	VectorCopy(end, t->endpos);
	t->entityNum = ENTITYNUM_NONE;
	if (n < 0 || n >= NUM_SOLIDS || !s->contents || !(s->contents & mask)) return;
	CM_TransformedBoxTrace(t, start, end, mins, maxs, shape(s), mask, s->origin, vec3_origin, qfalse);
	if (t->fraction < 1) t->entityNum = n;
	else t->entityNum = ENTITYNUM_NONE;
}
/* SV_Trace, trying the solids in order instead of by area. */
void world_trace(trace_t *t, vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end, int pass, int mask) {
	trace_t one;
	int i, solid;
	CM_BoxTrace(t, start, end, mins, maxs, 0, mask, qfalse);
	t->entityNum = t->fraction != 1 ? ENTITYNUM_WORLD : ENTITYNUM_NONE;
	if (t->fraction == 0) return;
	for (i = 0; i < NUM_SOLIDS && !t->allsolid; i++) {
		if (i == pass || !solids[i].contents) continue;
		world_clip(i, &one, start, mins, maxs, end, mask);
		if (one.allsolid) { t->allsolid = qtrue; one.entityNum = i; }
		else if (one.startsolid) { t->startsolid = qtrue; one.entityNum = i; }
		if (one.fraction < t->fraction) {
			solid = t->startsolid;
			*t = one;
			t->startsolid |= solid;
		}
	}
}
int world_contents(vec3_t p) {
	int i, c = CM_PointContents(p, 0);
	for (i = 0; i < NUM_SOLIDS; i++) if (solids[i].contents) c |= CM_TransformedPointContents(p, shape(&solids[i]), solids[i].origin, vec3_origin);
	return c;
}

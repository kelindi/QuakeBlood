#include "../qcommon/q_shared.h"

/* Something solid that moves: an inline model of the map, or a box when model is 0. */
typedef struct { int contents, model; vec3_t origin, mins, maxs; } box_t;
#define NUM_SOLIDS 64
extern box_t solids[NUM_SOLIDS];

/* Loads a map and returns its checksum. */
int world_load(const char *name);
char *world_entities(void);
void world_bounds(int model, vec3_t mins, vec3_t maxs);
void world_clip(int n, trace_t *t, vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end, int mask);
void world_trace(trace_t *t, vec3_t start, vec3_t mins, vec3_t maxs, vec3_t end, int pass, int mask);
int world_contents(vec3_t p);

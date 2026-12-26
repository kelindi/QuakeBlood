// Stands between the stock engine and its renderer: writes down what is drawn, and passes everything on.
#include "qcommon/q_shared.h"
#include "renderercommon/tr_public.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
static refexport_t real, mine; static FILE *out; static int scenes;
static void words(const char *kind, const void *p, int n) { const int *w = p; if (scenes > 260) return; fprintf(out, "%s", kind); for (int i = 0; i < n; i++) fprintf(out, " %d", w[i]); fputc('\n', out); }
static void entity(const refEntity_t *e) { words("E", e, sizeof *e / 4); real.AddRefEntityToScene(e); }
static void light(const vec3_t o, float i, float r, float g, float b) { float v[7] = { o[0], o[1], o[2], i, r, g, b }; words("L", v, 7); real.AddLightToScene(o, i, r, g, b); }
static void poly(qhandle_t s, int n, const polyVert_t *v, int count) { int k[3] = { s, n, count }; words("P", k, 3); real.AddPolyToScene(s, n, v, count); }
static void scene(const refdef_t *d) { words("S", d, 19); scenes++; fflush(out); real.RenderScene(d); }
Q_EXPORT refexport_t *QDECL GetRefAPI(int version, refimport_t *ri) {
	void *lib = dlopen("./renderer_opengl2.dylib", RTLD_NOW); if (!lib) { fprintf(stderr, "%s\n", dlerror()); return 0; }
	refexport_t *(*get)(int, refimport_t *) = dlsym(lib, "GetRefAPI"); refexport_t *r = get(version, ri); if (!r) return 0;
	real = mine = *r; if (!out) out = fopen(getenv("DRAWN") ? getenv("DRAWN") : "drawn.txt", "w");
	mine.AddRefEntityToScene = entity; mine.AddLightToScene = light; mine.AddPolyToScene = poly; mine.RenderScene = scene; return &mine; }

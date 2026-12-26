// Runs the engine's own tr_shader.c over the game's scripts and prints what every shader became.
// Built and run by build.sh. The output is compared by registry_tests.blood.
#include "tr_shader.c"
#include <dirent.h>
#include <unistd.h>
#include <stdarg.h>

trGlobals_t tr;
backEndState_t backEnd;
glconfig_t glConfig;
refimport_t ri;
shaderCommands_t tess;
glRefConfig_t glRefConfig;
glstate_t glState;
static backEndData_t empty_commands;
backEndData_t *backEndData = &empty_commands;

static const char *root, *extra;
static int verbose;
static image_t *images[8192];
static int image_count;

static void q_printf(int level, const char *fmt, ...) {
	if (!verbose) return;
	va_list a; va_start(a, fmt); vfprintf(stderr, fmt, a); va_end(a);
}
static void __attribute__((noreturn)) q_error(int level, const char *fmt, ...) {
	va_list a; va_start(a, fmt); vfprintf(stderr, fmt, a); va_end(a); exit(1);
}
void Com_Printf(const char *fmt, ...) {}
void Com_Error(int code, const char *fmt, ...) { fprintf(stderr, "Com_Error %s\n", fmt); exit(1); }
static void *q_alloc(int size, ha_pref pref) { return calloc(1, size + 16); }

static int by_name(const void *a, const void *b) { return strcmp(*(char **)a, *(char **)b); }
static char **q_list(const char *dir, const char *ext, int *count) {
	static char *names[256];
	const char *dirs[2] = {va("%s/scripts", root), 0};
	char path[1024];
	int n = 0;
	strcpy(path, dirs[0]);
	DIR *d = opendir(path);
	for (struct dirent *e; (e = readdir(d));) {
		size_t len = strlen(e->d_name);
		if (len > 7 && !strcmp(e->d_name + len - 7, ".shader")) names[n++] = strdup(e->d_name);
	}
	closedir(d);
	qsort(names, n, sizeof(char *), by_name);
	names[n++] = "torture.shader";
	*count = n;
	return names;
}
static void q_free_list(char **l) {}
static void q_free(void *p) { free(p); }
static long q_read(const char *name, void **buf) {
	char path[1024];
	snprintf(path, sizeof path, "%s/%s", strstr(name, "torture") ? extra : root, name);
	FILE *f = fopen(path, "rb");
	if (!f) { if (buf) *buf = 0; return -1; }
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	rewind(f);
	if (buf) { char *b = calloc(1, n + 1); fread(b, 1, n, f); *buf = b; }
	fclose(f);
	return n;
}
static int q_cinematic(const char *a, int x, int y, int w, int h, int bits) { static int n; return n++; }

static image_t *add_image(const char *name) {
	image_t *im = calloc(1, sizeof *im);
	Q_strncpyz(im->imgName, name, sizeof im->imgName);
	return images[image_count++] = im;
}
static image_t *find_image(const char *name, imgFlags_t flags);
image_t *R_FindImageFile(const char *name, imgType_t type, imgFlags_t flags) {
	int before = image_count;
	image_t *im = find_image(name, flags);
	imgFlags_t derive = IMGFLAG_PICMIP | IMGFLAG_MIPMAP | IMGFLAG_GENNORMALMAP;
	if (im && image_count > before) im->flags = flags;
	// the real one makes a normal map from the picture here
	if (im && image_count > before && type == IMGTYPE_COLORALPHA && r_normalMapping->integer && (flags & derive) == derive) {
		char normal[MAX_QPATH];
		COM_StripExtension(name, normal, sizeof normal);
		Q_strcat(normal, sizeof normal, "_n");
		if (!R_FindImageFile(normal, IMGTYPE_NORMAL, (flags & ~IMGFLAG_GENNORMALMAP) | IMGFLAG_NOLIGHTSCALE)) add_image(normal);
	}
	return im;
}
static image_t *find_image(const char *name, imgFlags_t flags) {
	static const char *ext[] = {"png", "tga", "jpg", "jpeg", "pcx", "bmp", "pvr"};
	char base[MAX_QPATH], path[1024];
	for (int i = 0; i < image_count; i++) if (!strcmp(images[i]->imgName, name)) return images[i];
	COM_StripExtension(name, base, sizeof base);
	for (int i = 0; i < 7; i++) {
		snprintf(path, sizeof path, "%s/%s.%s", root, base, ext[i]);
		if (access(path, R_OK) == 0) return add_image(name);
	}
	// pictures that only this test knows, with and without the maps that go beside them
	static const char *pretend[] = {"plain", "bump", "bump_n", "deep", "deep_nh", "shiny", "shiny_s", "all", "all_n", "all_nh", "all_s"};
	for (int i = 0; i < 11; i++) if (!strcmp(base, va("textures/fake/%s", pretend[i]))) return add_image(name);
	return NULL;
}
void R_InitSkyTexCoords(float h) {}

static cvar_t on = {.integer = 1, .value = 1}, off = {0};

static char line[65536];
static int at;
static void out(const char *fmt, ...) {
	va_list a; va_start(a, fmt); at += vsnprintf(line + at, sizeof line - at, fmt, a); va_end(a);
}
static void num(float f) { union { float f; unsigned u; } x = {f}; out(" %08x", f == 0 ? 0 : x.u); }
static void wave(waveForm_t *w) { out(" w%d", w->func); num(w->base); num(w->amplitude); num(w->phase); num(w->frequency); }
static void vec(float *v) { num(v[0]); num(v[1]); num(v[2]); }
static void img(image_t *im) { out(" %s", im ? im->imgName : "-"); }

static void dump(shader_t *s) {
	at = 0;
	out("%s lm%d #%d", s->name, s->lightmapIndex, s->sortedIndex);
	num(s->sort);
	out(" d%d e%d %x %x c%d p%d n%d%d m%d s%d P%d f%d", s->defaultShader, s->explicitlyDefined, s->surfaceFlags, s->contentFlags,
		s->cullType, s->polygonOffset, s->noMipMaps, s->noPicMip, s->entityMergable, s->isSky, s->isPortal, s->fogPass);
	num(s->portalRange); num(s->clampTime); vec(s->fogParms.color); num(s->fogParms.depthForOpaque); num(s->sky.cloudHeight);
	for (int i = 0; i < 6; i++) img(s->sky.outerbox[i]);
	for (int i = 0; i < 6; i++) img(s->sky.innerbox[i]);
	for (int i = 0; i < s->numDeforms; i++) {
		deformStage_t *d = &s->deforms[i];
		int text = d->deformation >= DEFORM_TEXT0;
		out(" D%d,%d", text ? 8 : d->deformation, text ? d->deformation - DEFORM_TEXT0 : 0);
		vec(d->moveVector); wave(&d->deformationWave); num(d->deformationSpread);
		num(d->bulgeWidth); num(d->bulgeHeight); num(d->bulgeSpeed);
	}
	for (int i = 0; i < s->numUnfoggedPasses; i++) {
		shaderStage_t *t = s->stages[i];
		textureBundle_t *b = &t->bundle[0];
		int light = 0;
		if (!t) break;
		if (t->glslShaderGroup == tr.lightallShader) light = 0x80 | t->glslShaderIndex;
		out(" | %x r%d a%d l%x F%d", t->stateBits, t->rgbGen, t->alphaGen, light, t->adjustColorsForFog);
		if (t->rgbGen == CGEN_WAVEFORM) wave(&t->rgbWave);
		if (t->alphaGen == AGEN_WAVEFORM) wave(&t->alphaWave);
		out(" %d,%d,%d,%d", t->constantColor[0], t->constantColor[1], t->constantColor[2], t->constantColor[3]);
		img(b->image[0]);
		for (int k = 1; k < b->numImageAnimations; k++) img(b->image[k]);
		num(b->imageAnimationSpeed);
		out(" g%d", b->tcGen);
		if (b->tcGen == TCGEN_VECTOR) { vec(b->tcGenVectors[0]); vec(b->tcGenVectors[1]); }
		for (int k = 0; k < b->numTexMods; k++) {
			texModInfo_t *m = &b->texMods[k];
			out(" T%d", m->type);
			switch (m->type) {
				case TMOD_TRANSFORM: num(m->matrix[0][0]); num(m->matrix[0][1]); num(m->matrix[1][0]); num(m->matrix[1][1]);
					num(m->translate[0]); num(m->translate[1]); break;
				case TMOD_TURBULENT: m->wave.func = GF_NONE; // left over from an earlier shader, and unused
				case TMOD_STRETCH: wave(&m->wave); break;
				case TMOD_SCROLL: num(m->scroll[0]); num(m->scroll[1]); break;
				case TMOD_SCALE: num(m->scale[0]); num(m->scale[1]); break;
				case TMOD_ROTATE: num(m->rotateSpeed); break;
				default: break;
			}
		}
		if (!light) continue;
		img(t->bundle[TB_LIGHTMAP].image[0]); img(t->bundle[TB_NORMALMAP].image[0]);
		img(t->bundle[TB_DELUXEMAP].image[0]); img(t->bundle[TB_SPECULARMAP].image[0]);
		for (int k = 0; k < 4; k++) num(t->normalScale[k]);
		for (int k = 0; k < 4; k++) num(t->specularScale[k]);
	}
}

static unsigned hash(const char *s) {
	unsigned h = 2166136261u;
	while (*s) h = (h ^ (unsigned char)*s++) * 16777619u;
	return h;
}

int main(int argc, char **argv) {
	static char *names[8192];
	static int modes[8192], asked;
	int n = 0;
	root = argv[1];
	extra = argv[2];
	int full = argc > 3;
	verbose = getenv("VERBOSE") != 0;
	ri.Printf = q_printf; ri.Error = q_error; ri.Hunk_Alloc = q_alloc; ri.FS_ListFiles = q_list; ri.FS_FreeFileList = q_free_list;
	ri.FS_ReadFile = q_read; ri.FS_FreeFile = q_free; ri.CIN_PlayCinematic = q_cinematic;
	// the stock settings, then the variant's
	int variant = atoi(getenv("VARIANT") ? getenv("VARIANT") : "0");
	static cvar_t base_spec = {.value = 0.04f}, base_gloss = {.value = 0.3f}, base_parallax = {.value = 0.05f};
	r_ignoreDstAlpha = r_detailTextures = r_sunlightMode = r_mergeLightmaps = &on;
	r_normalMapping = r_specularMapping = r_deluxeMapping = &on;
	r_baseNormalX = r_baseNormalY = &on;
	r_baseSpecular = &base_spec; r_baseGloss = &base_gloss; r_baseParallax = &base_parallax;
	if (variant == 2) {
		r_parallaxMapping = r_pbr = r_genNormalMaps = &on;
		r_ignoreDstAlpha = r_sunlightMode = &off;
	}
	if (variant == 3) {
		r_vertexLight = &on;
		r_normalMapping = r_specularMapping = r_detailTextures = &off;
	}
	tr.defaultImage = add_image("*default");
	tr.whiteImage = add_image("*white");
	for (int i = 0; i < 32; i++) tr.scratchImage[i] = add_image(va("*scratch%d", i));
	image_t *lightmap = add_image("*lightmap0");
	tr.lightmaps = &lightmap;
	tr.numLightmaps = 1;
	image_t *deluxe;
	if (variant == 2) { deluxe = add_image("*deluxemap0"); tr.deluxemaps = &deluxe; tr.worldDeluxeMapping = qtrue; }
	if (variant == 1) { tr.fatLightmapCols = 4; tr.fatLightmapRows = 2; }

	// what R_InitShaders does, less the two shaders that only flares and shadows use
	Com_Memset(hashTable, 0, sizeof hashTable);
	CreateInternalShaders();
	tr.projectionShadowShader = tr.defaultShader;
	int internal = tr.numShaders;
	ScanAndLoadShaderFiles();

	// ask for every shader in the scripts, then for plain images
	char *p = s_shaderText;
	while (1) {
		char *t = COM_ParseExt(&p, qtrue);
		if (!t[0]) break;
		if (!variant || (asked++ % 4 == 0) || !strncmp(t, "torture", 7)) { names[n] = strdup(t); modes[n++] = -1; }
		SkipBracedSection(&p, 0);
	}
	int scripted = n;
	for (int i = 0; i < scripted; i++) {
		if (i % 3 == 0) { names[n] = names[i]; modes[n++] = -4; }
		if (i % 3 != 0) { names[n] = names[i]; modes[n++] = 0; }
	}
	static const char *plain[] = {"textures/fake/plain.tga", "textures/fake/bump", "textures/fake/no_such.tga", "a/b.c/d", "textures/fake/deep.tga",
		"textures/fake/shiny.tga", "textures/fake/all.tga"};
	for (int i = 0; i < 7; i++) for (int m = -6; m < 3; m++) { names[n] = (char *)plain[i]; modes[n++] = m; }

	for (int i = 0; i < n; i++) {
		if (strlen(names[i]) >= MAX_QPATH) continue;
		shader_t *s = R_FindShaderEx(names[i], modes[i], i % 2 == 0, FAT_PIECE);
		printf("? %d %d %s\n", modes[i], s->index, names[i]);
	}
	for (int i = internal; i < tr.numShaders; i++) {
		dump(tr.shaders[i]);
		if (full) printf("= %s\n", line); else printf("= %08x\n", hash(line));
	}
	return 0;
}

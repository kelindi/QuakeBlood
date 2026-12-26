// Runs the engine's own shading arithmetic on made-up inputs. Built and run by build.sh.
// Writes little-endian 32-bit words, floats and ints alike: each case's inputs, then its results,
// in the order math_tests.blood reads them.
#include "tr_shade.c"

trGlobals_t tr;
backEndState_t backEnd;
glconfig_t glConfig;
refimport_t ri;
glRefConfig_t glRefConfig;
glstate_t glState;
shaderCommands_t tess;
static shader_t shader;
static trRefEntity_t entity;

void R_RotateForViewer(void);
void R_NoiseInit(void);
float R_NoiseGet4f(float x, float y, float z, double t);
void R_InitFogTable(void);
float R_FogFactor(float s, float t);
void RB_CalcFogTexCoords(float *st);
void RB_DeformTessGeometry(void);
void resample(byte *in, int iw, int ih, byte *out, int ow, int oh);
void halve(byte *in, int w, int h, qboolean normals);
void to_normal(const byte *in, byte *out, int w, int h, qboolean clamp);
void light_scale(byte *in, int w, int h, qboolean only_gamma, float gamma, float intensity);

// musl's rand, which is Emscripten's
static unsigned long long seed;
int oracle_rand(void) { seed = 6364136223846793005ULL * seed + 1; return seed >> 33; }

static unsigned state = 1;
static unsigned next(void) { state = state * 1103515245u + 12345u; return (state >> 8) & 0xffff; }
static float range(float lo, float hi) { return lo + (hi - lo) * (next() / 65535.0f); }
static int pick(int n) { return next() % n; }

static void i32(int x) { fwrite(&x, 4, 1, stdout); }
static float f32(float x) { fwrite(&x, 4, 1, stdout); return x; }
static void vec(float *v) { f32(v[0]); f32(v[1]); f32(v[2]); }
static void random_vec(float *v, float r) { v[0] = range(-r, r); v[1] = range(-r, r); v[2] = range(-r, r); }

static waveForm_t random_wave(int noise) {
	waveForm_t w;
	i32(w.func = 1 + pick(noise ? 6 : 5));
	w.base = f32(range(-1, 1)); w.amplitude = f32(range(-2, 2)); w.phase = f32(range(-1, 1));
	w.frequency = f32(pick(4) ? range(-5, 5) : 0);
	return w;
}
// a game clock: a whole number of milliseconds
static void random_time(void) {
	int ms = pick(8) * 65536 + next();
	i32(ms);
	backEnd.refdef.time = ms;
	backEnd.refdef.floatTime = ms * 0.001;
	tess.shaderTime = backEnd.refdef.floatTime;
}
static void random_axis(vec3_t axis[3]) {
	vec3_t angles;
	random_vec(angles, 180);
	AnglesToAxis(angles, axis);
	for (int i = 0; i < 3; i++) vec(axis[i]);
}

static image_t frames[8];
static int bound;
void GL_BindToTMU(image_t *image, int tmu) { bound = image - frames; }

static void waves(void) {
	for (int i = 0; i < 1000; i++) {
		random_time();
		waveForm_t w = random_wave(1);
		f32(RB_CalcWaveColorSingle(&w));
		f32(w.func == GF_NOISE ? 0 : RB_CalcWaveAlphaSingle(&w));
	}
	for (int i = 0; i < 300; i++) {
		vec3_t p;
		random_vec(p, 300); vec(p);
		random_time();
		f32(R_NoiseGet4f(p[0], p[1], p[2], tess.shaderTime));
	}
}

static void tex_mods(void) {
	for (int i = 0; i < 1000; i++) {
		texModInfo_t mods[4];
		shaderStage_t stage;
		vec4_t m[8];
		memset(mods, 0, sizeof mods); memset(&stage, 0, sizeof stage);
		random_time();
		entity.e.shaderTexCoord[0] = f32(range(-1, 1)); entity.e.shaderTexCoord[1] = f32(range(-1, 1));
		stage.bundle[0].texMods = mods;
		i32(stage.bundle[0].numTexMods = 1 + pick(4));
		for (int k = 0; k < stage.bundle[0].numTexMods; k++) {
			texModInfo_t *t = &mods[k];
			i32(t->type = 1 + pick(7));
			t->wave = random_wave(0);
			for (int j = 0; j < 4; j++) t->matrix[j >> 1][j & 1] = f32(range(-2, 2));
			t->translate[0] = f32(range(-2, 2)); t->translate[1] = f32(range(-2, 2));
			float x = f32(range(-90, 90)), y = f32(range(-3, 3));
			t->scale[0] = t->scroll[0] = t->rotateSpeed = x;
			t->scale[1] = t->scroll[1] = y;
		}
		ComputeTexMods(&stage, 0, m);
		for (int k = 0; k < 8; k++) for (int j = 0; j < 4; j++) f32(m[k][j]);
	}
	for (int i = 0; i < 300; i++) {
		textureBundle_t b;
		memset(&b, 0, sizeof b);
		for (int k = 0; k < 8; k++) b.image[k] = &frames[k];
		random_time();
		i32(b.numImageAnimations = 1 + pick(8));
		b.imageAnimationSpeed = f32(range(-1, 30));
		R_BindAnimatedImageToTMU(&b, 0);
		i32(bound);
	}
}

static void colors(void) {
	static const int gens[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, CGEN_CONST};
	for (int c = 0; c < 13; c++) for (int a = 0; a < 10; a++) {
		shaderStage_t s;
		vec4_t base, vert;
		memset(&s, 0, sizeof s);
		random_time();
		s.rgbGen = gens[c]; s.alphaGen = a;
		s.rgbWave = random_wave(1); s.alphaWave = random_wave(0);
		for (int k = 0; k < 4; k++) { i32(s.constantColor[k] = next() & 255); i32(entity.e.shaderRGBA[k] = next() & 255); }
		// overbright, which blends that multiply leave out
		int blend = pick(10) | pick(9) << 4;
		i32(tr.overbrightBits = pick(3));
		i32(blend);
		ComputeShaderColors(&s, base, vert, blend);
		for (int k = 0; k < 4; k++) f32(base[k]);
		for (int k = 0; k < 4; k++) f32(vert[k]);
	}
}

static void random_view(void) {
	memset(&entity.e, 0, sizeof entity.e);
	entity.e.reType = RT_MODEL;
	random_vec(tr.viewParms.or.origin, 500); vec(tr.viewParms.or.origin);
	random_axis(tr.viewParms.or.axis);
	R_RotateForViewer();
	random_vec(entity.e.origin, 500); vec(entity.e.origin);
	random_axis(entity.e.axis);
	backEnd.viewParms = tr.viewParms;
	R_RotateForEntity(&entity, &backEnd.viewParms, &backEnd.or);
	vec(backEnd.or.viewOrigin);
}

static void fogs(void) {
	static world_t world;
	static fog_t list[2];
	world.fogs = list; tr.world = &world; tess.fogNum = 1; tess.numVertexes = 4;
	for (int i = 0; i < 400; i++) {
		vec4_t distance, depth = {0, 0, 0, 0};
		float eye = 0, st[4][2];
		random_view();
		list[1].tcScale = f32(range(0.0001, 0.01));
		i32(list[1].hasSurface = pick(3) > 0);
		random_vec(list[1].surface, 1); VectorNormalize(list[1].surface); vec(list[1].surface);
		list[1].surface[3] = f32(range(-300, 300));
		ComputeFogValues(distance, depth, &eye);
		for (int k = 0; k < 4; k++) f32(distance[k]);
		for (int k = 0; k < 4; k++) f32(depth[k]);
		f32(eye);
		for (int k = 0; k < 4; k++) { random_vec(tess.xyz[k], 300); vec(tess.xyz[k]); }
		RB_CalcFogTexCoords(st[0]);
		for (int k = 0; k < 4; k++) { f32(st[k][0]); f32(st[k][1]); f32(R_FogFactor(st[k][0], st[k][1])); }
	}
}

static void put_vertices(int first, int normals) {
	i32(tess.numVertexes); i32(tess.numIndexes);
	for (int k = 0; k < tess.numVertexes; k++) {
		vec3_t n;
		R_VaoUnpackNormal(n, tess.normal[k]);
		vec(tess.xyz[k]); vec(n); f32(tess.texCoords[k][0]); f32(tess.texCoords[k][1]);
	}
	for (int k = 0; k < tess.numIndexes; k++) i32(tess.indexes[k]);
}

static void deforms(void) {
	static const char *text = "Hi, 3 x!";
	Q_strncpyz(backEnd.refdef.text[3], text, sizeof backEnd.refdef.text[3]);
	shader.numDeforms = 2; // two, so that they run on the CPU
	for (int kind = DEFORM_WAVE; kind <= DEFORM_AUTOSPRITE2 + 1; kind++) for (int i = 0; i < 60; i++) {
		deformStage_t *d = &shader.deforms[0];
		memset(d, 0, sizeof *d);
		i32(kind);
		random_time();
		d->deformation = kind > DEFORM_AUTOSPRITE2 ? DEFORM_TEXT3 : kind;
		d->deformationWave = random_wave(0);
		random_vec(d->moveVector, 10); vec(d->moveVector);
		d->deformationSpread = f32(range(-.05, .05));
		d->bulgeWidth = f32(range(-5, 5)); d->bulgeHeight = f32(range(-5, 5)); d->bulgeSpeed = f32(range(-5, 5));
		random_view();
		i32(entity.e.nonNormalizedAxes = pick(2));
		i32(backEnd.viewParms.isMirror = pick(2));
		entity.e.shadowPlane = f32(range(-100, 100));
		random_vec(entity.modelLightDir, 1); VectorNormalize(entity.modelLightDir); vec(entity.modelLightDir);
		tess.numVertexes = 8; tess.numIndexes = 12; tess.firstIndex = 0;
		for (int quad = 0; quad < 2; quad++) {
			vec3_t mid, side, up, n;
			random_vec(mid, 200); random_vec(side, 20); random_vec(up, 60);
			CrossProduct(side, up, n); VectorNormalize(n);
			for (int k = 0; k < 4; k++) {
				float *v = tess.xyz[quad * 4 + k];
				VectorMA(mid, k == 0 || k == 3 ? -1 : 1, side, v);
				VectorMA(v, k < 2 ? -1 : 1, up, v);
				R_VaoPackNormal(tess.normal[quad * 4 + k], n);
				tess.texCoords[quad * 4 + k][0] = range(0, 1); tess.texCoords[quad * 4 + k][1] = range(0, 1);
			}
			static const int order[6] = {0, 1, 2, 0, 2, 3};
			for (int k = 0; k < 6; k++) tess.indexes[quad * 6 + k] = quad * 4 + (pick(2) ? order[k] : order[5 - k]);
		}
		put_vertices(0, 0);
		RB_DeformTessGeometry();
		put_vertices(0, 0);
	}
}

static void pixels(void) {
	static byte in[4 * 64 * 64], out[4 * 64 * 64];
	for (int i = 0; i < 40; i++) {
		int w = 1 + pick(40), h = 1 + pick(40), ow = 1, oh = 1;
		while (ow * 2 <= w) ow *= 2;
		while (oh * 2 <= h) oh *= 2;
		i32(w); i32(h);
		for (int k = 0; k < w * h; k++) { for (int j = 0; j < 4; j++) in[k * 4 + j] = next() >> 4; fwrite(in + k * 4, 4, 1, stdout); }
		resample(in, w, h, out, ow, oh);
		fwrite(out, 4, ow * oh, stdout);
	}
	for (int i = 0; i < 20; i++) {
		float gamma = f32(range(.5, 3)), intensity = f32(range(1, 2));
		for (int k = 0; k < 256; k++) { in[k * 4] = in[k * 4 + 1] = in[k * 4 + 2] = k; in[k * 4 + 3] = k; }
		light_scale(in, 256, 1, qfalse, gamma, intensity);
		fwrite(in, 4, 256, stdout);
	}
	for (int i = 0; i < 60; i++) {
		int w = 1 << pick(6), h = 1 << pick(6), kind = i % 4;
		i32(w); i32(h);
		for (int k = 0; k < w * h; k++) { for (int j = 0; j < 4; j++) in[k * 4 + j] = next() >> 4; fwrite(in + k * 4, 4, 1, stdout); }
		if (kind < 2) {
			halve(in, w, h, kind);
			fwrite(in, 4, w * h, stdout);
		} else {
			to_normal(in, out, w, h, kind == 3);
			fwrite(out, 4, w * h, stdout);
		}
	}
}

int main(void) {
	int i;
	tr.identityLight = 1;
	tess.shader = &shader;
	tess.vao = 0; glState.currentVao = 0;
	backEnd.currentEntity = &entity;
	// the tables, by the engine's own lines from R_Init
#include "tables.inc"
	R_InitFogTable();
	R_NoiseInit();
	fwrite(tr.sinTable, 4, 1024, stdout); fwrite(tr.squareTable, 4, 1024, stdout); fwrite(tr.triangleTable, 4, 1024, stdout);
	fwrite(tr.sawToothTable, 4, 1024, stdout); fwrite(tr.inverseSawToothTable, 4, 1024, stdout); fwrite(tr.fogTable, 4, 256, stdout);
	waves(); tex_mods(); colors(); fogs(); deforms(); pixels();
	return 0;
}

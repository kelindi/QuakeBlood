// Everything the front end expects from the rest of the engine: files, settings, images, shaders
// and the drawing calls, which here only record what they were given.
#define CVARS \
    X(r_ambientScale, 0.6) \
    X(r_cubeMapping, 0) \
    X(r_cubemapSize, 128) \
    X(r_debugLight, 0) \
    X(r_debugSurface, 0) \
    X(r_depthPrepass, 1) \
    X(r_directedScale, 1) \
    X(r_dlightMode, 0) \
    X(r_drawentities, 1) \
    X(r_drawworld, 1) \
    X(r_dynamiclight, 1) \
    X(r_facePlaneCull, 1) \
    X(r_fastsky, 0) \
    X(r_flares, 0) \
    X(r_forceAutoExposure, 0) \
    X(r_forceAutoExposureMax, 2.0) \
    X(r_forceAutoExposureMin, -2.0) \
    X(r_forceSun, 0) \
    X(r_forceSunAmbientScale, 0.5) \
    X(r_forceSunLightScale, 1.0) \
    X(r_forceToneMap, 0) \
    X(r_forceToneMapAvg, -2.0) \
    X(r_forceToneMapMax, 0.0) \
    X(r_forceToneMapMin, -8.0) \
    X(r_fullbright, 0) \
    X(r_hdr, 1) \
    X(r_lightmap, 0) \
    X(r_lockpvs, 0) \
    X(r_lodCurveError, 250) \
    X(r_lodbias, 0) \
    X(r_lodscale, 5) \
    X(r_mapOverBrightBits, 2) \
    X(r_marksOnTriangleMeshes, 0) \
    X(r_mergeLightmaps, 1) \
    X(r_nocull, 0) \
    X(r_nocurves, 0) \
    X(r_noportals, 0) \
    X(r_norefresh, 0) \
    X(r_portalOnly, 0) \
    X(r_pshadowDist, 128) \
    X(r_railCoreWidth, 6) \
    X(r_railSegmentLength, 32) \
    X(r_railWidth, 16) \
    X(r_shadowCascadeZBias, 0) \
    X(r_shadowCascadeZFar, 1024) \
    X(r_shadowCascadeZNear, 8) \
    X(r_shadowMapSize, 1024) \
    X(r_shadows, 0) \
    X(r_showcluster, 0) \
    X(r_showsky, 0) \
    X(r_singleShader, 0) \
    X(r_stereoSeparation, 64) \
    X(r_subdivisions, 4) \
    X(r_sunlightMode, 1) \
    X(r_vaoCache, 0) \
    X(r_vertexLight, 0) \
    X(r_znear, 4) \
    X(r_zproj, 64)
#define X(name, v) cvar_t *name;
CVARS
#undef X

backEndState_t backEnd;
backEndData_t *backEndData;
glconfig_t glConfig;
glRefConfig_t glRefConfig;
glstate_t glState;
shaderCommands_t tess;
int max_polys = 600, max_polyverts = 3000, qglesMajorVersion;
static const char *data_dir, *synthetic_dir;

static void APIENTRY nop_range(GLclampd a, GLclampd b) {}
static void APIENTRY nop_bind(GLenum a, GLuint b) {}
static void APIENTRY nop_attrib(GLuint a, GLint b, GLenum c, GLboolean d, GLsizei e, const void *f) {}
void (APIENTRYP qglDepthRange)(GLclampd, GLclampd) = nop_range;
void (APIENTRYP qglBindBuffer)(GLenum, GLuint) = nop_bind;
void (APIENTRYP qglVertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *) = nop_attrib;

static void ri_printf(int level, const char *fmt, ...) {}
static __attribute__((noreturn)) void ri_error(int code, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); fprintf(stderr, "\n"); exit(1);
}
void Com_Error(int code, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); fprintf(stderr, "\n"); exit(1);
}
void Com_Printf(const char *fmt, ...) {}
static void *ri_hunk(int size, ha_pref pref) { return calloc(1, size + 16); }
static void *ri_malloc(int size) { return calloc(1, size + 16); }
static void ri_free(void *p) { free(p); }
// Files the sample game lacks: high-range light data, made up from a fixed seed. The map read last gives their sizes.
static int wide_maps, wide_verts, wide_grid, fake_deluxe; static int vert_bytes, grid_bytes;
static uint32_t fake_seed;
static long fake_floats(char *b, const char *head, long n) {
    long at = strlen(head); memcpy(b, head, at);
    for (long i = 0; i < n; i++) { fake_seed = fake_seed * 1103515245u + 12345u; float f = (float)((fake_seed >> 8) & 0xffff) * 0.0061f; memcpy(b + at + i * 4, &f, 4); }
    return at + n * 4;
}
static long fake_file(const char *name, void **out) {
    const char *file = strrchr(name, '/'); int n; if (!file) return -1;
    char *b = calloc(1, 1 << 24); long size = -1; fake_seed = 9;
    if (wide_maps && sscanf(file, "/lm_%d.hdr", &n) == 1 && n % 3 == 0) { fake_seed = 9 + n; size = fake_floats(b, "#?RADIANCE\nFORMAT=float\n\n-Y 128 +X 128\n", 128 * 128 * 3); }
    if (wide_verts && !strcmp(file, "/vertlight.raw")) size = fake_floats(b, "", vert_bytes / 44 * 3);
    if (wide_grid && !strcmp(file, "/lightgrid.raw")) size = fake_floats(b, "", grid_bytes / 8 * 6);
    if (size < 0 || !out) free(b); else *out = b;
    return size;
}
static long ri_read(const char *name, void **out) {
    long made = fake_file(name, out); if (made >= 0) return made;
    char path[1024];
    if (!strncmp(name, "synthetic/", 10)) snprintf(path, sizeof path, "%s/%s", synthetic_dir, name + 10); else if (name[0] == '/') snprintf(path, sizeof path, "%s", name); else snprintf(path, sizeof path, "%s/%s", data_dir, name);
    FILE *f = fopen(path, "rb");
    if (!f) { if (out) *out = NULL; return -1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    if (out) { char *b = calloc(1, n + 1); fread(b, 1, n, f); *out = b;
        if (strstr(name, ".bsp")) {
            int *lump = (int *)(b + 8); vert_bytes = lump[LUMP_DRAWVERTS * 2 + 1]; grid_bytes = lump[LUMP_LIGHTGRID * 2 + 1];
            if (fake_deluxe) for (int i = 0; i < lump[LUMP_SURFACES * 2 + 1] / (int)sizeof(dsurface_t); i++) { int *n = &((dsurface_t *)(b + lump[LUMP_SURFACES * 2]))[i].lightmapNum; if (*n > 0) *n &= ~1; }
        } }
    fclose(f);
    return n;
}
static qboolean ri_exists(const char *name) { return ri_read(name, NULL) >= 0; }
static int ri_ms(void) { return 0; }
static long ri_ftol(float f) { return lrintf(f); }

// A stand-in shader system: culling comes from the name's byte sum, handles from first use.
static shader_t *all[MAX_SHADERS]; static int all_count;
static shader_t *find(const char *name, int lightmap) {
    for (int i = 1; i < all_count; i++) if (all[i]->lightmapIndex == lightmap && !strcmp(all[i]->name, name)) return all[i];
    shader_t *s = calloc(1, sizeof *s);
    Q_strncpyz(s->name, name, sizeof s->name);
    unsigned sum = 0; for (const char *c = s->name; *c; c++) sum += (byte)*c;
    s->index = s->sortedIndex = all_count; s->sort = SS_OPAQUE; s->cullType = sum % 3; s->lightmapIndex = lightmap; s->portalRange = 256;
    s->vertexAttribs = ~0u;
    s->fogParms.depthForOpaque = 300; s->fogParms.color[0] = 0.5f;
    tr.shaders[all_count] = tr.sortedShaders[all_count] = s; tr.numShaders = all_count + 1;
    all[all_count++] = s;
    return s;
}
static void reset_shaders(void) {
    all_count = 0; memset(tr.shaders, 0, sizeof tr.shaders);
    tr.defaultShader = find("<default>", LIGHTMAP_NONE); tr.defaultShader->cullType = 0;
}
shader_t *R_FindShaderEx(const char *name, int lightmap, qboolean mip, int real) { return find(name, lightmap); }
shader_t *R_FindShader(const char *name, int lightmap, qboolean mip) { return find(name, lightmap); }
shader_t *R_GetShaderByHandle(qhandle_t h) { return h > 0 && h < all_count ? all[h] : tr.defaultShader; }
skin_t *R_GetSkinByHandle(qhandle_t h) { return tr.skins[0]; }

#define FNV 2166136261u
static uint32_t image_hash, image_count;
static uint32_t mix(uint32_t h, uint32_t w) { return (h ^ w) * 16777619u; }
static uint32_t bits(float f) { union { float f; uint32_t u; } x = { f }; return x.u == 0x80000000u ? 0 : x.u; }
static uint32_t mixf(uint32_t h, float f) { return mix(h, bits(f)); }
static uint32_t mix3(uint32_t h, const float *v) { return mixf(mixf(mixf(h, v[0]), v[1]), v[2]); }
static void hash_image(const byte *pic, int w, int h, int x, int y, int fmt) {
    image_hash = mix(mix(image_hash, x), y); image_count++;
    for (int i = 0; i < w * h * (fmt == GL_RGBA16 ? 8 : 4); i++) image_hash = mix(image_hash, pic[i]);
}
image_t *R_CreateImage(const char *n, byte *pic, int w, int h, imgType_t t, imgFlags_t f, int fmt) {
    image_t *i = calloc(1, sizeof *i); i->width = w; i->height = h; if (pic) hash_image(pic, w, h, 0, 0, fmt); return i;
}
void R_UpdateSubImage(image_t *i, byte *pic, int x, int y, int w, int h, GLenum fmt) { hash_image(pic, w, h, x, y, fmt); }
image_t *R_FindImageFile(const char *n, imgType_t t, imgFlags_t f) { return NULL; }
vao_t *R_CreateVao(const char *n, byte *v, int vs, byte *i, int is, vaoUsage_t u) { return calloc(1, sizeof(vao_t)); }

void R_VaoPackTangent(int16_t *out, vec4_t v) { for (int i = 0; i < 4; i++) out[i] = v[i] * 32767.0f + (v[i] > 0.0f ? 0.5f : -0.5f); }
void R_VaoPackNormal(int16_t *out, vec3_t v) { for (int i = 0; i < 3; i++) out[i] = v[i] * 32767.0f + (v[i] > 0.0f ? 0.5f : -0.5f); out[3] = 0; }
void R_VaoPackColor(uint16_t *out, vec4_t c) { for (int i = 0; i < 4; i++) out[i] = c[i] * 65535.0f + 0.5f; }
void R_VaoUnpackNormal(vec3_t v, int16_t *p) { for (int i = 0; i < 3; i++) v[i] = p[i] / 32767.0f; }

void GLSL_BindProgram(shaderProgram_t *p) {}
void GLSL_SetUniformInt(shaderProgram_t *p, int n, GLint v) {}
void GLSL_SetUniformMat4(shaderProgram_t *p, int n, const mat4_t m) {}
void GLSL_SetUniformVec4(shaderProgram_t *p, int n, const vec4_t v) {}
void GL_BindToTMU(image_t *i, int t) {}
void GL_Cull(int c) {}
void GL_SetModelviewMatrix(mat4_t m) {}
void GL_State(unsigned long s) {}
void GLimp_LogComment(char *c) {}
void RB_AddFlare(void *s, int f, vec3_t p, vec3_t c, vec3_t n) {}
void RB_UpdateTessVao(unsigned int a) {}
void R_AddCapShadowmapCmd(int d, int c) {}
void R_AddPostProcessCmd(void) {}
void R_BindNullVao(void) {}
void R_BindVao(vao_t *v) {}
void R_ClearFlares(void) {}
void R_Init(void) {}
void R_IssuePendingRenderCommands(void) {}
void R_RemapShader(const char *a, const char *b, const char *c) {}
void VaoCache_AddSurface(srfVert_t *v, int nv, glIndex_t *i, int ni) {}
void VaoCache_BindVao(void) {}
void VaoCache_CheckAdd(qboolean *a, qboolean *b, qboolean *c, int nv, int ni) {}
void VaoCache_InitQueue(void) {}
void VaoCache_RecycleIndexBuffer(void) {}
void VaoCache_RecycleVertexBuffer(void) {}
void Vao_SetVertexPointers(vao_t *v) {}
void RB_BeginSurface(shader_t *s, int fog, int cube) {
    tess.numIndexes = tess.firstIndex = tess.numVertexes = 0; tess.shader = s; tess.fogNum = fog; tess.dlightBits = 0;
    tess.xstages = s->stages; tess.useInternalVao = qtrue;
}
void RB_EndSurface(void) { tess.numIndexes = tess.numVertexes = tess.firstIndex = 0; }

static void hexf(float f) { printf(" %08x", bits(f)); }
static void hex3(const float *v) { hexf(v[0]); hexf(v[1]); hexf(v[2]); }

// The tessellated geometry, in index order: position, texture coordinates, colour.
static void dump_tess(const char *tag, int first) {
    printf("%s %d", tag, tess.numIndexes - first);
    for (int i = first; i < tess.numIndexes; i++) {
        int v = tess.indexes[i];
        // C draws the sky box through a matrix moved to the viewer; print where that puts it.
        vec3_t p; VectorCopy(tess.xyz[v], p);
        if (*tag == 'd' && tess.shader->isSky) VectorAdd(p, backEnd.viewParms.or.origin, p);
        hex3(p); hexf(tess.texCoords[v][0]); hexf(tess.texCoords[v][1]);
        printf(" %02x%02x%02x", tess.color[v][0] / 257, tess.color[v][1] / 257, tess.color[v][2] / 257);
    }
    printf("\n");
}
void R_DrawElements(int count, int first) { dump_tess("draw", first); }
void RB_StageIteratorGeneric(void) { dump_tess("clouds", 0); }

static void start(const char *dir) {
    data_dir = dir;
#define X(name, v) name = calloc(1, sizeof(cvar_t)); name->value = v; name->integer = (int)(v);
    CVARS
#undef X
    ri.Printf = ri_printf; ri.Error = ri_error; ri.Hunk_Alloc = ri_hunk; ri.Malloc = ri_malloc; ri.Free = ri_free;
    ri.FS_ReadFile = ri_read; ri.FS_FreeFile = ri_free; ri.FS_FileExists = ri_exists; ri.Milliseconds = ri_ms; ri.ftol = ri_ftol;
    glConfig.maxTextureSize = 4096; glConfig.vidWidth = 640; glConfig.vidHeight = 480;
    backEndData = calloc(1, sizeof *backEndData + sizeof(srfPoly_t) * 600 + sizeof(polyVert_t) * 3000);
    backEndData->polys = (srfPoly_t *)(backEndData + 1); backEndData->polyVerts = (polyVert_t *)(backEndData->polys + 600);
    tr.registered = qtrue; tr.overbrightBits = 1; tr.identityLight = 0.5f;
    for (int i = 0; i < FUNCTABLE_SIZE; i++) tr.sinTable[i] = sin(DEG2RAD(i * 360.0f / ((float)(FUNCTABLE_SIZE - 1))));
    static skin_t skin; tr.skins[0] = &skin; tr.numSkins = 1;
    reset_shaders(); R_ModelInit();
}

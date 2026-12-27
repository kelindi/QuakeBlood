// Runs whole frames of renderergl2 on a stand-in for OpenGL that remembers its state, and prints
// what every draw call was made with. The files are only looked for, not decoded: every picture is 4 by 4.
// usage: frames_oracle DATA_DIR SCRIPT_LIST < frames.lst > frames.txt
#include "tr_local.h"
#include <SDL.h>

static const char *data_dir, *script_list;

// ---- OpenGL ----
#define GLE(ret, name, ...) name##proc *qgl##name;
QGL_1_1_PROCS
QGL_DESKTOP_1_1_PROCS
QGL_1_3_PROCS
QGL_1_5_PROCS
QGL_2_0_PROCS
QGL_3_0_PROCS
QGL_ARB_occlusion_query_PROCS
QGL_ARB_framebuffer_object_PROCS
QGL_ARB_vertex_array_object_PROCS
QGL_EXT_direct_state_access_PROCS
#undef GLE
int qglMajorVersion = 3, qglMinorVersion = 2, qglesMajorVersion, qglesMinorVersion;
void (APIENTRYP qglActiveTextureARB)(GLenum);
void (APIENTRYP qglClientActiveTextureARB)(GLenum);
void (APIENTRYP qglMultiTexCoord2fARB)(GLenum, GLfloat, GLfloat);
void (APIENTRYP qglLockArraysEXT)(GLint, GLsizei);
void (APIENTRYP qglUnlockArraysEXT)(void);

static GLuint next_name = 1, bound[64];
static int culling, cull_face = GL_BACK, recording, detail, copies;
static GLboolean mask[4] = { 1, 1, 1, 1 };
static uint64_t nop(void) { return 0; }
static void bind_multi(GLenum unit, GLenum target, GLuint texture) { bound[unit - GL_TEXTURE0] = texture; }
static void gen(GLsizei n, GLuint *out) { while (n--) *out++ = next_name++; }
static GLuint create(void) { return next_name++; }
static GLint location(GLuint program, const char *name) { return 1; }
static GLenum complete(GLenum target) { return GL_FRAMEBUFFER_COMPLETE; }
static const char *text(GLenum name) { return "3.2 stand-in"; }
static void enable(GLenum cap) { if (cap == GL_CULL_FACE) culling = 1; }
static void disable(GLenum cap) { if (cap == GL_CULL_FACE) culling = 0; }
static GLuint using;
static void use_program(GLuint program) { using = program; }
static void cull_side(GLenum mode) { cull_face = mode; }
static void color_mask(GLboolean r, GLboolean g, GLboolean b, GLboolean a) { mask[0] = r; mask[1] = g; mask[2] = b; mask[3] = a; }
// nothing hides anything: flares read the farthest depth
static void read_pixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum format, GLenum type, void *to) { if (format == GL_DEPTH_COMPONENT) *(float *)to = 1; }
static void get_int(GLenum what, GLint *out) {
    switch (what) {
    case GL_MAX_TEXTURE_SIZE: case GL_MAX_RENDERBUFFER_SIZE: *out = 4096; break;
    case GL_MAX_TEXTURE_IMAGE_UNITS: case GL_MAX_VERTEX_ATTRIBS: case GL_MAX_COLOR_ATTACHMENTS: *out = 16; break;
    case GL_MAX_SAMPLES: *out = 4; break;
    case GL_NUM_EXTENSIONS: case GL_MAX_VERTEX_UNIFORM_COMPONENTS: *out = 0; break;
    default: *out = 0;
    }
}
static void get_object(GLuint object, GLenum what, GLint *out) { *out = what == GL_INFO_LOG_LENGTH || what == GL_ACTIVE_UNIFORMS || what == GL_SHADER_SOURCE_LENGTH ? 0 : 1; }
static void get_query(GLuint id, GLenum what, GLuint *out) { *out = what == GL_QUERY_RESULT_AVAILABLE; }

static __attribute__((noreturn)) void p_error(int code, const char *fmt, ...);

// ---- the record: neighbours that differ only in how the C code cut its batches are put together ----
typedef struct { char key[1024]; long count; } line_t;
static line_t lines[256];
static int num_lines;
static char group[256];
static void flush_group(void) {
    if (!num_lines) return;
    printf("group %s\n", group);
    for (int i = 0; i < num_lines; i++) printf("pass %ld %s\n", lines[i].count, lines[i].key);
    num_lines = 0;
}
static const char *image_name(GLuint texture) {
    if (!texture) return "-";
    for (int i = 0; i < tr.numImages; i++) if (tr.images[i]->texnum == texture) return tr.images[i]->imgName[0] ? tr.images[i]->imgName : "?";
    return "?";
}
static int put_floats(char *to, shaderProgram_t *p, int uniform, int n) {
    int at = 0;
    for (int i = 0; i < n; i++) at += sprintf(to + at, n > 4 ? " %.8g" : " %.5g", ((float *)(p->uniformBuffer + p->uniformBufferOffsets[uniform]))[i]);
    return at;
}
// The program in use, and which of its permutations it is.
static shaderProgram_t *program_of(GLuint id, int *permutation) {
#define LIST(list) for (int i = 0; i < ARRAY_LEN(list); i++) if (list[i].program == id) { *permutation = i; return &list[i]; }
#define ONE(name) if (tr.name.program == id) return &tr.name;
    *permutation = 0;
    LIST(tr.genericShader) LIST(tr.lightallShader) LIST(tr.fogShader) LIST(tr.dlightShader) LIST(tr.shadowmapShader) LIST(tr.calclevels4xShader) LIST(tr.depthBlurShader)
    ONE(textureColorShader) ONE(pshadowShader) ONE(down4xShader) ONE(bokehShader) ONE(tonemapShader) ONE(shadowmaskShader) ONE(ssaoShader) ONE(greyscaleShader)
    p_error(0, "no program %d", id);
}
static void record(int count) {
    if (!recording) return;
    int kind;
    shaderProgram_t *p = program_of(using, &kind);
    char here[256], key[1024];
    qboolean scene = p >= tr.genericShader && p < tr.genericShader + GENERICDEF_COUNT || p >= tr.lightallShader && p < tr.lightallShader + LIGHTDEF_COUNT
        || p >= tr.fogShader && p < tr.fogShader + FOGDEF_COUNT || p >= tr.dlightShader && p < tr.dlightShader + DLIGHTDEF_COUNT || p >= tr.shadowmapShader && p < tr.shadowmapShader + SHADOWMAPDEF_COUNT || p == &tr.pshadowShader;
    snprintf(here, sizeof here, "%s %s %d", glState.currentFBO ? glState.currentFBO->name : "canvas", scene ? tess.shader->name : "-", !scene ? -1 : backEnd.currentEntity == &tr.worldEntity ? 1023 : (int)(backEnd.currentEntity - backEnd.refdef.entities));
    for (char *c = here; *c; c++) if (*c == '\\') *c = '/';
    int at = sprintf(key, "%s %d %x %d %s %s", p->name, kind, glState.glStateBits, !culling ? 2 : cull_face == GL_FRONT ? 0 : 1, image_name(bound[TB_DIFFUSEMAP]), image_name(bound[TB_LIGHTMAP]));
    at += put_floats(key + at, p, UNIFORM_BASECOLOR, 4);
    at += put_floats(key + at, p, UNIFORM_VERTCOLOR, 4);
    at += put_floats(key + at, p, UNIFORM_COLOR, 4);
    at += put_floats(key + at, p, UNIFORM_DIFFUSETEXMATRIX0, 4);
    at += put_floats(key + at, p, UNIFORM_DIFFUSETEXMATRIX1, 4);
    if (detail && scene) {
        at += sprintf(key + at, " %d%d%d%d", mask[0], mask[1], mask[2], mask[3]);
        at += put_floats(key + at, p, UNIFORM_MODELVIEWPROJECTIONMATRIX, 16);
        if (tess.shader == tr.flareShader) at += sprintf(key + at, " %.8g %.8g %.8g %.8g %.6g %.6g %.6g", tess.xyz[0][0], tess.xyz[0][1], tess.xyz[2][0], tess.xyz[2][1], tess.color[0][0] / 65535.0, tess.color[0][1] / 65535.0, tess.color[0][2] / 65535.0);
    }
    if (detail && p == &tr.shadowmaskShader) {
        static const int names[] = { UNIFORM_VIEWORIGIN, UNIFORM_VIEWFORWARD, UNIFORM_VIEWLEFT, UNIFORM_VIEWUP };
        for (int i = 0; i < 4; i++) { float *v = (float *)(p->uniformBuffer + p->uniformBufferOffsets[names[i]]); at += sprintf(key + at, " %.8g %.8g %.8g", v[0], v[1], v[2]); }
    }
    if (strcmp(here, group) || !scene) { flush_group(); strcpy(group, here); }
    for (int i = 0; i < num_lines; i++) if (!strcmp(lines[i].key, key)) { lines[i].count += count; return; }
    strcpy(lines[num_lines].key, key);
    lines[num_lines++].count = count;
}
static GLuint draw_buffer, read_buffer;
static void bind_buffer(GLenum target, GLuint buffer) { if (target != GL_READ_FRAMEBUFFER) draw_buffer = buffer; if (target != GL_DRAW_FRAMEBUFFER) read_buffer = buffer; }
static const char *buffer_name(GLuint buffer) {
    for (int i = 0; i < tr.numFBOs; i++) if (tr.fbos[i]->frameBuffer == buffer) return tr.fbos[i]->name;
    return "canvas";
}
// with "copies": from where, what, how, and both rectangles
static void copy_buffer(GLint x0, GLint y0, GLint x1, GLint y1, GLint tx0, GLint ty0, GLint tx1, GLint ty1, GLbitfield what, GLenum filter) {
    if (!recording || !copies) return;
    flush_group(); group[0] = 0;
    printf("group %s copy\npass 1 %s %s%s %s - - - %d %d %d %d %d %d %d %d\n", buffer_name(draw_buffer), buffer_name(read_buffer), what & GL_COLOR_BUFFER_BIT ? "color" : "", what & GL_DEPTH_BUFFER_BIT ? "depth" : "",
        filter == GL_LINEAR ? "linear" : "nearest", x0, y0, x1 - x0, y1 - y0, tx0, ty0, tx1 - tx0, ty1 - ty0);
}
static void draw_elements(GLenum mode, GLsizei count, GLenum type, const void *at) { record(count); }
static void draw_arrays(GLenum mode, GLint first, GLsizei count) { record(count); }

void *SDL_GL_GetProcAddress(const char *name) {
    static const struct { const char *name; void *f; } known[] = {
        { "glBindMultiTextureEXT", bind_multi }, { "glGenTextures", gen }, { "glGenBuffers", gen }, { "glGenQueries", gen }, { "glGenFramebuffers", gen },
        { "glGenRenderbuffers", gen }, { "glGenVertexArrays", gen }, { "glCreateProgram", create }, { "glCreateShader", create }, { "glGetUniformLocation", location },
        { "glCheckFramebufferStatus", complete }, { "glCheckNamedFramebufferStatusEXT", NULL }, { "glGetString", text }, { "glGetStringi", text }, { "glEnable", enable },
        { "glDisable", disable }, { "glUseProgram", use_program }, { "glCullFace", cull_side }, { "glGetIntegerv", get_int }, { "glGetShaderiv", get_object }, { "glGetProgramiv", get_object },
        { "glGetQueryObjectuiv", get_query }, { "glGetQueryObjectiv", get_query }, { "glDrawElements", draw_elements }, { "glDrawArrays", draw_arrays },
        { "glColorMask", color_mask }, { "glReadPixels", read_pixels }, { "glBindFramebuffer", bind_buffer }, { "glBlitFramebuffer", copy_buffer },
    };
    if (!strcmp(name, "glCheckNamedFramebufferStatusEXT")) return complete;
    for (int i = 0; i < ARRAY_LEN(known); i++) if (!strcmp(name, known[i].name)) return known[i].f;
    return nop;
}
SDL_bool SDL_GL_ExtensionSupported(const char *name) { return !strcmp(name, "GL_EXT_direct_state_access"); }

void GLimp_Init(qboolean fixed) {
    glConfig.vidWidth = 640; glConfig.vidHeight = 480; glConfig.colorBits = 24; glConfig.depthBits = 24; glConfig.stencilBits = 8; glConfig.windowAspect = 4.0f / 3.0f;
#define GLE(ret, name, ...) qgl##name = SDL_GL_GetProcAddress("gl" #name);
    QGL_1_1_PROCS
    QGL_DESKTOP_1_1_PROCS
    QGL_1_3_PROCS
    QGL_1_5_PROCS
    QGL_2_0_PROCS
    QGL_3_0_PROCS
#undef GLE
}
void GLimp_Shutdown(void) {}
void GLimp_EndFrame(void) {}
void GLimp_Minimize(void) {}
void GLimp_LogComment(char *c) {}
void GLimp_SetGamma(unsigned char r[256], unsigned char g[256], unsigned char b[256]) {}
#define TEXT(name) const char *fallbackShader_##name##_vp = "", *fallbackShader_##name##_fp = "";
TEXT(bokeh) TEXT(calclevels4x) TEXT(depthblur) TEXT(dlight) TEXT(down4x) TEXT(fogpass) TEXT(generic) TEXT(lightall) TEXT(pshadow) TEXT(shadowfill) TEXT(shadowmask) TEXT(ssao) TEXT(texturecolor) TEXT(tonemap) TEXT(greyscale)

// ---- the rest of the engine ----
// musl's random numbers, which are Emscripten's and this port's; they fill the noise table
static unsigned long long seed;
void oracle_srand(unsigned s) { seed = s - 1; }
int oracle_rand(void) { seed = 6364136223846793005ULL * seed + 1; return seed >> 33; }
static int listing;
static void p_printf(int level, const char *fmt, ...) { if (listing) { va_list ap; va_start(ap, fmt); printf("text "); vprintf(fmt, ap); return; } if (level < PRINT_WARNING || !getenv("ORACLE_LOUD")) return; va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); }
static __attribute__((noreturn)) void p_error(int code, const char *fmt, ...) { va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); fprintf(stderr, "\n"); exit(1); }
void Com_Error(int code, const char *fmt, ...) { va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); fprintf(stderr, "\n"); exit(1); }
void Com_Printf(const char *fmt, ...) {}
static int p_time(void) { return 0; }
static void *p_hunk(int size, ha_pref pref) { return calloc(1, size + 16); }
static void *p_alloc(int size) { return calloc(1, size + 16); }
static void p_free(void *p) { free(p); }
static void p_nothing(void) {}
static struct { char name[64], value[64]; } wanted[32];
static int num_wanted;
static cvar_t cvars[1024];
static int num_cvars;
static void cvar_assign(cvar_t *c, const char *value) { c->string = strdup(value); c->value = atof(value); c->integer = atoi(value); }
static cvar_t *p_cvar(const char *name, const char *value, int flags) {
    for (int i = 0; i < num_cvars; i++) if (!strcmp(cvars[i].name, name)) return &cvars[i];
    for (int i = 0; i < num_wanted; i++) if (!strcmp(wanted[i].name, name)) value = wanted[i].value;
    cvar_t *c = &cvars[num_cvars++];
    c->name = strdup(name);
    cvar_assign(c, value);
    return c;
}
static void p_cvar_set(const char *name, const char *value) { cvar_assign(p_cvar(name, value, 0), value); }
static void p_cvar_range(cvar_t *c, float a, float b, qboolean whole) {}
static void p_cvar_text(cvar_t *c, const char *d) {}
static int p_cvar_int(const char *name) { return p_cvar(name, "0", 0)->integer; }
static void p_command(const char *name, void (*f)(void)) {}
static long p_read(const char *name, void **out) {
    char path[1024]; const char *real = name, *here = strrchr(script_list, '/'); int broken = 0;
    // made-up files: the skeletal models, MD3s without frames, and a probe's picture
    if (!strcmp(name, "synthetic/broken.md3") || !strcmp(name, "synthetic/half_1.md3")) { real = "models/players/sarge/head.md3"; broken = 1; }
    if (!strcmp(name, "synthetic/half.md3")) real = "models/players/sarge/head.md3";
    if (!strcmp(name, "synthetic/half_2.md3")) real = "models/players/sarge/head_2.md3";
    snprintf(path, sizeof path, "%s/%s", data_dir, real);
    if (real == name && !strncmp(name, "synthetic/", 10)) snprintf(path, sizeof path, "%.*s/models/%s", (int)(here - script_list), script_list, name + 10);
    if (p_cvar_int("probefile") && !strcmp(name, "cubemaps/oa_dm1/001.dds")) snprintf(path, sizeof path, "%.*s/models/probe.dds", (int)(here - script_list), script_list);
    FILE *f = fopen(path, "rb");
    if (!f) { if (out) *out = NULL; return -1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    if (out) { char *b = calloc(1, n + 1); fread(b, 1, n, f); if (broken) ((int *)b)[19] = 0; *out = b; }
    fclose(f);
    return n;
}
static qboolean p_exists(const char *name) { return p_read(name, NULL) >= 0; }
static char **p_list(const char *folder, const char *ext, int *count) {
    static char *names[2048]; char line[256]; int n = 0;
    FILE *f = fopen(script_list, "r"); if (!f) p_error(0, "no %s", script_list);
    if (!strcmp(folder, "scripts") && !strcmp(ext, ".shader")) while (fgets(line, sizeof line, f)) { line[strcspn(line, "\n")] = 0; names[n++] = strdup(line); }
    fclose(f); names[n] = NULL; *count = n;
    return names;
}
static void p_list_free(char **list) {}
static long p_ftol(float f) { return lrintf(f); }  // Q_ftol where there is no assembler version
static qboolean p_low(void) { return qfalse; }
static void picture(const char *name, byte **pic, int *w, int *h) { *pic = NULL; if (!p_exists(name)) return; *pic = malloc(64); memset(*pic, 255, 64); *w = *h = 4; }
void R_LoadBMP(const char *name, byte **pic, int *w, int *h) { picture(name, pic, w, h); }
void R_LoadJPG(const char *name, byte **pic, int *w, int *h) { picture(name, pic, w, h); }
void R_LoadPCX(const char *name, byte **pic, int *w, int *h) { picture(name, pic, w, h); }
void R_LoadPNG(const char *name, byte **pic, int *w, int *h) { picture(name, pic, w, h); }
void R_LoadPVR(const char *name, byte **pic, int *w, int *h) { *pic = NULL; }
void R_LoadTGA(const char *name, byte **pic, int *w, int *h) { picture(name, pic, w, h); }
void RE_SaveJPG(char *name, int q, int w, int h, byte *b, int pad) {}
size_t RE_SaveJPGToBuffer(byte *b, size_t n, int q, int w, int h, byte *i, int pad) { return 0; }

// ---- the scene of painter_tests.blood ----
static void facing(float yaw, float pitch, vec3_t axis[3]) {
    double y = (double)yaw * M_PI / 180.0, p = (double)pitch * M_PI / 180.0;
    float sy = sin(y), cy = cos(y), sp = sin(p), cp = cos(p);
    VectorSet(axis[0], cp * cy, cp * sy, -sp); VectorSet(axis[1], -sy, cy, 0); VectorSet(axis[2], sp * cy, sp * sy, cp);
}
static refEntity_t attach(refEntity_t *parent, qhandle_t model, const char *tag) {
    orientation_t at; refEntity_t e; memset(&e, 0, sizeof e);
    R_LerpTag(&at, parent->hModel, parent->oldframe, parent->frame, 1.0f - parent->backlerp, tag);
    e.hModel = model; memset(e.shaderRGBA, 255, 4);
    VectorCopy(parent->origin, e.origin);
    for (int i = 0; i < 3; i++) VectorMA(e.origin, at.origin[i], parent->axis[i], e.origin);
    MatrixMultiply(at.axis, parent->axis, e.axis);
    return e;
}
int main(int argc, char **argv) {
    data_dir = argv[1]; script_list = argv[2];
    char map[64]; float ox, oy, oz, yaw, pitch; int time; char options[512], line[1024];
    if (!fgets(line, sizeof line, stdin)) return 0;
    if (sscanf(line, "%63s %f %f %f %f %f %d %511[^\n]", map, &ox, &oy, &oz, &yaw, &pitch, &time, options) != 8) p_error(0, "bad line %s", line);
    for (char *o = strtok(options, " "); o; o = strtok(NULL, " ")) {
        char *eq = strchr(o, '='); if (!eq) continue;
        *eq = 0; strcpy(wanted[num_wanted].name, o); strcpy(wanted[num_wanted++].value, eq + 1);
    }
    refimport_t p; memset(&p, 0, sizeof p);
    for (int i = 0; i < sizeof p / sizeof(void *); i++) ((void **)&p)[i] = p_nothing;
    p.Printf = p_printf; p.Error = p_error; p.Milliseconds = p_time; p.Hunk_Alloc = p_hunk; p.Hunk_AllocateTempMemory = p_alloc; p.Hunk_FreeTempMemory = p_free;
    p.Malloc = p_alloc; p.Free = p_free; p.Cvar_Get = p_cvar; p.Cvar_Set = p_cvar_set; p.Cvar_CheckRange = p_cvar_range; p.Cvar_SetDescription = p_cvar_text;
    p.Cvar_VariableIntegerValue = p_cvar_int; p.Cmd_AddCommand = p_command; p.FS_ReadFile = p_read; p.FS_FreeFile = p_free; p.FS_ListFiles = p_list;
    p.FS_FreeFileList = p_list_free; p.FS_FileExists = p_exists; p.ftol = p_ftol; p.Sys_LowPhysicalMemory = p_low;
    refexport_t *re = GetRefAPI(REF_API_VERSION, &p);
    if (!re) p_error(0, "no renderer");
    glconfig_t config;
    re->BeginRegistration(&config);
    char path[128]; snprintf(path, sizeof path, "maps/%s.bsp", map);
    recording = p_cvar_int("probes");
    printf("frame %s", line);
    re->LoadWorld(path);
    flush_group();
    recording = 0;
    #define PLAYER "models/players/sarge/"
    qhandle_t legs = re->RegisterModel(PLAYER "lower.md3"), torso = re->RegisterModel(PLAYER "upper.md3"), head = re->RegisterModel(PLAYER "head.md3"), gun = re->RegisterModel("models/weapons2/shotgun/shotgun.md3");
    qhandle_t skins[3] = { re->RegisterSkin(PLAYER "lower_default.skin"), re->RegisterSkin(PLAYER "upper_default.skin"), re->RegisterSkin(PLAYER "head_default.skin") };
    qhandle_t disc = R_FindShader("railDisc", LIGHTMAP_NONE, qtrue)->index, core = R_FindShader("railCore", LIGHTMAP_NONE, qtrue)->index;
    if (p_cvar_int("listing")) {
        static const char *models[] = { "models/none.md3", "synthetic/floats.mdr", "synthetic/packed.mdr", "synthetic/floats.iqm", "synthetic/bytes.iqm", "synthetic/broken.md3", "synthetic/half.md3", PLAYER "lower", PLAYER "lower.mdr", "models/weapons2/shotgun/shotgun.md3" };
        for (int i = 0; i < ARRAY_LEN(models); i++) re->RegisterModel(models[i]);
        re->RegisterSkin("models/none.skin"); re->RegisterSkin("railCore"); re->RegisterSkin("textures/none/none.tga"); re->RegisterSkin(PLAYER "head_red.skin");
        listing = 1; R_Modellist_f(); R_SkinList_f(); listing = 0;
    }
    re->EndRegistration();
    detail = p_cvar_int("detail"); copies = p_cvar_int("copies");
    int frames = p_cvar_int("frames") ? p_cvar_int("frames") : 2, eyes = p_cvar_int("r_anaglyphMode") ? 2 : 1;
    vec3_t axis[3], level[3], origin = { ox, oy, oz };
    facing(yaw, pitch, axis); facing(yaw, 0, level);
    for (int n = 0; n < frames; n++) for (int eye = 0; eye < eyes; eye++) {
        // earlier frames clear things up and let flares fade in; the last is the one to compare
        recording = n == frames - 1;
        re->BeginFrame(eyes == 1 ? STEREO_CENTER : eye ? STEREO_RIGHT : STEREO_LEFT);
        re->ClearScene();
        int looks = p_cvar_int("looks");
        refEntity_t lower, e; memset(&lower, 0, sizeof lower); memset(lower.shaderRGBA, 255, 4);
        lower.hModel = legs; lower.customSkin = skins[0]; lower.frame = 112; lower.oldframe = 113; lower.backlerp = 0.5f; lower.renderfx = looks; lower.shadowPlane = oz - 24;
        VectorMA(origin, 90, level[0], lower.origin); VectorMA(lower.origin, 20, axis[1], lower.origin);
        facing(yaw + 150, 0, lower.axis);
        re->AddRefEntityToScene(&lower);
        refEntity_t upper = attach(&lower, torso, "tag_torso");
        upper.customSkin = skins[1]; upper.renderfx = looks; upper.shadowPlane = lower.shadowPlane; upper.frame = upper.oldframe = 151;
        re->AddRefEntityToScene(&upper);
        e = attach(&upper, head, "tag_head"); e.customSkin = skins[2]; re->AddRefEntityToScene(&e);
        e = attach(&upper, gun, "tag_weapon"); re->AddRefEntityToScene(&e);
        memset(&e, 0, sizeof e); e.reType = RT_RAIL_RINGS; e.customShader = disc;
        VectorMA(origin, 60, axis[0], e.oldorigin); VectorMA(e.oldorigin, -20, axis[1], e.oldorigin);
        VectorMA(origin, 260, axis[0], e.origin); VectorMA(e.origin, -60, axis[1], e.origin);
        e.shaderRGBA[0] = 0x40; e.shaderRGBA[1] = 0xff; e.shaderRGBA[2] = 0x40; e.shaderRGBA[3] = 0xff;
        re->AddRefEntityToScene(&e);
        e.reType = RT_RAIL_CORE; e.customShader = core; e.shaderRGBA[0] = 0xff; e.shaderRGBA[1] = 0x40;
        re->AddRefEntityToScene(&e);
        re->AddLightToScene(origin, 0, 1, 1, 1);
        if (p_cvar_int("light")) { vec3_t at; VectorMA(origin, 80, axis[0], at); re->AddLightToScene(at, 250, 1.0f, 0.6f, 0.3f); }
        // a portal's surface, and where its picture is taken from and in which direction
        float o[7];
        if (sscanf(p_cvar("portal", "", 0)->string, "%f,%f,%f,%f,%f,%f,%f", o, o + 1, o + 2, o + 3, o + 4, o + 5, o + 6) == 7) {
            memset(&e, 0, sizeof e); e.reType = RT_PORTALSURFACE; VectorCopy(o, e.origin); VectorCopy(o + 3, e.oldorigin); facing(o[6], 0, e.axis);
            re->AddRefEntityToScene(&e);
        }
        refdef_t def; memset(&def, 0, sizeof def);
        def.width = 640; def.height = 480; def.fov_x = 90; def.fov_y = 73.739795f; def.time = time - (frames - 1 - n) * 1000 * (frames > 2);
        VectorCopy(origin, def.vieworg); def.vieworg[2] += 26;
        memcpy(def.viewaxis, axis, sizeof axis);
        re->RenderScene(&def);
        if (eye == eyes - 1) re->EndFrame(NULL, NULL);
        flush_group();
    }
    return 0;
}

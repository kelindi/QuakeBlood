// Runs the C renderer's front end on fixed inputs and prints what it did, for the Blood tests to
// compare with. build.sh copies the C sources out, compiles them with this file and runs it.
#include "tr_local.h"
#include "oracle_stubs.h"

static uint32_t seed;
static uint32_t next(void) { seed = seed * 1103515245u + 12345u; return (seed >> 8) & 0xffff; }
static float between(float lo, float hi) { return (float)((double)lo + ((double)hi - (double)lo) * next() / 65536.0); }

static const float yaws[6][2] = { {1, 0}, {0.6f, 0.8f}, {-0.8f, 0.6f}, {-0.28f, -0.96f}, {0, -1}, {0.8f, -0.6f} };
static const float pitches[4][2] = { {1, 0}, {0.96f, 0.28f}, {0.8f, -0.6f}, {0.96f, -0.28f} };
static void make_axis(vec3_t a[3], int y, int p) {
    float cy = yaws[y][0], sy = yaws[y][1], cp = pitches[p][0], sp = pitches[p][1];
    VectorSet(a[0], cp * cy, cp * sy, -sp); VectorSet(a[1], -sy, cy, 0); VectorSet(a[2], sp * cy, sp * sy, cp);
}

static int surface_number(void *data) {
    for (int i = 0; i < tr.world->numsurfaces; i++) if ((void *)tr.world->surfaces[i].data == data) return i;
    return -1;
}
static int by_value(const void *a, const void *b) { uint32_t x = *(uint32_t *)a, y = *(uint32_t *)b; return x < y ? -1 : x > y; }

static int detail_view(drawSurf_t *surfs, int count);

// Each world or brush surface is entity, surface number, fog and dynamic-light flag; sorted, then hashed.
void R_AddDrawSurfCmd(drawSurf_t *surfs, int count) {
    static uint32_t world[32768], brush[32768];
    int nw = 0, nb = 0, np = 0, poly = 0, grid_indexes = 0; uint32_t grid = FNV;
    if (detail_view(surfs, count)) return;
    for (int i = 0; i < count; i++) {
        int entity, fog, lit, ps; shader_t *sh;
        R_DecomposeSort(surfs[i].sort, &entity, &sh, &fog, &lit, &ps);
        surfaceType_t t = *surfs[i].surface;
        if (t == SF_FACE || t == SF_GRID || t == SF_TRIANGLES || t == SF_FLARE) {
            uint32_t key = (uint32_t)surface_number(surfs[i].surface) << 6 | fog << 1 | lit;
            if (entity == REFENTITYNUM_WORLD) world[nw++] = key; else brush[nb++] = key;
        } else if (t == SF_POLY) { np++; poly = sh->index << 8 | fog; }
    }
    qsort(world, nw, 4, by_value); qsort(brush, nb, 4, by_value);
    uint32_t hw = FNV, hb = FNV;
    backEnd.viewParms = tr.viewParms; backEnd.or = tr.viewParms.world;
    for (int i = 0; i < nw; i++) {
        hw = mix(hw, world[i]);
        surfaceType_t *d = tr.world->surfaces[world[i] >> 6].data;
        if (*d != SF_GRID) continue;
        RB_BeginSurface(tr.defaultShader, 0, 0);
        rb_surfaceTable[SF_GRID](d);
        grid_indexes += tess.numIndexes;
        for (int k = 0; k < tess.numIndexes; k++) grid = mix3(grid, tess.xyz[tess.indexes[k]]);
    }
    for (int i = 0; i < nb; i++) hb = mix(hb, brush[i]);
    printf("view %d %d %08x %d %08x %d %08x %d %x", tr.pc.c_leafs, nw, hw, nb, hb, grid_indexes, grid, np, poly);
    hexf(tr.viewParms.zFar); hex3(tr.viewParms.or.origin);
    for (int i = 0; i < 3; i++) hex3(tr.viewParms.or.axis[i]);
    uint32_t matrix = FNV, project = FNV;
    for (int i = 0; i < 16; i++) { matrix = mixf(matrix, tr.viewParms.world.modelMatrix[i]); project = mixf(project, tr.viewParms.projectionMatrix[i]); }
    // The product both sides hand to the graphics card.
    float *a = tr.viewParms.world.modelMatrix, *b = tr.viewParms.projectionMatrix; uint32_t both = FNV;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++)
        both = mixf(both, a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j] + a[i * 4 + 3] * b[12 + j]);
    printf(" %08x %08x %08x\n", matrix, project, both);
    tr.pc.c_leafs = 0;
    for (int e = 0; e < tr.refdef.num_entities; e++) {
        trRefEntity_t *ent = &tr.refdef.entities[e];
        if (ent->e.reType != RT_MODEL) continue;
        model_t *m = R_GetModelByHandle(ent->e.hModel);
        if (m->type != MOD_MESH) continue;
        int lod = -1, seen = 0, fog = 0; uint32_t shaders = FNV;
        for (int i = 0; i < count; i++) {
            int entity, f, lit, ps; shader_t *sh;
            R_DecomposeSort(surfs[i].sort, &entity, &sh, &f, &lit, &ps);
            if (entity != e) continue;
            seen++; fog = f; shaders = mix(shaders, sh->index);
            for (int l = 0; l < m->numLods; l++) for (int s = 0; s < m->mdv[l]->numSurfaces; s++)
                if (lod < 0 && ((void *)&m->mdv[l]->vaoSurfaces[s] == (void *)surfs[i].surface || (void *)&m->mdv[l]->surfaces[s] == (void *)surfs[i].surface)) lod = l;
        }
        if (!seen) continue;
        printf("entity %d %d %d %d %08x", e, lod, seen, fog, shaders);
        hex3(ent->ambientLight); hex3(ent->directedLight); hex3(ent->modelLightDir); printf("\n");
    }
}

static void print_world(const char *name) {
    world_t *w = tr.world;
    uint32_t xyz = FNV, st = FNV, lm = FNV, col = FNV, nor = FNV, tan = FNV, idx = FNV, cull = FNV, grid = FNV, fogs = FNV, dirs = FNV, wide = FNV;
    int nv = 0, ni = 0;
    for (int i = 0; i < w->numsurfaces; i++) {
        msurface_t *s = &w->surfaces[i];
        surfaceType_t t = *s->data;
        cull = mix(mix(cull, s->fogIndex), s->shader->index);
        if (t == SF_FLARE) { srfFlare_t *f = (srfFlare_t *)s->data; cull = mix3(mix3(mix3(cull, f->origin), f->normal), f->color); }
        if (t != SF_FACE && t != SF_GRID && t != SF_TRIANGLES) continue;
        srfBspSurface_t *b = (srfBspSurface_t *)s->data;
        nv += b->numVerts; ni += b->numIndexes;
        cull = mix(cull, s->cullinfo.type);
        if (s->cullinfo.type & CULLINFO_BOX) cull = mix3(mix3(cull, s->cullinfo.bounds[0]), s->cullinfo.bounds[1]);
        if (s->cullinfo.type & CULLINFO_SPHERE) cull = mixf(mix3(cull, s->cullinfo.localOrigin), s->cullinfo.radius);
        if (s->cullinfo.type & CULLINFO_PLANE) cull = mixf(mix3(cull, s->cullinfo.plane.normal), s->cullinfo.plane.dist);
        for (int k = 0; k < b->numVerts; k++) {
            srfVert_t *v = &b->verts[k];
            xyz = mix3(xyz, v->xyz); st = mixf(mixf(st, v->st[0]), v->st[1]); lm = mixf(mixf(lm, v->lightmap[0]), v->lightmap[1]);
            for (int c = 0; c < 4; c++) { col = mix(col, v->color[c]); tan = mix(tan, (uint16_t)v->tangent[c]); }
            for (int c = 0; c < 3; c++) { nor = mix(nor, (uint16_t)v->normal[c]); if (w->lightGridData) dirs = mix(dirs, (uint16_t)v->lightdir[c]); }
        }
        for (int k = 0; k < b->numIndexes; k++) idx = mix(idx, b->indexes[k]);
        if (t == SF_GRID) {
            grid = mix(mix(grid, b->width), b->height);
            for (int k = 0; k < b->width; k++) grid = mixf(grid, b->widthLodError[k]);
            for (int k = 0; k < b->height; k++) grid = mixf(grid, b->heightLodError[k]);
            grid = mixf(mix3(grid, b->lodOrigin), b->lodRadius);
        }
    }
    for (int i = 1; i < w->numfogs; i++) {
        fog_t *f = &w->fogs[i];
        fogs = mix(mixf(mix(mix3(mix3(fogs, f->bounds[0]), f->bounds[1]), f->colorInt), f->tcScale), f->hasSurface);
        if (f->hasSurface) for (int k = 0; k < 4; k++) fogs = mixf(fogs, f->surface[k]);
    }
    uint32_t light = FNV;
    if (w->lightGridData) for (int i = 0; i < w->lightGridBounds[0] * w->lightGridBounds[1] * w->lightGridBounds[2] * 8; i++) light = mix(light, w->lightGridData[i]);
    if (w->lightGrid16) for (int i = 0; i < w->lightGridBounds[0] * w->lightGridBounds[1] * w->lightGridBounds[2] * 6; i++) wide = mix(wide, w->lightGrid16[i]);
    printf("map %s %d %d %d %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %d %08x %08x %08x\n", name, w->numsurfaces, nv, ni, xyz, st, lm, col, nor, tan, idx, cull, grid, fogs, light, image_count, image_hash, dirs, wide);
}

static void add_model(qhandle_t m, const float *origin, int y, int frame, int old, float back, int fx) {
    refEntity_t e; memset(&e, 0, sizeof e);
    e.reType = RT_MODEL; e.hModel = m; VectorCopy(origin, e.origin); make_axis(e.axis, y, 0);
    e.frame = frame; e.oldframe = old; e.backlerp = back; e.renderfx = fx;
    RE_AddRefEntityToScene(&e);
}
static void clear_frame(void) { R_InitNextFrame(); tr.refdef.numDrawSurfs = 0; RE_ClearScene(); }

static void run_map(const char *path, const char *name, int views) {
    reset_shaders();
    image_hash = FNV; image_count = 0; tr.worldMapLoaded = qfalse; tr.numLightmaps = 0; tr.viewCount = 0;
    R_ModelInit();
    memset(&tr.refdef, 0, sizeof tr.refdef);
    for (int i = 0; i < MAX_VISCOUNTS; i++) tr.visClusters[i] = -2;
    RE_LoadWorldMap(path);
    int brush_models = tr.numModels - 1;
    print_world(name);
    world_t *w = tr.world;
    qhandle_t models[4] = { RE_RegisterModel("models/weapons2/shotgun/shotgun.md3"), RE_RegisterModel("models/powerups/health/mega_sphere.md3"),
        RE_RegisterModel("models/players/sarge/lower.md3"), RE_RegisterModel("models/weapons2/rocketl/rocketl.md3") };
    float *lo = w->bmodels[0].bounds[0], *hi = w->bmodels[0].bounds[1];
    seed = 12345;
    if (w->lightGridData) for (int i = 0; i < 12; i++) {
        vec3_t p, a, d, dir; for (int k = 0; k < 3; k++) p[k] = between(lo[k], hi[k]);
        R_LightForPoint(p, a, d, dir);
        printf("light"); hex3(a); hex3(d); hex3(dir); printf("\n");
    }
    // Decals around random leaf centres, thrown along straight and slanted directions.
    int leafs = w->numnodes - w->numDecisionNodes;
    for (int i = 0; i < 24; i++) {
        mnode_t *leaf = &w->nodes[w->numDecisionNodes + next() % leafs];
        vec3_t c, dir, axis[3], poly[4], proj; markFragment_t frags[128]; static vec3_t points[384];
        for (int k = 0; k < 3; k++) c[k] = (leaf->mins[k] + leaf->maxs[k]) * 0.5f;
        make_axis(axis, i % 6, i % 4);
        VectorCopy(axis[i % 3], dir); if (i % 2) VectorNegate(dir, dir);
        float r = 8 + i;
        float *u = axis[(i % 3 + 1) % 3], *v = axis[(i % 3 + 2) % 3];
        for (int k = 0; k < 3; k++) {
            poly[0][k] = c[k] - r * u[k] - r * v[k]; poly[1][k] = c[k] + r * u[k] - r * v[k];
            poly[2][k] = c[k] + r * u[k] + r * v[k]; poly[3][k] = c[k] - r * u[k] + r * v[k];
        }
        VectorScale(dir, 200, proj);
        int n = R_MarkFragments(4, (const vec3_t *)poly, proj, 384, points[0], 128, frags);
        uint32_t h = FNV; int total = 0;
        for (int k = 0; k < n; k++) {
            h = mix(mix(h, frags[k].firstPoint), frags[k].numPoints); total += frags[k].numPoints;
            for (int j = 0; j < frags[k].numPoints; j++) h = mix3(h, points[frags[k].firstPoint + j]);
        }
        printf("marks %d %d %08x\n", n, total, h);
    }
    for (int i = 0; i < views; i++) {
        mnode_t *leaf = &w->nodes[w->numDecisionNodes + next() % leafs];
        refdef_t rd; memset(&rd, 0, sizeof rd);
        rd.width = 640; rd.height = 480; rd.fov_x = 90; rd.fov_y = 73.739795f; rd.time = 1000 * i;
        for (int k = 0; k < 3; k++) rd.vieworg[k] = (leaf->mins[k] + leaf->maxs[k]) * 0.5f;
        make_axis(rd.viewaxis, i % 6, i % 4);
        if (i % 5 == 4) rd.areamask[0] = 0xfe;
        clear_frame();
        for (int k = 1; k < brush_models && k <= 60; k++) { vec3_t zero = {0, 0, 0}; add_model(RE_RegisterModel(va("*%d", k)), zero, 0, 0, 0, 0, 0); }
        for (int k = 0; k < 4; k++) {
            vec3_t p; VectorMA(rd.vieworg, 60 + 150 * k, rd.viewaxis[0], p); VectorMA(p, 20 * k - 30, rd.viewaxis[1], p);
            add_model(models[k], p, (i + k) % 6, k == 2 ? 82 + i % 4 : 0, k == 2 ? 83 : 0, 0.25f, k == 3 ? RF_WRAP_FRAMES : 0);
        }
        for (int k = 0; k < 3; k++) {
            vec3_t p; VectorMA(rd.vieworg, 100 * k, rd.viewaxis[k], p);
            RE_AddLightToScene(p, 120 + 60 * k, 1, 0.5f, 0.25f * k);
        }
        polyVert_t pv[4]; memset(pv, 0, sizeof pv);
        for (int k = 0; k < 4; k++) VectorMA(rd.vieworg, 50 + 30 * k, rd.viewaxis[k % 3], pv[k].xyz);
        RE_AddPolyToScene(1, 4, pv, 1);
        tr.pc.c_leafs = 0;
        RE_RenderScene(&rd);
    }
}

// The largest upright face of model 0 becomes a portal, seen from in front of it.
static void run_portal(int kind) {
    world_t *w = tr.world; int best = -1; float size = 0;
    for (int i = 0; i < w->numWorldSurfaces; i++) {
        msurface_t *s = &w->surfaces[i];
        if (*s->data != SF_FACE || fabsf(s->cullinfo.plane.normal[2]) > 0.1f || ((srfBspSurface_t *)s->data)->numVerts > 60) continue;
        vec3_t d; VectorSubtract(s->cullinfo.bounds[1], s->cullinfo.bounds[0], d);
        if (d[0] + d[1] + d[2] > size) { size = d[0] + d[1] + d[2]; best = i; }
    }
    msurface_t *s = &w->surfaces[best]; shader_t *keep = s->shader, portal = *keep;
    portal.sort = SS_PORTAL; portal.index = portal.sortedIndex = 0; portal.cullType = CT_TWO_SIDED; tr.sortedShaders[0] = &portal; s->shader = &portal;
    vec3_t c, eye; VectorAdd(s->cullinfo.bounds[0], s->cullinfo.bounds[1], c); VectorScale(c, 0.5f, c);
    VectorMA(c, 60, s->cullinfo.plane.normal, eye);
    refdef_t rd; memset(&rd, 0, sizeof rd);
    rd.width = 640; rd.height = 480; rd.fov_x = 90; rd.fov_y = 73.739795f; rd.time = 1500; VectorCopy(eye, rd.vieworg);
    VectorNegate(s->cullinfo.plane.normal, rd.viewaxis[0]); VectorSet(rd.viewaxis[2], 0, 0, 1); CrossProduct(rd.viewaxis[2], rd.viewaxis[0], rd.viewaxis[1]);
    clear_frame();
    refEntity_t e; memset(&e, 0, sizeof e); e.reType = RT_PORTALSURFACE; make_axis(e.axis, 3, 1); VectorCopy(c, e.origin); VectorCopy(c, e.oldorigin);
    if (kind) { mnode_t *leaf = &w->nodes[w->numDecisionNodes + 40]; for (int k = 0; k < 3; k++) e.oldorigin[k] = (leaf->mins[k] + leaf->maxs[k]) * 0.5f; }
    if (kind == 2) { e.oldframe = 1; e.frame = 20; }
    if (kind == 3) { e.oldframe = 1; e.skinNum = 30; }
    if (kind == 4) e.skinNum = 45;
    RE_AddRefEntityToScene(&e);
    printf("portal %d %d\n", kind, best);
    tr.pc.c_leafs = 0;
    RE_RenderScene(&rd);
    s->shader = keep; tr.sortedShaders[0] = tr.defaultShader;
}

static void run_model(const char *name) {
    model_t *m = R_GetModelByHandle(RE_RegisterModel(name));
    if (m->type != MOD_MESH) { printf("model %s bad\n", name); return; }
    uint32_t h = FNV, tan = FNV, tags = FNV, bounds = FNV; int surfaces = 0, verts = 0;
    for (int l = 0; l < m->numLods; l++) {
        mdvModel_t *d = m->mdv[l];
        for (int f = 0; f < d->numFrames; f++) bounds = mixf(mix3(mix3(mix3(bounds, d->frames[f].bounds[0]), d->frames[f].bounds[1]), d->frames[f].localOrigin), d->frames[f].radius);
        for (int s = 0; s < d->numSurfaces; s++) {
            mdvSurface_t *u = &d->surfaces[s];
            surfaces++; verts += u->numVerts;
            for (char *c = u->name; *c; c++) h = mix(h, *c);
            h = mix(h, u->numShaderIndexes);
            for (int i = 0; i < u->numIndexes; i++) h = mix(h, u->indexes[i]);
            for (int i = 0; i < u->numVerts; i++) h = mixf(mixf(h, u->st[i].st[0]), u->st[i].st[1]);
            for (int i = 0; i < u->numVerts * d->numFrames; i++) {
                h = mix3(h, u->verts[i].xyz);
                for (int c = 0; c < 4; c++) tan = mix(tan, (uint16_t)u->verts[i].tangent[c]);
            }
        }
    }
    mdvModel_t *d = m->mdv[0];
    seed = 99;
    for (int t = 0; t < d->numTags; t++) for (int k = 0; k < 8; k++) {
        orientation_t o; int a = next() % (d->numFrames + 2), b = next() % (d->numFrames + 2); float frac = between(0, 1);
        R_LerpTag(&o, m->index, a, b, frac, d->tagNames[t].name);
        tags = mix3(mix3(mix3(mix3(tags, o.origin), o.axis[0]), o.axis[1]), o.axis[2]);
    }
    printf("model %s %d %d %d %d %d %08x %08x %08x %08x\n", name, m->numLods, d->numFrames, d->numTags, surfaces, verts, h, tan, bounds, tags);
}

static void set_view(void) {
    memset(&backEnd.viewParms, 0, sizeof backEnd.viewParms);
    make_axis(backEnd.viewParms.or.axis, 1, 1); VectorSet(backEnd.viewParms.or.origin, 10, 20, 30); backEnd.viewParms.zFar = 1000;
}
static void effect(const char *name, int kind, float rotation, qboolean mirror) {
    static trRefEntity_t e; memset(&e, 0, sizeof e);
    set_view(); backEnd.viewParms.isMirror = mirror;
    e.e.reType = kind; VectorSet(e.e.origin, 200, 40, 10); VectorSet(e.e.oldorigin, 80, 120, 50);
    e.e.radius = 12; e.e.rotation = rotation; e.e.shaderRGBA[0] = 200; e.e.shaderRGBA[1] = 101; e.e.shaderRGBA[2] = 50; e.e.shaderRGBA[3] = 255;
    backEnd.currentEntity = &e;
    RB_BeginSurface(tr.defaultShader, 0, 0); memset(tess.color, 0, sizeof tess.color);
    surfaceType_t t = SF_ENTITY; rb_surfaceTable[SF_ENTITY](&t);
    if (kind != RT_BEAM) dump_tess(name, 0);
}
static void sky(float height) {
    static shader_t s; static shaderStage_t stage; static image_t box; memset(&s, 0, sizeof s);
    s.isSky = qtrue; s.sky.cloudHeight = height; for (int i = 0; i < 6; i++) s.sky.outerbox[i] = &box; s.stages[0] = &stage;
    set_view();
    R_InitSkyTexCoords(height); backEnd.viewParms.zFar = 1000;
    RB_BeginSurface(&s, 0, 0); memset(tess.color, 0, sizeof tess.color);
    static const float v[6][3] = { {500, 300, 420}, {480, 420, 120}, {700, -100, 300}, {-300, 80, 600}, {90, 200, 700}, {60, 600, -200} };
    for (int i = 0; i < 6; i++) { VectorCopy(v[i], tess.xyz[i]); tess.indexes[i] = i; }
    tess.numVertexes = tess.numIndexes = 6;
    printf("sky\n"); RB_StageIteratorSky();
}

#include "oracle_scenes.h"
static int detail_view(drawSurf_t *surfs, int count) { if (quiet) return 1; if (detail) print_look(surfs, count); return detail; }

int main(int argc, char **argv) {
    start(argv[1]);
    const char *mode = argv[2];
    if (!strcmp(mode, "maps")) {
        for (int i = 3; i < argc; i++) {
            char path[256]; snprintf(path, sizeof path, "maps/%s.bsp", argv[i]);
            run_map(path, argv[i], 8);
            if (i % 12 == 3) for (int k = 0; k < 5; k++) run_portal(k);
        }
    } else if (!strcmp(mode, "models")) {
        static char line[256]; while (fgets(line, sizeof line, stdin)) { line[strcspn(line, "\n")] = 0; run_model(line); }
    } else if (!strcmp(mode, "skeletons")) {
        synthetic_dir = argv[3]; run_skeletons();
    } else if (!strcmp(mode, "settings")) {
        static char line[256]; synthetic_dir = argv[3];
        while (fgets(line, sizeof line, stdin)) { char map[64], list[128], path[128]; if (sscanf(line, "%63s %127s", map, list) != 2) continue; snprintf(path, sizeof path, "maps/%s.bsp", map); run_settings(path, map, list); }
    } else if (!strcmp(mode, "effects")) {
        effect("sprite", RT_SPRITE, 0, qfalse); effect("turned", RT_SPRITE, 33, qfalse); effect("mirrored", RT_SPRITE, 0, qtrue);
        effect("beam", RT_BEAM, 0, qfalse); effect("core", RT_RAIL_CORE, 0, qfalse); effect("rings", RT_RAIL_RINGS, 0, qfalse); effect("lightning", RT_LIGHTNING, 0, qfalse);
        sky(512); sky(128);
    }
    return 0;
}

// Scenes under many settings: every view they make, shadow maps and probes included, with
// skeletal models, sprites and a missing model in them. Also the skeletal models by themselves.
static int detail, quiet;
static FBO_t fbos[32];

static void set(const char *name, float v) {
#define X(n, d) if (!strcmp(name, #n)) { n->value = v; n->integer = (int)v; return; }
    CVARS
#undef X
    ri_error(0, "no setting %s", name);
}
static void defaults(void) {
#define X(n, d) n->value = d; n->integer = (int)(d);
    CVARS
#undef X
    glRefConfig.framebufferObject = qtrue; glRefConfig.depthClamp = qtrue;
}
static void targets(void) {
    for (int i = 0; i < 16; i++) { tr.pshadowFbos[i] = &fbos[i]; fbos[i].width = fbos[i].height = PSHADOW_MAP_SIZE; }
    for (int i = 0; i < 4; i++) { tr.sunShadowFbo[i] = &fbos[16 + i]; fbos[16 + i].width = fbos[16 + i].height = r_shadowMapSize->integer; }
    tr.renderCubeFbo = &fbos[20]; fbos[20].width = fbos[20].height = r_cubemapSize->integer;
    tr.shadowShader = find("<stencil shadow>", LIGHTMAP_NONE); tr.projectionShadowShader = find("projectionShadow", LIGHTMAP_NONE);
}

typedef struct { uint32_t key, rest[4]; } look_t;
static int by_look(const void *a, const void *b) { return memcmp(a, b, 4) ? by_value(a, b) : 0; }

// One view: its settings, matrix, and hashes of its world surfaces and of its entity surfaces in drawing order.
static void print_look(drawSurf_t *surfs, int count) {
    static look_t world[65536];
    int nw = 0, ne = 0; uint32_t he = FNV, hw = FNV;
    for (int i = 0; i < count; i++) {
        int entity, fog, lit, ps; shader_t *sh;
        R_DecomposeSort(surfs[i].sort, &entity, &sh, &fog, &lit, &ps);
        surfaceType_t t = *surfs[i].surface;
        if (t == SF_FACE || t == SF_GRID || t == SF_TRIANGLES || t == SF_FLARE) {
            srfBspSurface_t *b = (srfBspSurface_t *)surfs[i].surface;
            int n = surface_number(surfs[i].surface);
            look_t *l = &world[nw++];
            l->key = (uint32_t)n << 12 | entity;
            l->rest[0] = fog << 2 | ps << 1 | lit; l->rest[1] = lit ? b->dlightBits : 0; l->rest[2] = ps ? b->pshadowBits : 0; l->rest[3] = surfs[i].cubemapIndex;
            continue;
        }
        if (t == SF_POLY) continue;
        int part = 0xeeee; model_t *m = R_GetModelByHandle(tr.refdef.entities[entity].e.hModel);
        if (t != SF_ENTITY && m->type == MOD_MESH) {
            for (int l = m->numLods - 1; l >= 0; l--) for (int s = 0; s < m->mdv[l]->numSurfaces; s++)
                if ((void *)&m->mdv[l]->vaoSurfaces[s] == (void *)surfs[i].surface || (void *)&m->mdv[l]->surfaces[s] == (void *)surfs[i].surface) part = l << 8 | s;
        } else if (t == SF_MDR) {
            mdrHeader_t *h = m->modelData; mdrLOD_t *lod = (mdrLOD_t *)((byte *)h + h->ofsLODs);
            for (int l = 0; l < h->numLODs; l++) {
                mdrSurface_t *u = (mdrSurface_t *)((byte *)lod + lod->ofsSurfaces);
                for (int s = 0; s < lod->numSurfaces; s++) { if ((void *)u == (void *)surfs[i].surface) part = l << 8 | s; u = (mdrSurface_t *)((byte *)u + u->ofsEnd); }
                lod = (mdrLOD_t *)((byte *)lod + lod->ofsEnd);
            }
        } else if (t == SF_IQM) part = (srfIQModel_t *)surfs[i].surface - ((iqmData_t *)m->modelData)->surfaces;
        else if (t == SF_VAO_IQM) part = (srfVaoIQModel_t *)surfs[i].surface - ((iqmData_t *)m->modelData)->vaoSurfaces;
        ne++; he = mix(mix(mix(mix(mix(he, entity), sh->index), fog << 2 | ps << 1 | lit), surfs[i].cubemapIndex), part);
        if (detail > 1) printf("# %d %d %d %d %x\n", entity, sh->index, fog << 2 | ps << 1 | lit, surfs[i].cubemapIndex, part);
    }
    qsort(world, nw, sizeof *world, by_look);
    for (int i = 0; i < nw; i++) { hw = mix(hw, world[i].key); for (int k = 0; k < 4; k++) hw = mix(hw, world[i].rest[k]); }
    float *a = tr.viewParms.world.modelMatrix, *b = tr.viewParms.projectionMatrix; uint32_t both = FNV;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++)
        both = mixf(both, a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j] + a[i * 4 + 3] * b[12 + j]);
    printf("look %d %d %08x %d %08x %x %d %d %d %d", tr.pc.c_leafs, nw, hw, ne, he, tr.viewParms.flags, tr.viewParms.targetFbo ? (int)(tr.viewParms.targetFbo - fbos) : -1,
        tr.viewParms.targetFboLayer, tr.viewParms.stereoFrame, tr.viewParms.isMirror);
    printf(" %d %d %d %d", tr.viewParms.viewportX, tr.viewParms.viewportY, tr.viewParms.viewportWidth, tr.viewParms.viewportHeight);
    hexf(tr.viewParms.zFar); hex3(tr.viewParms.or.origin); for (int i = 0; i < 3; i++) hex3(tr.viewParms.or.axis[i]);
    printf(" %08x\n", both);
    tr.pc.c_leafs = 0;
}

static void print_state(void) {
    printf("state"); hex3(tr.refdef.sunDir); hex3(tr.refdef.sunCol); hex3(tr.refdef.sunAmbCol); hexf(tr.refdef.autoExposureMinMax[0]); hexf(tr.refdef.autoExposureMinMax[1]);
    hex3(tr.refdef.toneMinAvgMaxLinear); hexf(tr.refdef.blurFactor); printf(" %d", tr.refdef.num_pshadows);
    for (int l = 0; l < 4; l++) { uint32_t h = FNV; for (int i = 0; i < 16; i++) h = mixf(h, tr.refdef.sunShadowMvp[l][i]); printf(" %08x", h); }
    uint32_t h = FNV;
    for (int i = 0; i < tr.refdef.num_pshadows; i++) {
        pshadow_t *p = &tr.refdef.pshadows[i];
        h = mixf(mix3(h, p->viewOrigin), p->viewRadius); for (int k = 0; k < 3; k++) h = mix3(h, p->lightViewAxis[k]);
        h = mixf(mix3(h, p->lightOrigin), p->lightRadius); h = mixf(mix3(h, p->cullPlane.normal), p->cullPlane.dist);
    }
    printf(" %08x\n", h);
}

static const char *synthetic[4] = { "synthetic/floats.mdr", "synthetic/packed.mdr", "synthetic/floats.iqm", "synthetic/bytes.iqm" };

// The same crowd for every setting; only the place and direction change.
static void crowd(refdef_t *rd, int i, int flags) {
    static const char *names[4] = { "models/weapons2/shotgun/shotgun.md3", "models/powerups/health/mega_sphere.md3", "models/players/sarge/lower.md3", "models/weapons2/rocketl/rocketl.md3" };
    static const int looks[4] = { 0, RF_FIRST_PERSON, RF_THIRD_PERSON, RF_SHADOW_PLANE };
    clear_frame();
    for (int k = 1; k < 20; k++) { model_t *b = R_GetModelByHandle(RE_RegisterModel(va("*%d", k))); vec3_t zero = {0, 0, 0}; if (b->type == MOD_BRUSH) add_model(b->index, zero, 0, 0, 0, 0, 0); }
    for (int k = 0; k < 8; k++) {
        vec3_t p; VectorMA(rd->vieworg, 50 + 35 * k, rd->viewaxis[0], p); VectorMA(p, 15 * k - 40, rd->viewaxis[1], p);
        add_model(RE_RegisterModel(k < 4 ? names[k] : synthetic[k - 4]), p, (i + k) % 6, k == 2 ? 82 : k > 3 ? (i + k) % 4 : 0, k == 2 ? 83 : k > 3 ? i % 4 : 0, 0.25f, looks[(k + i) % 4] | flags);
    }
    vec3_t p; VectorMA(rd->vieworg, 80, rd->viewaxis[0], p);
    add_model(0, p, 1, 0, 0, 0, 0);
    refEntity_t e; memset(&e, 0, sizeof e); e.reType = RT_SPRITE; e.radius = 10; e.customShader = 5; VectorCopy(p, e.origin); RE_AddRefEntityToScene(&e);
    for (int k = 0; k < 3; k++) { vec3_t l; VectorMA(rd->vieworg, 40 * k, rd->viewaxis[k], l); RE_AddLightToScene(l, 150 + 60 * k, 1, 0.5f, 0.25f * k); }
}

static void run_settings(const char *map, const char *name, const char *list) {
    detail = 1; defaults();
    char copy[256]; strcpy(copy, list);
    int extra = 0, probes = 0, lock = 0, full = 0; static byte seen[1 << 20]; wide_maps = wide_verts = wide_grid = fake_deluxe = 0; tr.externalVisData = NULL; stereoFrame_t eye = STEREO_CENTER;
    for (char *t = strtok(copy, ","); t; t = strtok(NULL, ",")) {
        char *v = strchr(t, '='); *v++ = 0;
        if (!strcmp(t, "extra")) extra = 1; else if (!strcmp(t, "eye")) eye = atoi(v);
        else if (!strcmp(t, "lock")) lock = 1; else if (!strcmp(t, "full")) full = 1;
        else if (!strcmp(t, "widemaps")) wide_maps = 1; else if (!strcmp(t, "wideverts")) wide_verts = 1; else if (!strcmp(t, "widegrid")) wide_grid = 1; else if (!strcmp(t, "deluxe")) fake_deluxe = 1;
        else if (!strcmp(t, "vis")) { for (int i = 0; i < sizeof seen; i++) seen[i] = i * 37 >> 3; RE_SetWorldVisData(seen); }
        else if (!strcmp(t, "clamp")) glRefConfig.depthClamp = qfalse;
        else { if (!strcmp(t, "r_cubeMapping")) probes = 1; set(t, atof(v)); }
    }
    // R_Init clears these when a latched setting changes.
    tr.fatLightmapCols = tr.fatLightmapRows = 0;
    reset_shaders(); targets(); R_ModelInit(); memset(&tr.refdef, 0, sizeof tr.refdef);
    tr.worldMapLoaded = qfalse; tr.numLightmaps = 0; tr.viewCount = 0; tr.numCubemaps = 0; tr.cubemaps = NULL;
    for (int i = 0; i < MAX_VISCOUNTS; i++) tr.visClusters[i] = -2;
    printf("setting %s %s\n", name, list); image_hash = FNV; image_count = 0;
    tr.overbrightBits = MIN(1, r_mapOverBrightBits->integer); tr.identityLight = 1.0f / (1 << tr.overbrightBits);
    quiet = 1; RE_LoadWorldMap(map); quiet = 0; tr.pc.c_leafs = 0; if (full) print_world(name);
    world_t *w = tr.world; int leafs = w->numnodes - w->numDecisionNodes; seed = 777;
    if (probes) { printf("probes %d", tr.numCubemaps); uint32_t h = FNV; for (int i = 0; i < tr.numCubemaps; i++) h = mixf(mix3(h, tr.cubemaps[i].origin), tr.cubemaps[i].parallaxRadius); printf(" %08x\n", h); }
    for (int i = 0; i < 4; i++) {
        mnode_t *leaf = &w->nodes[w->numDecisionNodes + next() % leafs];
        struct { refdef_t d; refdefex_t x; } all; memset(&all, 0, sizeof all); refdef_t *rd = &all.d;
        rd->x = 10; rd->y = 20; rd->width = 600; rd->height = 400; rd->fov_x = 90; rd->fov_y = 73.739795f; rd->time = 5000 * i;
        for (int k = 0; k < 3; k++) rd->vieworg[k] = (leaf->mins[k] + leaf->maxs[k]) * 0.5f;
        make_axis(rd->viewaxis, i % 6, i % 4);
        if (extra) { rd->rdflags = RDF_EXTRA | RDF_SUNLIGHT; all.x.blurFactor = 0.5f; VectorSet(all.x.sunDir, 0.6f, 0, 0.8f); VectorSet(all.x.sunCol, 1, 2, 3); VectorSet(all.x.sunAmbCol, 0.1f, 0.2f, 0.3f); }
        if (lock && i == 1) set("r_lockpvs", 1);
        crowd(rd, i, 0);
        tr.refdef.stereoFrame = eye;
        if (probes) { R_RenderCubemapSide(i % tr.numCubemaps, i + 1, qfalse); crowd(rd, i, 0); }
        RE_RenderScene(rd);
        print_state();
    }
    detail = 0; defaults(); wide_maps = wide_verts = wide_grid = fake_deluxe = 0; tr.externalVisData = NULL; tr.overbrightBits = 1; tr.identityLight = 0.5f;
}

static void print_skin(void *surface) {
    rb_surfaceTable[*(surfaceType_t *)surface](surface);
    uint32_t h = FNV; for (int i = 0; i < tess.numIndexes; i++) h = mix(h, tess.indexes[i]);
    printf("skin %d %d %08x\n", tess.numVertexes, tess.numIndexes, h);
    for (int v = 0; v < tess.numVertexes; v++) {
        printf("vert"); hex3(tess.xyz[v]); hexf(tess.texCoords[v][0]); hexf(tess.texCoords[v][1]);
        printf(" %d %d %d", tess.normal[v][0], tess.normal[v][1], tess.normal[v][2]);
        printf(" %d %d %d %d %02x%02x%02x%02x\n", tess.tangent[v][0], tess.tangent[v][1], tess.tangent[v][2], tess.tangent[v][3], tess.color[v][0] / 257, tess.color[v][1] / 257, tess.color[v][2] / 257, tess.color[v][3] / 257);
    }
}

static void run_skeletons(void) {
    defaults(); reset_shaders(); R_ModelInit();
    static const int poses[5][2] = { {0, 0}, {1, 1}, {2, 1}, {3, 0}, {0, 3} };
    for (int n = 0; n < 4; n++) {
        qhandle_t handle = RE_RegisterModel(synthetic[n]); model_t *m = R_GetModelByHandle(handle);
        vec3_t lo, hi; R_ModelBounds(handle, lo, hi);
        printf("skeleton %s %d", synthetic[n], m->type == MOD_MDR ? 1 : m->type == MOD_IQM ? 2 : 0); hex3(lo); hex3(hi); printf("\n");
        static const char *tags[2][3] = { {"tag_torso", "tag_head", "none"}, {"head", "hand", "none"} };
        for (int t = 0; t < 3; t++) for (int k = 0; k < 5; k++) {
            orientation_t o; int found = R_LerpTag(&o, handle, poses[k][1], k == 4 ? (n < 2 ? 99 : 4) : poses[k][0], 0.3f, tags[n / 2][t]);
            printf("tag %d", found); hex3(o.origin); for (int i = 0; i < 3; i++) hex3(o.axis[i]); printf("\n");
        }
        for (int k = 0; k < 5; k++) for (int l = 0; l < (n < 2 ? 3 : 1); l++) for (int s = 0; s < (n < 2 ? 2 : 3); s++) {
            static trRefEntity_t e; memset(&e, 0, sizeof e); e.e.frame = poses[k][0]; e.e.oldframe = poses[k][1]; e.e.backlerp = 0.3f; backEnd.currentEntity = &e;
            RB_BeginSurface(tr.defaultShader, 0, 0); memset(tess.color, 0, sizeof tess.color);
            void *surface;
            if (n < 2) {
                mdrHeader_t *h = m->modelData; mdrLOD_t *lod = (mdrLOD_t *)((byte *)h + h->ofsLODs);
                for (int i = 0; i < l; i++) lod = (mdrLOD_t *)((byte *)lod + lod->ofsEnd);
                mdrSurface_t *u = (mdrSurface_t *)((byte *)lod + lod->ofsSurfaces); if (s) u = (mdrSurface_t *)((byte *)u + u->ofsEnd); surface = u;
            } else surface = &((iqmData_t *)m->modelData)->surfaces[s];
            print_skin(surface);
        }
    }
    static const char *meshes[2] = { "models/players/sarge/lower.md3", "models/weapons2/shotgun/shotgun.md3" };
    for (int n = 0; n < 2; n++) for (int k = 0; k < 3; k++) {
        mdvModel_t *d = R_GetModelByHandle(RE_RegisterModel(meshes[n]))->mdv[0];
        for (int s = 0; s < d->numSurfaces; s++) {
            static trRefEntity_t e; memset(&e, 0, sizeof e); e.e.frame = n ? 0 : 82 + k; e.e.oldframe = n ? 0 : 83; e.e.backlerp = 0.3f; backEnd.currentEntity = &e;
            RB_BeginSurface(tr.defaultShader, 0, 0); memset(tess.color, 0, sizeof tess.color);
            print_skin(&d->surfaces[s]);
        }
    }
}

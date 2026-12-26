// Writes the synthetic skeletal models beside this file: the sample game has none.
// usage: make_models OUT_DIR
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t seed = 2024;
static uint32_t next(void) { seed = seed * 1103515245u + 12345u; return (seed >> 8) & 0xffff; }
static float between(float lo, float hi) { return lo + (hi - lo) * (float)next() / 65536.0f; }
static uint8_t out[1 << 20]; static int at;
static void i32(int v) { memcpy(out + at, &v, 4); at += 4; }
static void i16(int v) { out[at++] = v & 255; out[at++] = v >> 8 & 255; }
static void f32(float v) { memcpy(out + at, &v, 4); at += 4; }
static void text(const char *s, int size) { memset(out + at, 0, size); strcpy((char *)out + at, s); at += size; }
static void put(int where, int v) { memcpy(out + where, &v, 4); }
static void save(const char *dir, const char *name) {
    char path[1024]; snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb"); fwrite(out, 1, at, f); fclose(f);
}
static void box(int frame) {
    float lo = -20 - frame, hi = 24 + 3 * frame;
    for (int i = 0; i < 3; i++) f32(lo + i); for (int i = 0; i < 3; i++) f32(hi - i);
}

// Three levels of detail, two surfaces each, five bones, four frames, two tags.
static void mdr(int packed) {
    enum { BONES = 5, FRAMES = 4 };
    at = 0;
    memcpy(out, "RDM5", 4); at = 4; i32(2); text("models/synthetic", 64);
    i32(FRAMES); i32(BONES); i32(packed ? -104 : 104); i32(3); int lods = at; i32(0); i32(2); int tags = at; i32(0); int end = at; i32(0);
    for (int f = 0; f < FRAMES; f++) {
        box(f); for (int i = 0; i < 3; i++) f32(i + f); f32(38 + f);
        if (!packed) text("frame", 16);
        for (int b = 0; b < BONES; b++) {
            if (packed) { for (int i = 0; i < 3; i++) i16(32768 + (int)next() % 2560 - 1280); for (int i = 0; i < 9; i++) i16(next()); }
            else for (int r = 0; r < 3; r++) { for (int c = 0; c < 3; c++) f32(between(-1, 1)); f32(between(-20, 20)); }
        }
    }
    put(lods, at);
    for (int l = 0; l < 3; l++) {
        int lod = at; i32(2); i32(12); i32(0);
        for (int s = 0; s < 2; s++) {
            int top = at, verts = 24 - 6 * l + s, triangles = 30 - 8 * l;
            i32(0); text(s ? "H_Legs" : "u_Torso", 64); text(s ? "models/synthetic/legs" : "models/synthetic/torso", 64); i32(0); i32(-top);
            i32(verts); i32(168); i32(triangles); int tri = at; i32(0); i32(0); i32(0); int next_surface = at; i32(0);
            for (int v = 0; v < verts; v++) {
                for (int i = 0; i < 3; i++) f32(between(-1, 1)); f32(between(0, 2)); f32(between(0, 1));
                int weights = v % 4; i32(weights);
                for (int w = 0; w < weights; w++) { i32(next() % BONES); f32(1.0f / weights + between(-0.1f, 0.1f)); for (int i = 0; i < 3; i++) f32(between(-9, 9)); }
            }
            put(tri, at - top); for (int i = 0; i < triangles * 3; i++) i32(next() % verts);
            put(next_surface, at - top);
        }
        put(lod + 8, at - lod);
    }
    put(tags, at); i32(1); text("tag_torso", 32); i32(3); text("tag_head", 32);
    put(end, at);
}

// Three meshes over six joints in a chain with a branch, five frames.
// C takes integer bone numbers but reads them as bytes, so that file is only for the port's own test.
static void iqm(int bytes, int wide) {
    seed = 4000 + bytes;
    enum { JOINTS = 6, FRAMES = 5, VERTS = 45, TRIANGLES = 36 };
    static const int parents[JOINTS] = { -1, 0, 1, 1, 3, 0 };
    static const char names[] = "\0body\0models/synthetic/body\0hip\0spine\0head\0arm\0hand\0foot";
    static const int joint_name[JOINTS] = { 28, 32, 38, 43, 47, 52 };
    at = 0; memset(out, 0, 124); memcpy(out, "INTERQUAKEMODEL", 16); put(16, 2); at = 124;
    put(28, sizeof names); put(32, at); memcpy(out + at, names, sizeof names); at += (sizeof names + 3) & ~3;
    put(36, 3); put(40, at);
    for (int m = 0; m < 3; m++) { i32(1); i32(6); i32(m * 15); i32(15); i32(m * 12); i32(12); }
    int arrays = bytes ? 7 : 6; put(44, arrays); put(48, VERTS); put(52, at); int table = at; at += arrays * 20;
    static const int kinds[7][3] = { {0, 7, 3}, {1, 7, 2}, {2, 7, 3}, {3, 7, 4}, {4, 4, 4}, {5, 7, 4}, {6, 1, 4} };
    for (int a = 0; a < arrays; a++) {
        int format = kinds[a][1]; if (!wide && a == 4) format = 1; if (bytes && a == 5) format = 1;
        int row = table + a * 20; put(row, kinds[a][0]); put(row + 4, 0); put(row + 8, format); put(row + 12, kinds[a][2]); put(row + 16, at);
        for (int v = 0; v < VERTS; v++) {
            int set = v % 7, second = (set * 5 + 1) % JOINTS;
            if (a == 0) for (int i = 0; i < 3; i++) f32(between(-16, 24));
            if (a == 1) { f32(between(0, 1)); f32(between(0, 1)); }
            if (a == 2 || a == 3) { float x = between(-1, 1), y = between(-1, 1), z = between(0.1f, 1), l = sqrtf(x * x + y * y + z * z); f32(x / l); f32(y / l); f32(z / l); if (a == 3) f32(v & 1 ? 1 : -1); }
            int bones[4] = { set % JOINTS, second, (second + 2) % JOINTS, 0 };
            if (a == 4) for (int i = 0; i < 4; i++) { if (!wide) out[at++] = bones[i]; else i32(bones[i]); }
            if (a == 5) for (int i = 0; i < 4; i++) {
                static const float w[4][4] = { {1, 0, 0, 0}, {0.75f, 0.25f, 0, 0}, {0.5f, 0.3f, 0.2f, 0}, {0, 0, 0, 0} };
                float x = w[set == 6 ? 3 : set % 3][i]; if (bytes) out[at++] = (int)(x * 255); else f32(x);
            }
            if (a == 6) for (int i = 0; i < 4; i++) out[at++] = next();
        }
    }
    put(56, TRIANGLES); put(60, at); for (int i = 0; i < TRIANGLES; i++) for (int k = 0; k < 3; k++) i32(i / 12 * 15 + (i * 7 + k * 4 + k * k) % 15);
    put(68, JOINTS); put(72, at);
    for (int j = 0; j < JOINTS; j++) { i32(joint_name[j]); i32(parents[j]); for (int i = 0; i < 3; i++) f32(between(-8, 8)); for (int i = 0; i < 4; i++) f32(between(-1, 1)); for (int i = 0; i < 3; i++) f32(1 + 0.1f * i); }
    put(76, JOINTS); put(80, at);
    int channels = 0;
    for (int j = 0; j < JOINTS; j++) {
        int mask = j == 2 ? 0x3f8 : j == 4 ? 0x07 : 0x7f; i32(parents[j]); i32(mask);
        for (int i = 0; i < 10; i++) { f32(i < 3 ? between(-8, 8) : i < 7 ? -0.9f : 0.9f); if (mask >> i & 1) channels++; }
        for (int i = 0; i < 10; i++) f32(i < 3 ? 0.0002f : i < 7 ? 0.00003f : 0.000004f);
    }
    put(92, FRAMES); put(96, channels); put(100, at); for (int i = 0; i < FRAMES * channels; i++) i16(next());
    at = (at + 3) & ~3;
    put(104, at); for (int f = 0; f < FRAMES; f++) { box(f); f32(30); f32(40); }
    put(20, at);
}

int main(int argc, char **argv) {
    mdr(0); save(argv[1], "floats.mdr");
    mdr(1); save(argv[1], "packed.mdr");
    iqm(0, 0); save(argv[1], "floats.iqm");
    iqm(0, 1); save(argv[1], "ints.iqm");
    iqm(1, 0); save(argv[1], "bytes.iqm");
    return 0;
}

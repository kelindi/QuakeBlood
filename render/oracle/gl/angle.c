// Runs OpenGL ES 3 calls that arrive on a pipe, in a context with WebGL's own rules switched on. webgl.mjs is
// the other end. Usage: angle ANGLE_FOLDER WIDTH HEIGHT REQUESTS REPLIES
//
// A request: u32 name length, name, u32 argument count, then per argument a u32 kind and
//   0 int: i64    1 float: f32    2 bytes in: u32 length, bytes    3 bytes out: u32 length
// A reply: i64 result, u32 GL error, u32 length of all "bytes out" together, those bytes.
#include <dlfcn.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef int64_t I;
typedef I (*Any)(I, I, I, I, I, I, I, I, I, float, float, float, float);

static void die(const char *what) { fprintf(stderr, "angle: %s\n", what); exit(1); }

static void get(int fd, void *to, size_t n) {
	char *p = to;
	while (n) {
		ssize_t got = read(fd, p, n);
		if (got <= 0) exit(0);
		p += got;
		n -= got;
	}
}

static void put(int fd, const void *from, size_t n) {
	const char *p = from;
	while (n) {
		ssize_t sent = write(fd, p, n);
		if (sent <= 0) exit(0);
		p += sent;
		n -= sent;
	}
}

int main(int argc, char **argv) {
	if (argc != 6) die("usage: angle ANGLE_FOLDER WIDTH HEIGHT REQUESTS REPLIES");
	char path[1024];
	snprintf(path, sizeof path, "%s/libGLESv2.dylib", argv[1]);
	void *gles = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
	if (!gles) die(dlerror());
	snprintf(path, sizeof path, "%s/libEGL.dylib", argv[1]);
	void *egl = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
	if (!egl) die(dlerror());

	void *(*getDisplay)(unsigned, void *, const int *) = dlsym(egl, "eglGetPlatformDisplayEXT");
	unsigned (*initialize)(void *, int *, int *) = dlsym(egl, "eglInitialize");
	unsigned (*chooseConfig)(void *, const int *, void **, int, int *) = dlsym(egl, "eglChooseConfig");
	void *(*createPbuffer)(void *, void *, const int *) = dlsym(egl, "eglCreatePbufferSurface");
	void *(*createContext)(void *, void *, void *, const int *) = dlsym(egl, "eglCreateContext");
	unsigned (*makeCurrent)(void *, void *, void *, void *) = dlsym(egl, "eglMakeCurrent");
	void *(*getProc)(const char *) = dlsym(egl, "eglGetProcAddress");
	const int display_want[] = { 0x3203 /* EGL_PLATFORM_ANGLE_TYPE_ANGLE */, 0x3489 /* METAL */, 0x3038 };
	void *display = getDisplay(0x3202 /* EGL_PLATFORM_ANGLE_ANGLE */, 0, display_want);
	if (!display || !initialize(display, 0, 0)) die("no display");
	const int config_want[] = { 0x3040 /* RENDERABLE_TYPE */, 0x40, 0x3033 /* SURFACE_TYPE */, 1, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3038 };
	void *config;
	int count = 0;
	if (!chooseConfig(display, config_want, &config, 1, &count) || !count) die("no config");
	const int surface_want[] = { 0x3057, atoi(argv[2]), 0x3056, atoi(argv[3]), 0x3038 };
	void *surface = createPbuffer(display, config, surface_want);
	const int context_want[] = { 0x3098 /* CLIENT_VERSION */, 3, 0x33AC /* WEBGL_COMPATIBILITY_ANGLE */, 1, 0x3038 };
	void *context = createContext(display, config, 0, context_want);
	if (!surface || !context || !makeCurrent(display, surface, surface, context)) die("no context");
	unsigned (*getError)(void) = dlsym(gles, "glGetError");

	int in = open(argv[4], O_RDONLY), out = open(argv[5], O_WRONLY);
	for (;;) {
		char name[128] = "gl";
		uint32_t n, args;
		get(in, &n, 4);
		if (n > 100) die("bad request");
		get(in, name + 2, n);
		name[2 + n] = 0;
		get(in, &args, 4);
		I ints[16] = { 0 };
		float floats[4] = { 0 };
		void *held[16];
		int ni = 0, nf = 0, nh = 0;
		char *results = calloc(1, 64);
		uint32_t result_size = 0;
		// how much comes out is not known until all arguments are read, so note the places first
		uint32_t out_at[16];
		int out_arg[16], no = 0;
		for (uint32_t i = 0; i < args; i++) {
			uint32_t kind, len;
			get(in, &kind, 4);
			if (kind == 0) get(in, &ints[ni++], 8);
			else if (kind == 1) get(in, &floats[nf++], 4);
			else {
				get(in, &len, 4);
				if (kind == 2) {
					char *p = calloc(1, len + 8);
					get(in, p, len);
					held[nh++] = p;
					ints[ni++] = (I)p;
				} else {
					out_arg[no] = ni++;
					out_at[no++] = result_size;
					result_size += (len + 7) & ~7u;
				}
			}
		}
		if (result_size) results = realloc(results, result_size);
		memset(results, 0, result_size);
		for (int i = 0; i < no; i++) ints[out_arg[i]] = (I)(results + out_at[i]);
		void *f = dlsym(gles, name);
		if (!f) f = getProc(name);
		if (!f) { fprintf(stderr, "angle: no function %s\n", name); exit(1); }
		I r = 0;
		if (!strcmp(name, "glShaderSource")) {
			const char *text = (const char *)ints[1];
			((void (*)(unsigned, int, const char **, const int *))f)(ints[0], 1, &text, 0);
		} else if (!strcmp(name, "glBlitFramebuffer")) {
			((void (*)(int, int, int, int, int, int, int, int, unsigned, unsigned))f)(ints[0], ints[1], ints[2], ints[3], ints[4], ints[5], ints[6], ints[7], ints[8], ints[9]);
		} else r = ((Any)f)(ints[0], ints[1], ints[2], ints[3], ints[4], ints[5], ints[6], ints[7], ints[8], floats[0], floats[1], floats[2], floats[3]);
		uint32_t error = getError();
		put(out, &r, 8);
		put(out, &error, 4);
		put(out, &result_size, 4);
		put(out, results, result_size);
		free(results);
		while (nh) free(held[--nh]);
	}
}

// Loaded into the stock engine for comparison pictures: its window stays hidden, and it leaves the display's
// gamma, the mouse and the screen alone. The engine and its renderer are untouched.
#import <Cocoa/Cocoa.h>
#import <objc/runtime.h>
typedef struct SDL_Window SDL_Window;
extern void SDL_ShowWindow(SDL_Window *); extern void SDL_RaiseWindow(SDL_Window *);
extern int SDL_SetWindowBrightness(SDL_Window *, float); extern int SDL_SetWindowGammaRamp(SDL_Window *, const unsigned short *, const unsigned short *, const unsigned short *);
extern int SDL_SetWindowFullscreen(SDL_Window *, unsigned); extern int SDL_SetRelativeMouseMode(int); extern void SDL_SetWindowGrab(SDL_Window *, int);
extern int SDL_ShowCursor(int); extern void SDL_WarpMouseInWindow(SDL_Window *, int, int);
static void none1(SDL_Window *w) {} static int bright(SDL_Window *w, float b) { return 0; }
static int ramp(SDL_Window *w, const unsigned short *r, const unsigned short *g, const unsigned short *b) { return 0; }
static int full(SDL_Window *w, unsigned f) { return 0; } static int rel(int on) { return 0; } static void grab(SDL_Window *w, int on) {}
static int cursor(int on) { return 1; } static void warp(SDL_Window *w, int x, int y) {}
#define SWAP(new, old) __attribute__((used, section("__DATA,__interpose"))) static struct { const void *a, *b; } swap_##old = { (const void *)new, (const void *)old };
SWAP(none1, SDL_ShowWindow) SWAP(none1, SDL_RaiseWindow) SWAP(bright, SDL_SetWindowBrightness) SWAP(ramp, SDL_SetWindowGammaRamp)
SWAP(full, SDL_SetWindowFullscreen) SWAP(rel, SDL_SetRelativeMouseMode) SWAP(grab, SDL_SetWindowGrab) SWAP(cursor, SDL_ShowCursor) SWAP(warp, SDL_WarpMouseInWindow)
static NSModalResponse noAlert(id self, SEL cmd) { fprintf(stderr, "ALERT: %s\n", [[self messageText] UTF8String]); return NSAlertFirstButtonReturn; }
static void noFront(id self, SEL cmd, id sender) {}
__attribute__((constructor)) static void begin(void) {
	method_setImplementation(class_getInstanceMethod([NSAlert class], @selector(runModal)), (IMP)noAlert);
	method_setImplementation(class_getInstanceMethod([NSWindow class], @selector(orderFront:)), (IMP)noFront);
	method_setImplementation(class_getInstanceMethod([NSWindow class], @selector(makeKeyAndOrderFront:)), (IMP)noFront);
	fprintf(stderr, "quiet: loaded\n");
}

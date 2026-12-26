// What R_ImageList_f prints for a few made-up images, for image_list.txt.
#include "tr_image.c"
#include <stdio.h>
#include <stdarg.h>

refimport_t ri;
trGlobals_t tr;

static void print(int level, const char *format, ...) { va_list a; va_start(a, format); vprintf(format, a); va_end(a); }

int main(void) {
	static image_t images[] = {
		{ .imgName = "*default", .uploadWidth = 16, .uploadHeight = 16, .internalFormat = GL_RGBA8, .flags = IMGFLAG_MIPMAP },
		{ .imgName = "textures/a.tga", .uploadWidth = 1024, .uploadHeight = 512, .internalFormat = GL_RGBA, .flags = IMGFLAG_MIPMAP | IMGFLAG_PICMIP },
		{ .imgName = "one", .uploadWidth = 16, .uploadHeight = 16, .internalFormat = GL_RGBA4 },
		{ .imgName = "dxt1", .uploadWidth = 64, .uploadHeight = 32, .internalFormat = GL_COMPRESSED_RGB_S3TC_DXT1_EXT },
		{ .imgName = "dxt5", .uploadWidth = 2048, .uploadHeight = 2048, .internalFormat = GL_COMPRESSED_RGBA_S3TC_DXT5_EXT, .flags = IMGFLAG_MIPMAP },
		{ .imgName = "sdxt5", .uploadWidth = 64, .uploadHeight = 4, .internalFormat = GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT },
		{ .imgName = "rgtc", .uploadWidth = 4, .uploadHeight = 4, .internalFormat = GL_COMPRESSED_RG_RGTC2 },
		{ .imgName = "bptc", .uploadWidth = 256, .uploadHeight = 256, .internalFormat = GL_COMPRESSED_RGBA_BPTC_UNORM_ARB },
		{ .imgName = "sbptc", .uploadWidth = 256, .uploadHeight = 256, .internalFormat = GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_ARB },
		{ .imgName = "srgb", .uploadWidth = 100, .uploadHeight = 3, .internalFormat = GL_SRGB8_ALPHA8_EXT },
		{ .imgName = "_render", .uploadWidth = 1920, .uploadHeight = 1080, .internalFormat = GL_RGBA16F },
		{ .imgName = "*depth", .uploadWidth = 1920, .uploadHeight = 1080, .internalFormat = GL_DEPTH_COMPONENT24 },
	};
	ri.Printf = print;
	tr.numImages = sizeof images / sizeof *images;
	for (int i = 0; i < tr.numImages; i++) tr.images[i] = &images[i];
	R_ImageList_f();
	return 0;
}

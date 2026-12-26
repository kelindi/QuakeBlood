// Opens up two private functions of tr_image.c for math_dump.c, and prints the built-in images.
#include "tr_image.c"

void resample(byte *in, int iw, int ih, byte *out, int ow, int oh) { ResampleTexture(in, iw, ih, out, ow, oh); }

static cvar_t gamma_cvar, intensity_cvar;
static cvar_t *q_cvar(const char *name, const char *value, int flags) { return 0; }
static void q_set(const char *name, const char *value) {}
void light_scale(byte *in, int w, int h, qboolean only_gamma, float gamma, float intensity) {
	r_gamma = &gamma_cvar; r_intensity = &intensity_cvar;
	r_gamma->value = gamma; r_intensity->value = intensity;
	ri.Cvar_Set = q_set;
	glConfig.deviceSupportsGamma = qfalse;
	R_SetColorMappings();
	R_LightScaleTexture(in, w, h, only_gamma);
}

void halve(byte *in, int w, int h, qboolean normals) {
	if (normals) R_MipMapNormalHeight(in, in, w, h, qfalse); else R_MipMapsRGB(in, w, h);
}
void to_normal(const byte *in, byte *out, int w, int h, qboolean clamp) { RGBAtoNormal(in, out, w, h, clamp); }

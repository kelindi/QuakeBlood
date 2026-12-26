// Just enough of musl's private header to compile its trigonometry natively.
#include <stdint.h>
#include <math.h>
#include <float.h>
#define GET_HIGH_WORD(hi, d) do { union { double f; uint64_t i; } u_ = { d }; (hi) = u_.i >> 32; } while (0)
#define GET_LOW_WORD(lo, d) do { union { double f; uint64_t i; } u_ = { d }; (lo) = (uint32_t)u_.i; } while (0)
#define EXTRACT_WORDS(hi, lo, d) do { union { double f; uint64_t i; } u_ = { d }; (hi) = u_.i >> 32; (lo) = (uint32_t)u_.i; } while (0)
#define SET_LOW_WORD(d, lo) do { union { double f; uint64_t i; } u_ = { d }; u_.i = (u_.i & 0xffffffff00000000ull) | (uint32_t)(lo); (d) = u_.f; } while (0)
#define FORCE_EVAL(x) ((void)(x))
#define predict_false(x) (x)
#define hidden
double __sin(double, double, int);
double __cos(double, double);
double __tan(double, double, int);
int __rem_pio2(double, double *);
int __rem_pio2_large(double *, double *, int, int, int);

// Just enough of musl's private header to compile its sin and cos natively.
#include <stdint.h>
#include <math.h>
#include <float.h>
#define GET_HIGH_WORD(hi, d) do { union { double f; uint64_t i; } u_ = { d }; (hi) = u_.i >> 32; } while (0)
#define FORCE_EVAL(x) ((void)(x))
#define predict_false(x) (x)
#define hidden
double __sin(double, double, int);
double __cos(double, double);
int __rem_pio2(double, double *);
int __rem_pio2_large(double *, double *, int, int, int);

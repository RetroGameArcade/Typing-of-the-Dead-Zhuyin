// What the fdlibm files here need from the platform. They come from SDL 3.4.18 (src/libm, fdlibm by Sun Microsystems, whose notice stays at the
// top of every file), with SDL_internal.h replaced by this header and the symbols renamed SDL_uclibc_* -> tod_fdlibm_*.
// Purpose: sin / cos / tan / atan / atan2 that return the same bits on every platform (the system libm does not: bionic, glibc and the MSVC
// runtime differ in the last bit, and a lock-step network game then drifts apart). Pure IEEE double arithmetic, so no -ffp-contract.
#pragma once
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#define SDL_BIG_ENDIAN 4321
#define SDL_LIL_ENDIAN 1234
#define SDL_FLOATWORDORDER SDL_LIL_ENDIAN   // x86, x86-64 and ARM in little-endian mode: every target of this project
double tod_fdlibm_atan(double x);
double tod_fdlibm_atan2(double y, double x);
double tod_fdlibm_copysign(double x, double y);
double tod_fdlibm_cos(double x);
double tod_fdlibm_fabs(double x);
double tod_fdlibm_floor(double x);
double tod_fdlibm_scalbn(double x, int n);
double tod_fdlibm_scalbln(double x, long n);
double tod_fdlibm_sin(double x);
double tod_fdlibm_tan(double x);

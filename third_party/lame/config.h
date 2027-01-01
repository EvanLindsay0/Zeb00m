/* Written for Zeb00m: what LAME's own configure script would have found out. Works for Windows and Linux. */
#pragma once
#include <limits.h>
#include <stdint.h>

#define STDC_HEADERS 1
#define PROTOTYPES 1
#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_LIMITS_H 1
#define HAVE_STDINT_H 1
#define HAVE_STRCHR 1
#define HAVE_MEMCPY 1
#define USE_FAST_LOG 1
#define TAKEHIRO_IEEE754_HACK 1
#if defined (__x86_64__) || defined (_M_X64)
 #define HAVE_XMMINTRIN_H 1
#endif
typedef long double ieee854_float80_t;
typedef double      ieee754_float64_t;
typedef float       ieee754_float32_t;

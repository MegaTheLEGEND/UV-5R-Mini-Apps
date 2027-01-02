// the few functions of the C library the encoder uses, made small (cosf, sqrtf, log2f from mbe_sys.h)
#ifndef C2MATH_H
#define C2MATH_H
#include <stdint.h>
static inline float fabsf(float x) { return x < 0 ? -x : x; }

static inline float cosf(float x)
{
	float k = x * 0.159154943f;                          // turns
	int n = (int)(k >= 0 ? k + 0.5f : k - 0.5f);
	float y = x - (float)n * 6.28318531f, z;             // -pi..pi
	if (y > 1.57079633f)                                 // cos(y) = -cos(pi - y)
		y = 3.14159265f - y, z = -1;
	else if (y < -1.57079633f)
		y = -3.14159265f - y, z = -1;
	else
		z = 1;
	y = y * y;                                           // even series on -pi/2..pi/2
	return z * (1.0f + y * (-0.5f + y * (0.0416666418f + y * (-0.00138867637f + y * (0.0000244331570f + y * -0.000000271810387f)))));
}

static inline float sqrtf(float x)
{
	if (x <= 0)
		return 0;
	union { float f; uint32_t u; } v = { x };
	v.u = (v.u >> 1) + 0x1FC00000u;                      // a first guess, then Newton three times
	float r = v.f;
	r = 0.5f * (r + x / r);
	r = 0.5f * (r + x / r);
	r = 0.5f * (r + x / r);
	return r;
}

static inline float log2f(float x)
{
	if (x <= 0)
		return -127;
	union { float f; uint32_t u; } v = { x };
	int e = (int)(v.u >> 23 & 0xFFu) - 127;
	v.u = (v.u & 0x007FFFFFu) | 0x3F800000u;             // 1..2
	float m = v.f;
	if (m > 1.41421356f)
		m *= 0.5f, e++;
	float t = (m - 1) / (m + 1), t2 = t * t;              // log2(m) = 2/ln2 (t + t^3/3 + ...)
	return (float)e + 2.88539008f * t * (1.0f + t2 * (0.333333333f + t2 * (0.2f + t2 * (0.142857143f + t2 * 0.111111111f))));
}

static inline float log10f(float x) { return 0.301029996f * log2f(x); }
static inline float floorf_(float x) { const float i = (float)(int)x; return i > x ? i - 1.0f : i; }
static inline int ceili(float x) { const int i = (int)x; return (float)i < x ? i + 1 : i; }
static inline float acosf(float x)                      // Abramowitz and Stegun 4.4.46
{
	const float a = x < 0 ? -x : x;
	const float r = sqrtf(1.0f - a) * (1.5707963050f + a * (-0.2145988016f + a * (0.0889789874f + a * (-0.0501743046f +
	                a * (0.0327496310f + a * (-0.0169862146f + a * (0.0061012000f + a * -0.0010500000f)))))));
	return x < 0 ? 3.14159265f - r : r;
}
#endif

// SONDRE RX: the few functions of mathematics it needs; the radio has no C library for them.
#ifdef __clang__                                 // the radio: the processor's float unit
#pragma clang attribute push (__attribute__((target("arch=r3"))), apply_to = function)
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)   // the app has to fit in 16 KB
#endif
#include "sonde.h"

typedef union { float f; uint32_t u; } Bits_t;

float M_Sqrt(float x)
{
	Bits_t b = { .f = x };

	if (!(x > 0))
		return 0;
	b.u = (b.u >> 1) + 0x1FBD1DF5u;
	for (int i = 0; i < 3; i++)
		b.f = 0.5f * (b.f + x / b.f);
	return b.f;
}

float M_Log(float x)
{
	Bits_t b = { .f = x };
	int e;
	float z, q;

	if (!(x > 0))
		return -87.0f;
	e = (int)(b.u >> 23) - 127;
	b.u = (b.u & 0x7FFFFFu) | 0x3F800000u;       // 1 to 2
	if (b.f > 1.41421356f) {
		b.f *= 0.5f;
		e++;
	}
	z = (b.f - 1.0f) / (b.f + 1.0f);
	q = z * z;
	return 2.0f * z * (1.0f + q * (0.33333333f + q * (0.2f + q * (0.14285714f + q * 0.11111111f)))) + 0.69314718f * (float)e;
}

float M_Exp(float x)
{
	Bits_t b;
	int k;

	if (x > 87.0f)
		x = 87.0f;
	if (x < -87.0f)
		return 0;
	k = (int)(x * 1.44269504f + (x < 0 ? -0.5f : 0.5f));
	x = (x - 0.693145752f * (float)k) - 1.42860677e-6f * (float)k;
	b.u = (uint32_t)(k + 127) << 23;
	return b.f * (1.0f + x * (1.0f + x * (0.5f + x * (0.16666667f + x * (0.041666667f + x * (0.0083333333f + x * 0.0013888889f))))));
}

// Turns (x, y) onto the x axis in ever smaller steps (CORDIC): its angle in 1e-7 / 8 degrees, and its length. Whole numbers only, so it
// keeps the centimetres that a float has no room for, without the 3 KB that doubles take in software.
static const uint32_t STEP[32] = {       // the angle whose tangent is 1, 1/2, 1/4 ...
	3600000000u, 2125204094u, 1122899477u, 570001308u, 286106750u, 143192849u, 71613897u, 35809134u,
	17904840u, 8952454u, 4476231u, 2238116u, 1119058u, 559529u, 279765u, 139882u,
	69941u, 34971u, 17485u, 8743u, 4371u, 2186u, 1093u, 546u,
	273u, 137u, 68u, 34u, 17u, 9u, 4u, 2u,
};
static int64_t angle(int32_t x0, int32_t y0, int32_t *len)
{
	int64_t x = (int64_t)x0 << 8, y = (int64_t)y0 << 8, a = 0, t;

	if (x < 0) {                                 // the far half: turned by 180 degrees first
		a = y < 0 ? -14400000000 : 14400000000;
		x = -x;
		y = -y;
	}
	for (int i = 0; i < 32; i++) {
		t = x >> i;
		if (y > 0) {
			x += y >> i;
			y -= t;
			a += STEP[i];
		} else {
			x -= y >> i;
			y += t;
			a -= STEP[i];
		}
	}
	*len = (int32_t)(((uint64_t)(uint32_t)(x >> 7) * 2608131496u) >> 33);   // the steps made it longer by this
	return a;
}

// Earth-centred to WGS84: Bowring's formula. Only its small terms are floats: millimetres off at a balloon's height.
void M_Ecef(const int32_t cm[3], const int16_t cms[3], Tlm_t *t)
{
	const float E2 = 0.00669437999f;
	int32_t p, r, l, n, d, z = cm[2];
	int64_t lon, lat, mid;
	float s, c, so, co, out, ve, vn, off, alt;

	for (int i = 0; i < 3; i++)
		if (cm[i] > 700000000 || cm[i] < -700000000)
			return;
	lon = angle(cm[0], cm[1], &p);
	if (p < 100000)                              // no position (all 0), or the pole itself
		return;
	mid = angle(p, z, &r);
	if (r < 600000000 || r > 700000000)
		return;
	angle(p, z + (int32_t)((float)z * 0.0033640898f), &l);
	s = ((float)z * 1.0033640898f) / (float)l;
	c = (float)p / (float)l;
	n = z + (int32_t)(4284131.2f * s * s * s);   // the second eccentricity squared times the polar radius, cm
	d = p - (int32_t)(4269767.3f * c * c * c);   // the first one times the equator's
	lat = angle(d, n, &l);
	s = (float)n / (float)l;
	c = (float)d / (float)l;
	off = (float)(int32_t)(lat - mid) * 2.18166156e-10f;   // radians: between straight down and the earth's middle
	alt = (float)(r - 637813700) - (float)r * off * off * 0.5f + 637813700.0f * E2 * s * s / (1.0f + M_Sqrt(1.0f - E2 * s * s));
	if (alt < -100000.0f || alt > 6000000.0f)
		return;
	so = (float)cm[1] / (float)p;
	co = (float)cm[0] / (float)p;
	t->lat = (int32_t)((lat + 4) >> 3);
	t->lon = (int32_t)((lon + 4) >> 3);
	t->alt = alt * 0.01f;
	out = (float)cms[0] * co + (float)cms[1] * so;
	ve = (float)cms[1] * co - (float)cms[0] * so;
	vn = (float)cms[2] * c - out * s;
	t->climb = (out * c + (float)cms[2] * s) * 0.01f;
	t->speed = M_Sqrt(ve * ve + vn * vn) * 0.01f;
	t->course = (float)(int32_t)(angle((int32_t)(vn * 1000.0f), (int32_t)(ve * 1000.0f), &l) >> 8) * 3.2e-6f;
	if (t->course < 0)
		t->course += 360.0f;
	t->has |= HAS_POS | HAS_ALT | HAS_WIND | HAS_CLIMB;
}

#ifdef __clang__
#pragma clang attribute pop
#pragma clang attribute pop
#endif

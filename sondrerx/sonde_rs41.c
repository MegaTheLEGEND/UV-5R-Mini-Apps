// SONDRE RX: Vaisala RS41 (RS41-SG, -SGP, -NG; the newer GPS boards too). 4800 bits a second, a frame each second: 320 bytes, or 518 with data
// of other instruments. Two Reed-Solomon codes (255,231) over it put right up to 12 wrong bytes each; every block inside has a CRC.
// The layout and the sensors' sums are as found out by the radiosonde community: rs1729 (github.com/rs1729/RS) and DF9DQ. Written anew here.
#ifdef __clang__
#pragma clang attribute push (__attribute__((target("arch=r3"))), apply_to = function)
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)   // the app has to fit in 16 KB
#endif
#include "sonde.h"

void *memcpy(void *to, const void *from, size_t n);
void *memset(void *to, int v, size_t n);

#define NPAR 24u
#define PAR  8u                                  // where the check bytes are
#define MSG  56u                                 // and what they check

static const uint8_t MASK[64] = {
	0x96, 0x83, 0x3E, 0x51, 0xB1, 0x49, 0x08, 0x98, 0x32, 0x05, 0x59, 0x0E, 0xF9, 0x44, 0xC6, 0x26,
	0x21, 0x60, 0xC2, 0xEA, 0x79, 0x5D, 0x6D, 0xA1, 0x54, 0x69, 0x47, 0x0C, 0xDC, 0xE8, 0x5C, 0xF1,
	0xF7, 0x76, 0x82, 0x7F, 0x07, 0x99, 0xA2, 0x2C, 0x93, 0x7C, 0x30, 0x63, 0xF5, 0x10, 0x2E, 0x61,
	0xD0, 0xBC, 0xB4, 0xB6, 0x06, 0xAA, 0xF4, 0x23, 0x78, 0x6E, 0x3B, 0xAE, 0xBF, 0x7B, 0x4C, 0xC1,
};

void RS41_Init(Rs41_t *r)
{
	unsigned v = 1;

	for (unsigned i = 0; i < 255u; i++) {
		r->ex[i] = (uint8_t)v;
		r->lg[v] = (uint8_t)i;
		v <<= 1;
		if (v & 0x100u)
			v ^= 0x11Du;
	}
	RS41_New(r);
}

void RS41_New(Rs41_t *r)
{
	memset(r->have, 0, sizeof r->have);
	gStat.cal = 0;
}

// ---- Reed-Solomon ----
static uint8_t mul(const Rs41_t *r, uint8_t a, uint8_t b)
{
	unsigned s;

	if (!a || !b)
		return 0;
	s = (unsigned)r->lg[a] + r->lg[b];
	return r->ex[s >= 255u ? s - 255u : s];
}
static uint8_t inv(const Rs41_t *r, uint8_t a) { return r->ex[(255u - r->lg[a]) % 255u]; }

// byte i of code c (0 or 1), or 0: beyond the end of the frame, where the code has zeros
static uint8_t *at(Rs41_t *r, unsigned c, unsigned i)
{
	unsigned k = i < NPAR ? PAR + c * NPAR + i : MSG + 2u * (i - NPAR) + c;
	return k < r->len ? &r->f[k] : 0;
}

static int repair(Rs41_t *r, unsigned c)         // bytes put right; -1: too many were wrong
{
	uint8_t syn[NPAR], la[NPAR + 1u] = { 1 }, pr[NPAR + 1u] = { 1 }, om[NPAR], any = 0, b = 1;
	uint8_t pos[NPAR / 2u], val[NPAR / 2u];
	unsigned deg = 0, gap = 1, found = 0;

	for (unsigned j = 0; j < NPAR; j++) {        // Horner's way, from the last byte
		uint8_t s = 0;
		for (unsigned i = NPAR + (r->len - MSG - c + 1u) / 2u; i--;) {
			const uint8_t *p = at(r, c, i);
			s = (uint8_t)(mul(r, s, r->ex[j]) ^ (p ? *p : 0u));
		}
		syn[j] = s;
		any |= s;
	}
	if (!any)
		return 0;
	for (unsigned n = 0; n < NPAR; n++) {        // Berlekamp and Massey: la, whose roots say where
		uint8_t d = syn[n], old[NPAR + 1u], q;
		for (unsigned i = 1; i <= deg; i++)
			d ^= mul(r, la[i], syn[n - i]);
		if (!d) {
			gap++;
			continue;
		}
		memcpy(old, la, sizeof old);
		q = mul(r, d, inv(r, b));
		for (unsigned i = 0; i + gap <= NPAR; i++)
			la[i + gap] ^= mul(r, q, pr[i]);
		if (2u * deg <= n) {
			deg = n + 1u - deg;
			memcpy(pr, old, sizeof pr);
			b = d;
			gap = 1;
		} else
			gap++;
	}
	if (deg > NPAR / 2u)
		return -1;
	for (unsigned i = 0; i < NPAR; i++) {        // syn * la, cut: says by how much
		om[i] = 0;
		for (unsigned j = 0; j <= i && j <= deg; j++)
			om[i] ^= mul(r, la[j], syn[i - j]);
	}
	for (unsigned i = 0; i < 255u; i++) {
		uint8_t x = r->ex[(255u - i) % 255u], s = 0, o = 0, dl = 0, pw = 1;
		for (unsigned j = 0; j <= deg; j++) {
			uint8_t v = mul(r, la[j], pw);
			s ^= v;
			if (j & 1u)
				dl ^= v;                         // x times la's derivative
			o ^= mul(r, om[j], pw);
			pw = mul(r, pw, x);
		}
		if (s)
			continue;
		if (!dl || found >= deg || !at(r, c, i))
			return -1;
		pos[found] = (uint8_t)i;
		val[found++] = mul(r, o, inv(r, dl));
	}
	if (found != deg)
		return -1;
	for (unsigned i = 0; i < found; i++)
		*at(r, c, pos[i]) ^= val[i];
	return (int)found;
}

// ---- what the blocks say ----
static uint16_t crc(const uint8_t *p, unsigned n)
{
	unsigned c = 0xFFFFu;

	while (n--) {
		c ^= (unsigned)*p++ << 8;
		for (int b = 0; b < 8; b++)
			c = c & 0x8000u ? c << 1 ^ 0x1021u : c << 1;
	}
	return (uint16_t)c;
}
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le24(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16; }
static uint32_t le32(const uint8_t *p) { return le24(p) | (uint32_t)p[3] << 24; }

static float cf(const Rs41_t *r, unsigned at_) { float f; memcpy(&f, r->cal + at_, 4); return f; }
static bool heard(const Rs41_t *r, unsigned a, unsigned b)   // the calibration's parts a to b
{
	for (; a <= b; a++)
		if (!r->have[a])
			return false;
	return true;
}

// Each sensor is measured between two references: 0 at the lower, 1 at the upper
static bool ratio(const uint8_t *d, unsigned i, float *q)
{
	float f = (float)le24(d + 9u * i), lo = (float)le24(d + 9u * i + 3u), hi = (float)le24(d + 9u * i + 6u);

	if (hi <= lo)
		return false;
	*q = (f - lo) / (hi - lo);
	return true;
}

static bool thermo(const Rs41_t *r, const uint8_t *d, unsigned i, unsigned poly, unsigned fine, float *t)   // a platinum resistor
{
	float r1 = cf(r, 61), r2 = cf(r, 65), q, o;

	if (!ratio(d, i, &q))
		return false;
	o = (r1 + q * (r2 - r1)) * cf(r, fine);
	o = (cf(r, poly) + o * (cf(r, poly + 4u) + o * cf(r, poly + 8u)) + cf(r, fine + 4u)) * (1.0f + cf(r, fine + 8u));
	*t = o;
	return o > -120.0f && o < 90.0f;
}

static float steam(float c)                      // water's vapour pressure, Pa (Hyland and Wexler)
{
	float k = c + 273.15f;
	return M_Exp(-5800.2206f / k + 1.3914993f + 6.5459673f * M_Log(k) + k * (-4.8640239e-2f + k * (4.1764768e-5f - 1.4452093e-8f * k)));
}

static float usual_p(float h)                    // the standard atmosphere, hPa: for a sonde without a barometer
{
	if (h > 32000.0f)
		return 8.6802f * M_Exp(-12.2009f * M_Log(1.0f + 0.0028f * (h - 32000.0f) / 228.65f));
	if (h > 20000.0f)
		return 54.7489f * M_Exp(-34.1626f * M_Log(1.0f + 0.001f * (h - 20000.0f) / 216.65f));
	if (h > 11000.0f)
		return 226.321f * M_Exp(-0.0341626f * (h - 11000.0f) / 216.65f);
	return 1013.25f * M_Exp(5.25579f * M_Log(1.0f - 0.0065f * h / 288.15f));
}

static float poly(const Rs41_t *r, unsigned a, unsigned n, float x)   // n coefficients of the calibration from byte a on
{
	float b = 0;

	while (n--)
		b = b * x + cf(r, a + 4u * n);
	return b;
}

static bool humid(const Rs41_t *r, const uint8_t *d, float t, float th, float p, float *out)   // a capacitor, heated to th
{
	float q, c, x = (th - 20.0f) / 180.0f, sum = 0, aj = 1.0f, cj = 1.0f, less = 0;

	if (!ratio(d, 1, &q) || cf(r, 117) == 0)
		return false;
	c = ((cf(r, 69) + (cf(r, 73) - cf(r, 69)) * q) / cf(r, 117) - 1.0f) * cf(r, 121);
	p *= 0.001f;
	for (unsigned j = 0; j < 3u; j++) {          // thin air changes the capacitor
		float h = cf(r, 678u + 4u * j);
		less += h * (p / (1.0f + h * p) - cj / (1.0f + h)) * poly(r, 698u + 16u * j, 4, x);
		cj *= c;
	}
	c -= less;
	for (unsigned j = 0; j < 7u; j++) {
		sum += aj * poly(r, 125u + 24u * j, 6, x);
		aj *= c;
	}
	sum *= steam(th) / steam(t);
	if (!(sum > -50.0f && sum < 200.0f))
		return false;
	*out = sum < 0 ? 0 : sum > 100.0f ? 100.0f : sum;
	return true;
}

static bool press(const Rs41_t *r, const uint8_t *d, float *out)   // RS41-SGP: a barometer
{
	static const uint8_t AT[6][4] = { { 0, 7, 11, 15 }, { 1, 8, 12, 16 }, { 2, 9, 13, 17 }, { 3, 10, 14, 255 }, { 4, 255, 255, 255 }, { 5, 255, 255, 255 } };
	float q, a, b = (float)(int16_t)le16(d + 38) * 0.01f, aj = 1.0f, sum = 0;

	if (!ratio(d, 3, &q) || q == 0)
		return false;
	a = cf(r, 630) / q;
	for (unsigned j = 0; j < 6u; j++) {
		float c = 0;
		for (unsigned k = 4; k--;)
			c = c * b + (AT[j][k] == 255u ? 0 : cf(r, 606u + 4u * AT[j][k]));
		sum += aj * c;
		aj *= a;
	}
	*out = sum;
	return sum > 0.5f && sum < 1200.0f;
}

static void sensors(Rs41_t *r, const uint8_t *d)
{
	float t, th, v;

	gTlm.has &= (uint16_t)~(HAS_T | HAS_RH | HAS_P);
	if (r->have[0x21] && r->cal[0x21F] == 'P' && heard(r, 0x25, 0x2A) && press(r, d, &v)) {
		gTlm.p = v;
		gTlm.has |= HAS_P;
	}
	if (!heard(r, 3, 6) || !thermo(r, d, 0, 77, 89, &t))
		return;
	gTlm.t = t;
	gTlm.has |= HAS_T;
	if (gTlm.has & HAS_ALT && heard(r, 7, 0x13) && heard(r, 0x2A, 0x2E) && thermo(r, d, 2, 293, 305, &th) &&
	    humid(r, d, t, th, gTlm.has & HAS_P ? gTlm.p : usual_p(gTlm.alt), &v)) {
		gTlm.rh = v;
		gTlm.has |= HAS_RH;
	}
}

static bool status(Rs41_t *r, const uint8_t *d)  // block 0x79: who, and a part of the calibration
{
	unsigned k = d[23];
	bool same = true;

	for (unsigned i = 0; i < 8u; i++) {
		if (d[2u + i] < 0x21u || d[2u + i] > 0x7Au)
			return false;
		same = same && gTlm.id[i] == (char)d[2u + i];
	}
	if (gTlm.kind != SONDE_RS41 || !same) {
		memset(&gTlm, 0, sizeof gTlm);
		RS41_New(r);
		gTlm.kind = SONDE_RS41;
		memcpy(gTlm.id, d + 2, 8);
		memcpy(gTlm.model, "RS41", 5);
	}
	gTlm.frame = le16(d);
	gTlm.batt = (float)d[10] * 0.1f;
	gTlm.has |= HAS_BATT;
	if (k < 51u) {
		memcpy(r->cal + 16u * k, d + 24, 16);
		if (!r->have[k])
			gStat.cal++;
		r->have[k] = 1;
	}
	if (r->have[0]) {
		gTlm.khz = 400000u + 40u * r->cal[3] + (r->cal[2] & 0xC0u) * 10u / 64u;
		gTlm.has |= HAS_FREQ;
	}
	if (r->have[0x21]) {                         // "RS41-SG"; its last two letters may come with the next part
		for (unsigned i = 0, n = r->have[0x22] ? 10u : 8u; i < 10u; i++) {
			char c = i < n ? (char)r->cal[0x218u + i] : 0;
			gTlm.model[i] = c > ' ' && c < 0x7F ? c : 0;
		}
		if (!gTlm.model[0])
			memcpy(gTlm.model, "RS41", 5);
	}
	return true;
}

static void place(const uint8_t *d)
{
	int32_t x[3];
	int16_t v[3];

	for (unsigned i = 0; i < 3u; i++) {
		x[i] = (int32_t)le32(d + 4u * i);
		v[i] = (int16_t)le16(d + 12u + 2u * i);
	}
	gTlm.has &= (uint16_t)~(HAS_POS | HAS_ALT | HAS_WIND | HAS_CLIMB);
	M_Ecef(x, v, &gTlm);
	if (gTlm.has & HAS_POS)
		gStat.fixes++;
}

static void frame(Rs41_t *r)
{
	static const uint8_t KNOWN[][2] = { { 0x79, 0x28 }, { 0x7A, 0x2A }, { 0x7C, 0x1E }, { 0x7D, 0x59 }, { 0x7B, 0x15 }, { 0x96, 0x0A }, { 0x82, 0x26 }, { 0x83, 0x29 } };
	const uint8_t *ptu = 0;
	int a, b;
	bool who = false;

	for (unsigned i = 8; i < r->len; i++)
		r->f[i] ^= MASK[i & 63u];
	a = repair(r, 0);
	b = repair(r, 1);
	for (unsigned k = 57u; k + 4u <= r->len;) {  // block by block: its name, its length, what it says, a CRC
		const uint8_t *p = r->f + k, *d = p + 2;
		unsigned n = p[1];
		if (k + n + 4u > r->len)
			break;
		if (crc(d, n) != le16(d + n)) {
			unsigned i = 0;
			while (i < sizeof KNOWN / sizeof KNOWN[0] && (KNOWN[i][0] != p[0] || KNOWN[i][1] != n))
				i++;
			if (i == sizeof KNOWN / sizeof KNOWN[0])
				break;                           // where the next one is cannot be told
			k += n + 4u;
			continue;
		}
		if (p[0] == 0x79u && n >= 40u)
			who = status(r, d);
		else if (!who)
			;                                    // whose it is has to come first
		else if (p[0] == 0x7Au && n >= 42u)
			ptu = d;                             // after the height: the humidity takes it
		else if (p[0] == 0x7Cu && n >= 6u) {
			uint32_t s = le32(d + 2) / 1000u;    // of the GPS week; 18 s ahead of UTC since 2017
			s = (s + 604800u - 18u) % 86400u;
			gTlm.h = (uint8_t)(s / 3600u);
			gTlm.m = (uint8_t)(s / 60u % 60u);
			gTlm.s = (uint8_t)(s % 60u);
			gTlm.has |= HAS_TIME;
		} else if (p[0] == 0x7Bu && n >= 21u) {
			place(d);
			gTlm.sats = d[18];
			gTlm.has |= HAS_SATS;
		} else if (p[0] == 0x82u && n >= 38u) {  // the newer board: position, and the time in UTC
			place(d);
			if (d[22] < 24u && d[23] < 60u && d[24] < 61u) {
				gTlm.h = d[22];
				gTlm.m = d[23];
				gTlm.s = d[24];
				gTlm.has |= HAS_TIME;
			}
		}
		k += n + 4u;
	}
	if (ptu)
		sensors(r, ptu);
	if (who) {
		gStat.good++;
		gStat.news++;
		gStat.fixed += (uint32_t)((a > 0 ? a : 0) + (b > 0 ? b : 0));
	} else
		gStat.bad++;
}

bool RS41_Bit(Rs41_t *r, uint32_t k, bool one)
{
	unsigned i = 8u + k / 8u, b = k & 7u;

	if (!k)
		r->len = RS41_LEN;
	if (!b)
		r->f[i] = 0;
	r->f[i] |= (uint8_t)((unsigned)one << b);
	if (b < 7u)
		return true;
	if (i == 56u) {                              // 0x0F: a short frame, 0xF0 a long one; the nearer of the two
		unsigned v = (r->f[i] ^ MASK[i & 63u]) ^ 0x0Fu, n = 0;
		for (; v; v &= v - 1u)
			n++;
		r->len = n > 4u ? RS41_LONG : RS41_LEN;
	}
	if (i + 1u < r->len)
		return true;
	frame(r);
	return false;
}

#ifdef __clang__
#pragma clang attribute pop
#pragma clang attribute pop
#endif

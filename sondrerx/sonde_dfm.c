// SONDRE RX: GRAW DFM-06, DFM-09 and DFM-17. 1250 bits a second in Manchester code, so 2500 chips; 280 bits a frame,
// 4.5 frames a second: all there is to say takes one second.
// Every 4 bits are sent as 8 (Hamming), spread over the block. There is no checksum: a position counts only when the next one is close to it.
// The layout is as found out by the radiosonde community: rs1729 (github.com/rs1729/RS) and DF9DQ. Written anew here.
#ifdef __clang__
#pragma clang attribute push (__attribute__((target("arch=r3"))), apply_to = function)
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)   // the app has to fit in 16 KB
#endif
#include "sonde.h"

void *memcpy(void *to, const void *from, size_t n);
void *memset(void *to, int v, size_t n);

static struct { int32_t val, cand; bool ok, seen; } s_lat, s_lon, s_alt;

void DFM_New(Dfm_t *d)
{
	memset(d, 0, sizeof *d);
	memset(&s_lat, 0, sizeof s_lat);
	memset(&s_lon, 0, sizeof s_lon);
	memset(&s_alt, 0, sizeof s_alt);
}

static bool close_to(int32_t a, int32_t b, int32_t by)
{
	int64_t x = (int64_t)a - b;
	return x <= by && x >= -(int64_t)by;
}
#define TRACK(t, v, by) track(&(t).val, &(t).cand, &(t).ok, &(t).seen, v, by)
static bool track(int32_t *val, int32_t *cand, bool *ok, bool *seen, int32_t v, int32_t by)
{
	bool good = (*ok && close_to(v, *val, by)) || (*seen && close_to(v, *cand, by));

	*cand = v;
	*seen = true;
	if (good) {
		*val = v;
		*ok = true;
	}
	return good;
}

// n codewords spread over soft[]: the 16 possible ones are tried, the likeliest is it. The number of bits that had to be turned.
static unsigned block(const int8_t *soft, unsigned n, uint8_t *nib)
{
	static const uint8_t CODE[16] = { 0x00, 0x1E, 0x2D, 0x33, 0x4B, 0x55, 0x66, 0x78, 0x87, 0x99, 0xAA, 0xB4, 0xCC, 0xD2, 0xE1, 0xFF };
	unsigned turned = 0;

	for (unsigned i = 0; i < n; i++) {
		int best = -100000;
		unsigned is = 0, hard = 0, x;
		for (unsigned j = 0; j < 8u; j++)
			hard = hard << 1 | (soft[n * j + i] > 0);
		for (unsigned c = 0; c < 16u; c++) {
			int sum = 0;
			for (unsigned j = 0; j < 8u; j++)
				sum += CODE[c] & 0x80u >> j ? soft[n * j + i] : -soft[n * j + i];
			if (sum > best) {
				best = sum;
				is = c;
			}
		}
		nib[i] = (uint8_t)is;
		for (x = hard ^ CODE[is]; x; x &= x - 1u)
			turned++;
	}
	return turned;
}

static uint32_t bits(const uint8_t *nib, unsigned from, unsigned n)
{
	uint32_t v = 0;

	for (; n; n--, from++)
		v = v << 1 | (nib[from / 4u] >> (3u - from % 4u) & 1u);
	return v;
}

static float fl24(uint32_t v) { return (float)(v & 0xFFFFFu) / (float)(1u << (v >> 20 & 15u)); }

static void fresh(void)                          // another sonde than the one shown
{
	memset(&gTlm, 0, sizeof gTlm);
	gTlm.kind = SONDE_DFM;
	memcpy(gTlm.model, "DFM", 4);
}

static void name(Dfm_t *d, uint32_t sn, bool bcd, uint8_t type)
{
	char b[12], t[12];
	unsigned n = 0, k = 0;
	bool same = true;

	b[k++] = 'D';
	do
		t[n++] = (char)('0' + (bcd ? sn & 15u : sn % 10u)), sn = bcd ? sn >> 4 : sn / 10u;
	while (sn && n < 10u);
	while (n)
		b[k++] = t[--n];
	b[k] = 0;
	for (unsigned i = 0; i <= k; i++)
		same = same && gTlm.id[i] == b[i];
	if (!same) {
		if (gTlm.id[0]) {                        // the one before had a name: this is not it
			DFM_New(d);
			fresh();
		}
		memcpy(gTlm.id, b, k + 1u);
	}
	d->type = type;
	memcpy(gTlm.model, type == 6u ? "DFM-06" : type == 9u ? "DFM-09" : "DFM-17", 7);
}

static void thermistor(const Dfm_t *d)           // 5 kOhm at 25 C, against two resistors; a curve through its table
{
	unsigned o = d->ptype ? 1u : 0u, a = d->ptype ? 5u : 3u, b = d->ptype ? 6u : 4u;
	float f = fl24(d->ch[o]), lo = fl24(d->ch[a]), hi = fl24(d->ch[b]), l, t;

	if (!d->type || !(d->ch_ok >> o & 1u) || !(d->ch_ok >> a & 1u) || !(d->ch_ok >> b & 1u) || !(f > lo) || !(hi > 0))
		return;
	l = M_Log((f - lo) / hi * (d->type == 17u ? 332000.0f : 220000.0f));
	t = 1.0f / (1.09698417e-3f + l * (2.39564629e-4f + l * (2.48821437e-6f + l * 5.84354921e-8f))) - 273.15f;
	if (t > -120.0f && t < 90.0f) {
		gTlm.t = t;
		gTlm.has |= HAS_T;
	}
}

static void channel(Dfm_t *d, const uint8_t *n)  // one of the measuring channels, in turn
{
	unsigned c = n[0], k = n[1];
	uint32_t v = bits(n, 4, 24);

	if (c > 4u && !(v & 0xFFFFFu))
		d->nul = (uint8_t)(c << 4 | k);
	if (c > 5u && (d->nul & 0x58u) == 0x58u && c == (d->nul >> 4) + 1u) {   // DFM-06: the number as it is printed
		bool dec = true;
		for (unsigned i = 1; i < 7u; i++)
			dec = dec && n[i] < 10u;
		if (dec && v && v == d->last_sn) {
			d->ptype = c == 8u;
			name(d, v, true, 6);
		}
		d->last_sn = v;
		return;
	}
	if (c > 5u && k == 0xCu && c > d->top)
		d->top = (uint8_t)c, d->half = 0;
	if (c > 5u && c == d->top && k == 0xCu && (v & 15u) < 2u) {   // DFM-09, DFM-17: in two halves, in the last channel
		d->sn[v & 1u] = (uint16_t)(v >> 4);
		d->half |= (uint8_t)(1u << (v & 1u));
		if (d->half == 3u) {
			uint32_t sn = (uint32_t)d->sn[0] << 16 | d->sn[1];
			d->half = 0;
			if (sn && sn == d->last_sn) {
				uint8_t type = c == 0xBu || c >= 0xDu || (c == 0xAu && sn >= 23000000u) ? 17u : 9u;
				bool p = c >= 0xDu;
				if (c == 0xCu) {
					p = (d->ch_ok & 1u << 6) && fl24(d->ch[6]) < 220000.0f;
					type = p ? 9u : 17u;
				}
				name(d, sn, false, type);
				d->ptype = p;
				d->top = (uint8_t)c;
			}
			d->last_sn = sn;
		}
		return;
	}
	if (c <= 8u) {
		unsigned o = d->ptype ? 7u : 5u;
		d->ch[c] = v;
		d->ch_ok |= (uint16_t)(1u << c);
		if (c == (d->ptype ? 1u : 0u))
			thermistor(d);
		if (c == o && d->type > 6u) {
			float u = (float)(v >> 4 & 0xFFFFu) * 0.001f;
			if (u > 0.5f && u < 15.0f) {
				gTlm.batt = u;
				gTlm.has |= HAS_BATT;
			}
		}
	}
}

static void wind(uint32_t v) { gTlm.speed = (float)(int16_t)v * 0.01f; }
static void course(uint32_t v) { gTlm.course = (float)(v & 0xFFFFu) * 0.01f; if (gTlm.course < 360.0f) gTlm.has |= HAS_WIND; else gTlm.has &= (uint16_t)~HAS_WIND; }
static void climb(uint32_t v) { gTlm.climb = (float)(int16_t)v * 0.01f; gTlm.has |= HAS_CLIMB; }

static bool lat(uint32_t v)
{
	int32_t x = (int32_t)v;

	if (!x || x > 900000000 || x < -900000000 || !TRACK(s_lat, x, 200000))
		return false;
	gTlm.lat = x;
	return true;
}
static bool lon(uint32_t v)
{
	int32_t x = (int32_t)v;

	if (!x || x > 1800000000 || x < -1800000000 || !TRACK(s_lon, x, 400000))
		return false;
	gTlm.lon = x;
	if (s_lat.ok) {
		gTlm.has |= HAS_POS;
		gStat.fixes++;
	}
	return true;
}
static bool height(uint32_t v)                   // cm
{
	int32_t x = (int32_t)v;

	if (x < -100000 || x > 6000000 || !TRACK(s_alt, x, 50000))
		return false;
	gTlm.alt = (float)x * 0.01f;
	gTlm.has |= HAS_ALT;
	return true;
}

static void data(Dfm_t *d, const uint8_t *n)     // 48 bits and a number: which of nine it is
{
	uint32_t a = bits(n, 0, 32), b = bits(n, 32, 16);
	bool other;

	if (n[12] == 0u) {
		uint32_t mode = bits(n, 16, 8);
		d->layout = mode == 3u || mode == 4u ? 3u : 2u;
		gTlm.frame = bits(n, 24, 8);
	}
	if (!d->layout)
		return;
	other = d->layout == 3u;
	switch (n[12]) {
	case 0:
		if (other) {
			d->sec = (uint8_t)((a >> 16) / 1000u);
			wind(b);
		}
		break;
	case 1:
		if (!other)
			d->sec = (uint8_t)(b / 1000u);
		else if (lat(a))
			course(b);
		break;
	case 2:
		if (other ? lon(a) : lat(a))
			other ? climb(b) : wind(b);
		break;
	case 3:
		if (other)
			height(a);
		else if (lon(a))
			course(b);
		break;
	case 4:
		if (!other && height(a))
			climb(b);
		break;
	case 8: {
		uint32_t h = bits(n, 21, 5), m = bits(n, 26, 6);
		if (h < 24u && m < 60u && d->sec < 61u) {
			gTlm.h = (uint8_t)h;
			gTlm.m = (uint8_t)m;
			gTlm.s = d->sec;
			gTlm.has |= HAS_TIME;
		}
		gTlm.sats = (uint8_t)bits(n, 32, 8);
		if (gTlm.sats && gTlm.sats < 40u)
			gTlm.has |= HAS_SATS;
		break;
	}
	}
}

static void frame(Dfm_t *d)
{
	uint8_t c[7], x[13], y[13];
	unsigned ec = block(d->soft, 7, c), ex = block(d->soft + 56, 13, x), ey = block(d->soft + 160, 13, y);
	bool bc = ec <= 3u, bx = ex <= 8u, by = ey <= 8u;

	if (gTlm.kind != SONDE_DFM) {                // the first one has to be beyond doubt
		if (!bc || !bx || !by || ec + ex + ey > 9u) {
			gStat.bad++;
			return;
		}
		DFM_New(d);
		fresh();
	}
	if (bc)
		channel(d, c);
	if (bx)
		data(d, x);
	if (by)
		data(d, y);
	if (bx || by)
		gStat.news++;
	if (bc && bx && by) {
		gStat.good++;
		gStat.fixed += ec + ex + ey;
	} else
		gStat.bad++;
}

static float s_first;
bool DFM_Bit(Dfm_t *d, uint32_t k, float chip)
{
	float v;

	if (!(k & 1u)) {
		s_first = chip;
		return true;
	}
	v = (chip - s_first) * 50.0f;                // 10: 0, 01: 1
	d->soft[k >> 1] = (int8_t)(v > 120.0f ? 120 : v < -120.0f ? -120 : (int)v);
	if (k + 1u < 2u * DFM_BITS)
		return true;
	frame(d);
	return false;
}

#ifdef __clang__
#pragma clang attribute pop
#pragma clang attribute pop
#endif

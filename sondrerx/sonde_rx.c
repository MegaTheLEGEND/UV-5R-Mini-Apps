// SONDRE RX: the samples of an FM receiver to bits, for both kinds of sonde at the same time. For each kind a low-pass, then its sync word
// is looked for (hard bits first, a correlation where they fit), which gives the timing, the way up and the two levels; from there the bits
// are followed. RS41: 5 samples a bit. DFM: 9.6 a chip, so its samples are first made 12 500 a second: 5 again.
#ifdef __clang__
#pragma clang attribute push (__attribute__((target("arch=r3"))), apply_to = function)
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)   // the app has to fit in 16 KB
#endif
#include "sonde.h"

void *memset(void *to, int v, size_t n);

Tlm_t  gTlm;
Stat_t gStat;

#define RING 4096u                               // samples, 170 ms: as long as the screen may hold up the main loop
#define HIST 512u
#define SPS  5u
#define HALF 9u                                  // the low-passes: 2 * HALF + 1 taps at most
#define FULL (2u * HALF + 1u)
#define LP_RS41  { 0.22379f, 0.19532f, 0.12716f, 0.05686f, 0.01325f, -0.00126f, -0.00322f }   // to 2500 Hz
#define LP_DFM   { 0.13981f, 0.13246f, 0.11232f, 0.08442f, 0.05517f, 0.03027f, 0.01301f, 0.00365f, 0.0f, -0.00121f }   // to 1500 Hz
#ifndef K_TIME
#define K_TIME 0.02f
#endif
#ifndef K_MID
#define K_MID  0.011f
#endif
#define K_SIZE 0.001f

typedef struct {
	float    h[HIST];
	uint32_t n, sr[SPS][2], sync[2];             // sync: first bit sent in the highest place of [0]
	uint32_t at, k;                              // the next bit's sample, its number
	uint32_t b_at;
	float    frac, mid, size, dc, best, sure;
	float    need;                               // how alike (squared) a sync has to be
	uint8_t  ph, len, off;                       // off: hard bits that may be wrong
	bool     on, up, last;
} Dem_t;

typedef struct {
	volatile int16_t  ring[RING];
	volatile uint32_t in;
	uint32_t out;
	float    lp[2u * FULL], was, t;
	uint8_t  li;
	Dem_t    d[2];
	Rs41_t   rs41;
	Dfm_t    dfm;
} All_t;

static All_t *volatile s;

uint32_t SONDE_Room(void) { return sizeof(All_t); }

static void dem_new(Dem_t *d, uint32_t a, uint32_t b, unsigned len, unsigned off, float need)
{
	memset(d, 0, sizeof *d);
	d->sync[0] = a;
	d->sync[1] = b;
	d->len = (uint8_t)len;
	d->off = (uint8_t)off;
	d->need = need;
}

void SONDE_Retune(void)
{
	All_t *p = s;

	memset(&gTlm, 0, sizeof gTlm);
	memset(&gStat, 0, sizeof gStat);
	if (!p)
		return;
	RS41_New(&p->rs41);
	DFM_New(&p->dfm);
	dem_new(&p->d[0], 0x086D5388u, 0x4469481Fu, 64, 11, 0.50f);   // 10 B6 CA 11 22 96 12 F8, the low bit first
	dem_new(&p->d[1], 0x9A995A55u, 0, 32, 5, 0.67f);
	p->out = p->in;
}

void SONDE_Reset(void *room)
{
	s = 0;
	if (!room) {
		SONDE_Retune();
		return;
	}
	memset(room, 0, sizeof(All_t));
	RS41_Init(&((All_t *)room)->rs41);
	s = room;
	SONDE_Retune();
}

void SONDE_Push(const int16_t *x, uint32_t n)
{
	All_t *p = s;

	if (!p)
		return;
	while (n--)
		p->ring[p->in++ & (RING - 1u)] = *x++;
}

static unsigned ones(uint32_t v)
{
	v -= v >> 1 & 0x55555555u;
	v = (v & 0x33333333u) + (v >> 2 & 0x33333333u);
	return ((v + (v >> 4)) & 0x0F0F0F0Fu) * 0x01010101u >> 24;
}

// the sync's last bit at sample e: how alike, squared; what a 1 is above the middle; the middle
static float alike(const Dem_t *d, uint32_t e, float *size, float *mid)
{
	float sum = 0, ss = 0, sy = 0, w = 0, n = (float)d->len, cov, var, ww;

	for (unsigned i = 0; i < d->len; i++) {
		float v = d->h[(e - (d->len - 1u - i) * SPS) & (HIST - 1u)];
		sum += v;
		ss += v * v;
		if (d->sync[i >> 5] << (i & 31u) & 0x80000000u) {
			sy += v;
			w += 1.0f;
		} else {
			sy -= v;
			w -= 1.0f;
		}
	}
	cov = sy - sum * w / n;
	var = ss - sum * sum / n;
	ww = n - w * w / n;
	*size = cov / ww;
	*mid = (sum - *size * w) / n;
	return var > 0 ? cov * cov / (var * ww) : 0;
}

static bool give(unsigned which, uint32_t k, float x)
{
	return which ? DFM_Bit(&s->dfm, k, x) : RS41_Bit(&s->rs41, k, x > 0);
}

static void bit(Dem_t *d, unsigned which)
{
	float a = d->h[d->at & (HIST - 1u)], b = d->h[(d->at + 1u) & (HIST - 1u)], sg = d->up ? 1.0f : -1.0f;
	float v = a + d->frac * (b - a), x = (v - d->mid) * sg / d->size, e;
	bool one = x > 0;

	e = v - d->mid - (one ? sg : -sg) * d->size;
	d->mid += K_MID * e;
	d->size += K_SIZE * e * (one ? sg : -sg);
	if (one != d->last) {                        // a crossing: in the middle between the two bits, when on time
		float p = d->frac + 2.5f, t;
		uint32_t k = d->at - SPS + (uint32_t)(int)p;
		p -= (float)(int)p;
		a = d->h[k & (HIST - 1u)];
		b = d->h[(k + 1u) & (HIST - 1u)];
		t = (a + p * (b - a) - d->mid) * sg / d->size * (one ? 0.5f : -0.5f);   // over 0: crossed already, so late
		d->frac -= K_TIME * (float)SPS * (t > 0.5f ? 0.5f : t < -0.5f ? -0.5f : t);
	}
	d->last = one;
	if (!give(which, d->k++, x))
		d->on = false;
	d->at += SPS;
	if (d->frac >= 1.0f)
		d->frac -= 1.0f, d->at++;
	else if (d->frac < 0)
		d->frac += 1.0f, d->at--;
}

static void sample(Dem_t *d, unsigned which, float v)
{
	uint32_t now = d->n++, *r = d->sr[d->ph];
	unsigned wrong;

	d->h[now & (HIST - 1u)] = v;
	d->dc += (v - d->dc) * (1.0f / 128.0f);
	if (d->len > 32u)
		r[0] = r[0] << 1 | r[1] >> 31;
	r[d->len > 32u] = r[d->len > 32u] << 1 | (v > d->dc);
	d->ph = (uint8_t)(d->ph + 1u == SPS ? 0u : d->ph + 1u);
	while (d->on && (int32_t)(now - d->at) > 0)
		bit(d, which);
	wrong = ones(r[0] ^ d->sync[0]) + (d->len > 32u ? ones(r[1] ^ d->sync[1]) : 0u);
	if (wrong <= d->off || wrong + d->off >= d->len) {
		float size, mid, q = alike(d, now, &size, &mid);
		if (q > d->need && q > d->best && (!d->on || q > d->sure)) {
			d->best = q;
			d->b_at = now;
		}
	}
	if (d->best > 0 && now - d->b_at >= 2u) {    // past the best place
		float size, mid, x, y, l, c, h;
		c = alike(d, d->b_at, &size, &mid);
		l = alike(d, d->b_at - 1u, &x, &y);
		h = alike(d, d->b_at + 1u, &x, &y);
		d->sure = d->best;
		d->best = 0;
		d->up = size > 0;
		d->size = size > 0 ? size : -size;
		d->mid = mid;
		x = 2.0f * c - l - h;                    // between the samples: the top of a parabola
		d->frac = x > 0 ? 0.5f * (h - l) / x : 0;
		d->frac = d->frac > 0.5f ? 0.5f : d->frac < -0.5f ? -0.5f : d->frac;
		d->at = d->b_at + SPS;
		if (d->frac < 0)
			d->frac += 1.0f, d->at--;
		d->last = d->sync[(d->len - 1u) >> 5] & 1u;
		d->k = 0;
		d->on = true;
		gStat.syncs++;
	}
}

static float pass(const float *x, const float *tap, int n)   // a low-pass around x
{
	float f = x[0] * tap[0];

	for (int i = 1; i < n; i++)
		f += (x[-i] + x[i]) * tap[i];
	return f;
}

static void one(All_t *p, int16_t in)
{
	static const float RS[] = LP_RS41, DF[] = LP_DFM;
	const float *x;
	float g;

	p->lp[p->li] = p->lp[p->li + FULL] = (float)in;
	p->li = (uint8_t)(p->li + 1u == FULL ? 0u : p->li + 1u);
	x = p->lp + p->li + HALF;
	sample(&p->d[0], 0, pass(x, RS, sizeof RS / sizeof RS[0]));
	g = pass(x, DF, sizeof DF / sizeof DF[0]);
	while (p->t <= 1.0f) {                       // 24 000 to 12 500
		sample(&p->d[1], 1, p->was + p->t * (g - p->was));
		p->t += 1.92f;
	}
	p->t -= 1.0f;
	p->was = g;
}

void SONDE_Poll(void)
{
	All_t *p = s;
	uint32_t to;

	if (!p)
		return;
	to = p->in;                                  // what is there now: it has to come back
	if (to - p->out > RING) {                    // held up for too long: some are gone
		gStat.lost += to - p->out - RING / 2u;
		p->out = to - RING / 2u;
		p->d[0].on = p->d[1].on = false;
	}
	while (p->out != to)
		one(p, p->ring[p->out++ & (RING - 1u)]);
}

#ifdef __clang__
#pragma clang attribute pop
#pragma clang attribute pop
#endif

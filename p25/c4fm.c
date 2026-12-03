// P25 Phase 1, all four levels, from the demodulated samples of an FM receiver (600 000 a second).
//
// C4FM_Feed: a two-stage moving sum, one of 25 samples kept (24 000 a second, 5 a symbol), into a ring. C4FM_Poll: a low pass, then
// the sync of 24 symbols is looked for by correlation; it gives the timing, the size of a level and the middle, so there is nothing to
// lock: each frame starts with one. After the published descriptions of TIA-102.BAAA; tests/c4fm_host.py in the firmware checks it.
#include "c4fm.h"

#ifdef __clang__                     // the radio: the processor's float unit (the stock firmware uses it too), not the library
#pragma clang attribute push (__attribute__((target("arch=r3"))), apply_to = function)
#endif

void *memset(void *to, int v, __SIZE_TYPE__ n);

C4fm_t gC4fm;

#define RING  2048u                  // samples at 24 kHz, 85 ms
#define SPS   5u
#define TAPS  15u
#define HIST  128u                   // filtered samples kept, a power of two; the sync spans 116

typedef struct {
	volatile int16_t  ring[RING];
	volatile uint32_t in;
	uint32_t out, i1, i2, c1, c2, dec;
	float    raw[TAPS], h[HIST];
	uint32_t n;                      // filtered samples so far
	float    best, b_a, b_m, r1, before, after;
	uint32_t b_at;                   // where the best correlation is
	bool     on;
	uint32_t sym_at;                 // the next symbol's sample
	uint32_t len, i, nb;             // bits of the frame, the next symbol, bits so far
	float    a, m, err, frac;        // frac: the symbols' middle, in samples from sym_at (-1/2 to 1/2)
	float    soft[98];
	uint8_t  bits[216];              // data bits of the frame, status symbols taken out
	uint8_t  from[49][4];
	uint16_t nac_old;
} Rx_t;
_Static_assert(sizeof(Rx_t) <= C4FM_ROOM, "C4FM_ROOM");
static Rx_t *volatile s;

// a low pass at 2.6 kHz for 24 kHz, from the middle out
static const float FIR[8] = { 0.2238f, 0.2068f, 0.1513f, 0.0795f, 0.0192f, -0.0116f, -0.0147f, -0.0084f };

static const int8_t SYNC[24] = { 3, 3, 3, 3, 3, -3, 3, 3, -3, -3, 3, 3, -3, -3, -3, -3, 3, -3, 3, -3, -3, -3, -3, -3 };

void C4FM_Reset(void *room)
{
	s = 0;
	memset(&gC4fm, 0, sizeof gC4fm);
	if (room)
		memset(room, 0, sizeof(Rx_t));
	s = room;
}

void C4FM_Feed24(const int16_t *x, uint32_t n)
{
	Rx_t *p = s;

	if (!p)
		return;
	while (n--)
		p->ring[p->in++ & (RING - 1u)] = *x++;
}

void C4FM_Feed(const volatile int32_t *x, uint32_t n)
{
	Rx_t *p = s;
	uint32_t i1, i2, dec, in;

	if (!p)
		return;
	i1 = p->i1;
	i2 = p->i2;
	dec = p->dec;
	in = p->in;
	while (n--) {
		i1 += (uint32_t)*x++;
		i2 += i1;
		if (++dec == 25u) {
			uint32_t d = i2 - p->c1;
			int32_t  e = (int32_t)(d - p->c2) >> 7;
			dec = 0;
			p->c1 = i2;
			p->c2 = d;
			p->ring[in++ & (RING - 1u)] = (int16_t)(e > 32767 ? 32767 : e < -32767 ? -32767 : e);
		}
	}
	p->i1 = i1;
	p->i2 = i2;
	p->dec = dec;
	p->in = in;
}

static float at(uint32_t k) { return s->h[k & (HIST - 1u)]; }

// the sync that would end at sample e: how alike, squared (0..1; also upside down: a is below 0 then), a level's size, the middle
static float sync_at(uint32_t e, float *a, float *m)
{
	float sum = 0, sy = 0, ss = 0, cov, var;

	for (unsigned i = 0; i < 24u; i++) {
		float v = at(e - (23u - i) * SPS);
		sum += v;
		ss += v * v;
		sy += v * (float)SYNC[i];
	}
	// 11 up and 13 down: the sync's mean is -1/4, its variance times 24 is 216 - 1.5
	cov = sy + sum * 0.25f;
	var = ss - sum * sum / 24.0f;
	*a = cov / 214.5f;
	*m = sum / 24.0f + *a * 0.25f;
	if (var <= 0)
		return 0;
	return cov * cov / (var * 214.5f);
}

// BCH (63,16): a NID with its parity
static uint64_t bch(uint32_t v)
{
	const uint64_t G = 06331141367235453ull;
	uint64_t r = (uint64_t)v << 47;

	for (int i = 62; i >= 47; i--)
		if (r >> i & 1u)
			r ^= G << (i - 47);
	return (uint64_t)v << 47 | r;
}

static unsigned ones(uint64_t v)
{
	unsigned n = 0;

	for (; v; v &= v - 1u)
		n++;
	return n;
}

static unsigned bit(unsigned i) { return s->bits[i >> 3] >> (7u - (i & 7u)) & 1u; }

static unsigned get(unsigned i, unsigned n)
{
	unsigned v = 0;

	while (n--)
		v = v << 1 | bit(i++);
	return v;
}

// the nearest NID with this NAC
static unsigned nearest(uint64_t w, unsigned nac, unsigned best, unsigned *v)
{
	static const uint8_t KIND[7] = { P25_HDU, P25_TDU, P25_LDU1, P25_TSDU, P25_LDU2, P25_PDU, P25_TDULC };

	for (unsigned k = 0; k < 7u; k++) {
		unsigned c = nac << 4 | KIND[k], d = ones(w ^ bch(c));
		if (d < best) {
			best = d;
			*v = c;
		}
	}
	return best;
}

static bool nid(void)
{
	uint64_t w = 0;
	unsigned best, v = 0, nac = get(48, 12);

	for (unsigned i = 48; i < 111u; i++)
		w = w << 1 | bit(i);
	best = nearest(w, nac, 99, &v);
	best = nearest(w, s->nac_old, best, &v);          // the one before
	for (unsigned i = 0; best > 11u && i < 12u; i++) // or with one wrong bit in it
		best = nearest(w, nac ^ 1u << i, best, &v);
	if (best > 11u)
		return false;
	gC4fm.nac = s->nac_old = (uint16_t)(v >> 4);
	gC4fm.duid = v & 15u;
	return true;
}

static const float LEVEL[4] = { 1, 3, -1, -3 };      // by dibit

// the rate-1/2 trellis code of a TSBK block, Viterbi with the levels
static bool block(uint8_t out[12])
{
	static const uint8_t CODE[4][4] = { { 0x2, 0xC, 0x1, 0xF }, { 0xE, 0x0, 0xD, 0x3 }, { 0x9, 0x7, 0xA, 0x4 }, { 0x5, 0xB, 0x6, 0x8 } };
	static const uint8_t AT[4] = { 0, 13, 25, 37 };
	float cost[4] = { 0, 1e9f, 1e9f, 1e9f };
	unsigned st, crc = 0;

	for (unsigned i = 0; i < 49u; i++) {
		unsigned p = 2u * (AT[i & 3u] + (i >> 2));
		float nc[4] = { 1e30f, 1e30f, 1e30f, 1e30f };
		for (unsigned o = 0; o < 4u; o++)
			for (unsigned d = 0; d < 4u; d++) {
				unsigned c = CODE[o][d];
				float x = s->soft[p] - LEVEL[c >> 2], y = s->soft[p + 1u] - LEVEL[c & 3u], e = cost[o] + x * x + y * y;
				if (e < nc[d]) {
					nc[d] = e;
					s->from[i][d] = (uint8_t)o;
				}
			}
		for (unsigned d = 0; d < 4u; d++)
			cost[d] = nc[d];
	}
	st = s->from[48][0];
	for (int i = 47; i >= 0; i--) {
		unsigned sh = (3u - ((unsigned)i & 3u)) * 2u;
		out[i >> 2] = (uint8_t)((out[i >> 2] & ~(3u << sh)) | st << sh);
		st = s->from[i][st];
	}
	for (unsigned i = 0; i < 10u; i++) {
		crc ^= (unsigned)out[i] << 8;
		for (int b = 0; b < 8; b++)
			crc = crc & 0x8000u ? crc << 1 ^ 0x1021u : crc << 1;
	}
	return ((crc ^ 0xFFFFu) & 0xFFFFu) == ((unsigned)out[10] << 8 | out[11]);
}

// six bits of ten, Hamming (10,6): one wrong bit put right
static unsigned hex(unsigned w)
{
	static const uint8_t H[10] = { 14, 13, 11, 7, 3, 12, 8, 4, 2, 1 };      // of bit 9 down to bit 0
	unsigned sy = 0;

	for (unsigned i = 0; i < 10u; i++)
		if (w >> (9u - i) & 1u)
			sy ^= H[i];
	for (unsigned i = 0; sy && i < 10u; i++)
		if (H[i] == sy) {
			w ^= 1u << (9u - i);
			break;
		}
	return w >> 4;
}

static void ldu(void)
{
	static const uint16_t VOICE[9] = { 112, 256, 440, 624, 808, 992, 1176, 1360, 1536 };
	static const uint16_t WORDS[6] = { 400, 584, 768, 952, 1136, 1320 };
	uint8_t w[24], b[18], o[18];

	gC4fm.ldus++;
	for (unsigned i = 0; i < 24u; i++)
		w[i] = (uint8_t)hex(get(WORDS[i / 4u] + i % 4u * 10u, 10));
	for (unsigned i = 0; i < 18u; i += 3u) {
		unsigned k = i / 3u * 4u, v = (unsigned)w[k] << 18 | (unsigned)w[k + 1u] << 12 | (unsigned)w[k + 2u] << 6 | w[k + 3u];
		o[i] = (uint8_t)(v >> 16);
		o[i + 1u] = (uint8_t)(v >> 8);
		o[i + 2u] = (uint8_t)v;
	}
	if (gC4fm.duid == P25_LDU1)
		C4FM_Lc(o);
	else
		C4FM_Es(o);
	for (unsigned v = 0; v < 9u; v++) {
		for (unsigned i = 0; i < 18u; i++)
			b[i] = (uint8_t)get(VOICE[v] + 8u * i, 8);
		C4FM_Voice(b);
	}
}

static void symbol(float v)
{
	unsigned d, sh = 6u - (s->nb & 7u);
	float e;

	v = (v - s->m) / s->a;
	d = v >= 2.0f ? 1u : v >= 0 ? 0u : v >= -2.0f ? 2u : 3u;
	e = v - LEVEL[d];
	s->err += e < 0 ? -e : e;
	if (s->i++ % 36u == 35u)
		return;                                      // a status symbol
	s->bits[s->nb >> 3] = (uint8_t)((s->bits[s->nb >> 3] & ~(3u << sh)) | d << sh);
	s->nb += 2u;
	if (s->nb == 112u) {
		if (!nid()) {
			gC4fm.nid_bad++;
			s->on = false;
			return;
		}
		gC4fm.nids++;
		s->len = gC4fm.duid == P25_LDU1 || gC4fm.duid == P25_LDU2 ? 1680u : gC4fm.duid == P25_TSDU ? 112u + 3u * 196u : 112u;
	} else if (s->nb > 112u && gC4fm.duid == P25_TSDU) {
		unsigned k = (s->nb - 114u) / 2u % 98u;
		s->soft[k] = v;
		if (k == 97u) {
			uint8_t m[12];
			if (block(m)) {
				gC4fm.tsbk_ok++;
				C4FM_Tsbk(m);
				if (m[0] & 0x80u)                    // the last one
					s->len = s->nb;
			} else
				gC4fm.tsbk_bad++;
		}
	}
	if (s->nb >= s->len) {
		gC4fm.eye = s->err / (float)(s->i - 24u);
		s->on = false;
		if (s->len == 1680u)
			ldu();
	}
}

static void sample(int32_t in)
{
	float f, a, m, r;

	for (unsigned i = TAPS - 1u; i; i--)
		s->raw[i] = s->raw[i - 1u];
	s->raw[0] = (float)in;
	f = s->raw[7] * FIR[0];
	for (unsigned i = 1; i < 8u; i++)
		f += (s->raw[7u - i] + s->raw[7u + i]) * FIR[i];
	s->h[s->n & (HIST - 1u)] = f;
	s->n++;
	if (s->n < HIST)
		return;
	if (s->on) {
		while (s->on && s->sym_at + 1u < s->n) {
			float w = at(s->sym_at), u = at(s->frac < 0 ? s->sym_at - 1u : s->sym_at + 1u);
			symbol(w + (u - w) * (s->frac < 0 ? -s->frac : s->frac));
			s->sym_at += SPS;
		}
		return;
	}
	r = sync_at(s->n - 1u, &a, &m);
	if (s->best > 0 && s->n - 2u == s->b_at)
		s->after = r;
	if (r > 0.75f && r > s->best) {
		s->before = s->r1;
		s->best = r;
		s->b_at = s->n - 1u;
		s->b_a = a;
		s->b_m = m;
	}
	s->r1 = r;
	if (s->best > 0 && s->n - 1u - s->b_at >= 3u) {     // past the peak: the frame
		gC4fm.syncs++;
		s->on = true;
		f = s->before + s->after - 2.0f * s->best;      // the top of the parabola through the three
		s->frac = f < 0 ? 0.5f * (s->before - s->after) / f : 0;
		s->best = 0;
		s->a = s->b_a;
		s->m = s->b_m;
		gC4fm.dev = s->a;
		gC4fm.off = s->m;
		s->err = 0;
		s->len = 9999;
		s->nb = 48;                                   // the sync's own bits are not looked at again
		s->i = 24;
		s->sym_at = s->b_at + SPS;
	}
}

void C4FM_Poll(void)
{
	if (!s)
		return;
	while (s->out != s->in) {
		if (s->in - s->out > RING) {
			gC4fm.lost += s->in - s->out - RING / 2u;
			s->out = s->in - RING / 2u;
			s->on = false;
		}
		sample(s->ring[s->out++ & (RING - 1u)]);
	}
}

#ifdef __clang__
#pragma clang attribute pop
#endif

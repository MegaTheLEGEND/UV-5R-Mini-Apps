// SPDX-License-Identifier: GPL-3.0-or-later
#include "frame.h"

static uint16_t s_nac = 0x293u;
static uint8_t  s_lc[18], s_es[18];
#define NAC s_nac

// Reed-Solomon over GF(64) (x^6 + x + 1), the parity of TIA-102.BAAA's link control (24,12) and encryption sync (24,16):
// six-bit words of info[], then 24 - k parity words, roots a^1 .. a^(24-k)
static uint8_t gmul(uint8_t a, uint8_t b)
{
	uint8_t r = 0;

	while (b) {
		if (b & 1u)
			r ^= a;
		b >>= 1;
		a = (uint8_t)(a << 1);
		if (a & 64u)
			a ^= 0x43u;
	}
	return r;
}

static void rs_fill(uint8_t info[18], unsigned k)
{
	const unsigned n = 24u - k;
	uint8_t g[13] = { 1 }, par[12] = { 0 }, root = 1;

	for (unsigned i = 0; i < n; i++) {
		root = gmul(root, 2);
		for (unsigned j = i + 1u; j; j--)
			g[j] = (uint8_t)(g[j] ^ gmul(g[j - 1u], root));
	}
	for (unsigned w = 0; w < k; w++) {
		unsigned v = 0;

		for (unsigned b = w * 6u; b < w * 6u + 6u; b++)
			v = v << 1 | (info[b / 8u] >> (7u - b % 8u) & 1u);
		v ^= par[0];
		for (unsigned j = 0; j < n; j++)
			par[j] = (uint8_t)((j + 1u < n ? par[j + 1u] : 0u) ^ gmul(g[j + 1u], (uint8_t)v));
	}
	for (unsigned w = 0; w < n; w++)
		for (unsigned b = 0; b < 6u; b++) {
			const unsigned at = (k + w) * 6u + b;

			if (par[w] >> (5u - b) & 1u)
				info[at / 8u] |= (uint8_t)(0x80u >> at % 8u);
		}
}

void p25_call(uint16_t nac, const uint8_t lc[9])
{
	s_nac = (uint16_t)(nac & 0xFFFu);
	for (unsigned i = 0; i < 18u; i++) {
		s_lc[i] = i < 9u ? lc[i] : 0u;
		s_es[i] = i == 9u ? 0x80u : 0u;      // not encrypted
	}
	rs_fill(s_lc, 12);
	rs_fill(s_es, 16);
}

static const uint16_t GOLAY[12] = { 0x63a, 0x31d, 0x7b4, 0x3da, 0x1ed, 0x6cc, 0x366, 0x1b3, 0x6e3, 0x54b, 0x49f, 0x475 };
static const uint16_t HAM[4] = { 0x7f08, 0x78e4, 0x66d2, 0x55b1 };
static const uint16_t HAM10[6] = { 14, 13, 11, 7, 3, 12 };
static const uint8_t LEN[8] = { 23, 23, 23, 23, 15, 15, 15, 7 };
// where each code word lies in the 72 dibits of a voice frame: {word, first dibit, bits, starting on the high bit}
static const uint8_t RUN[][4] = { {0,0,23,1}, {1,69,1,0}, {1,0,22,0}, {2,66,2,0}, {2,1,21,1}, {3,64,3,0}, {3,1,20,0},
	{4,61,4,0}, {4,2,11,1}, {5,35,13,0}, {5,2,2,0}, {6,8,15,0}, {7,53,7,1} };

static uint32_t golay(uint32_t d)
{
	uint32_t e = 0;
	for (unsigned i = 0; i < 12; i++)
		if (d >> (11 - i) & 1u)
			e ^= GOLAY[i];
	return d * 2048u + e;
}

static uint32_t hamming(uint32_t d)
{
	for (uint32_t p = 0; p < 16; p++) {
		const uint32_t b = d << 4 | p;
		unsigned g = 0;
		for (; g < 4; g++) {
			uint32_t v = b & HAM[g], n = 0;
			for (; v; v &= v - 1u)
				n ^= 1u;
			if (n)
				break;
		}
		if (g == 4)
			return b;
	}
	return 0;
}

// eight code words -> 144 bits (one a byte)
void voice_bits(const uint16_t *u, uint8_t *out)
{
	uint32_t w[8], pr = 16u * u[0];
	unsigned n = 0, last = 0;

	for (unsigned i = 0; i < 4; i++)
		w[i] = golay(u[i] & 0xFFFu);
	for (unsigned i = 4; i < 7; i++)
		w[i] = hamming(u[i] & 0x7FFu);
	w[7] = u[7] & 127u;
	for (unsigned i = 1; i < 7; i++)
		for (int j = LEN[i] - 1; j >= 0; j--) {
			pr = (173u * pr + 13849u) & 0xFFFFu;
			w[i] ^= (pr >> 15) << j;
		}
	gen_pump();
	for (unsigned r = 0; r < sizeof RUN / sizeof RUN[0]; r++) {
		const unsigned x = RUN[r][0];
		unsigned at = RUN[r][1], hi = RUN[r][3];

		if (x != last)
			n = 0, last = x;
		for (unsigned i = 0; i < RUN[r][2]; i++, n++, at += 3, hi ^= 1u) {
			out[at * 2u + (hi ? 0u : 1u)] = (uint8_t)(w[x] >> (LEN[x] - 1u - n) & 1u);
			gen_pump();
		}
	}
}

// writes dibits as symbols, putting a status symbol after every 35
typedef struct { uint8_t *out; uint32_t at; } Sym_t;

static void raw(Sym_t *s, unsigned dibit)
{
	static const uint8_t MAP[4] = { 2, 3, 1, 0 };
	if (!(s->at & 3u))
		s->out[s->at / 4u] = 0;
	s->out[s->at / 4u] |= (uint8_t)(MAP[dibit] << 2u * (s->at & 3u));
	s->at++;
}

static void dib(Sym_t *s, unsigned d)
{
	gen_pump();
	if (s->at % 36u == 35u)
		raw(s, 2);
	raw(s, d);
}

static void head(Sym_t *s, uint32_t duid)
{
	const uint64_t v = (uint64_t)(NAC << 4 | duid);
	uint64_t r = v << 47, n;

	for (unsigned i = 62; i > 46; i--) {
		if (r >> i & 1u)
			r ^= 06331141367235453ull << (i - 47);
		gen_pump();
	}
	n = (v << 47 | r) << 1;
	for (int i = 46; i >= 0; i -= 2)
		dib(s, (unsigned)(0x5575F5FF77FFull >> i) & 3u);
	for (int i = 62; i >= 0; i -= 2)
		dib(s, (unsigned)(n >> i) & 3u);
}

static unsigned tail(Sym_t *s)
{
	while (s->at % 36u != 35u)
		raw(s, 0);
	raw(s, 2);
	return s->at / 4u;
}

void p25_unit(uint32_t n, uint16_t u[9][8], uint8_t *work, uint8_t *out)
{
	static const uint16_t LDG[6] = { 400, 584, 768, 952, 1136, 1320 };
	static const uint16_t VC[9] = { 112, 256, 440, 624, 808, 992, 1176, 1360, 1536 };
	const unsigned odd = n & 1u;
	const uint8_t *info = odd ? s_es : s_lc;
	Sym_t s = { out, 0 };

	for (unsigned i = 0; i < UNIT_BITS; i++) {
		work[i] = 0;
		gen_pump();
	}
	for (unsigned g = 0; g < 6; g++) {
		unsigned k = LDG[g] - 112u;
		for (unsigned h = g * 4; h < g * 4 + 4; h++) {
			uint32_t six = 0, x;
			for (unsigned b = h * 6; b < h * 6 + 6; b++)
				six = six << 1 | (info[b / 8u] >> (7u - b % 8u) & 1u);
			x = six << 4;
			for (unsigned i = 0; i < 6; i++)
				if (six >> (5 - i) & 1u)
					x ^= HAM10[i];
			for (int b = 9; b >= 0; b--)
				work[k++] = (uint8_t)(x >> b & 1u);
			gen_pump();
		}
	}
	for (unsigned i = 0; i < 9; i++)
		voice_bits(u[i], work + VC[i] - 112u);
	head(&s, odd ? 10u : 5u);
	for (unsigned i = 0; i < UNIT_BITS; i += 2)
		dib(&s, (unsigned)(work[i] * 2 + work[i + 1]));
	(void)tail(&s);
}

unsigned p25_end(uint8_t *out)
{
	Sym_t s = { out, 0 };
	head(&s, 3);
	return tail(&s);
}

// ---- the IMBE bit table, shared by the decoder and the encoder ----
// See alloc.h. SPDX-License-Identifier: GPL-3.0-or-later
#include "alloc.h"
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)

const uint16_t bit_allocation_tbl[] = {43417,39303,39304,35190,20480,34951,31094,21504,34679,30838,21552,30582,26486,21555,30310,26485,17460,12288,30310,22133,17459,13056,26213,22117,17459,13088,26197,21845,17475,12850,25941,21829,21555,13090,8192,25940,17733,17459,13091,8448,25940,17733,17459,8993,12816,21844,17477,17459,8754,4897,21828,17476,17458,12835,8482,4096,21572,17460,17219,8994,8722,8448,21572,17459,17203,12850,4641,8720,21572,13363,17203,12850,4641,8465,21571,13363,17203,8754,4641,4641,4096,21571,13362,17187,8754,8482,4386,4352,17475,13362,17187,8739,8466,8466,4368,17475,13106,17186,12834,12817,8465,8465,17475,13106,9010,8994,4897,4625,4625,4096,17459,13106,9010,8994,4641,4625,4625,4352,17459,13106,9010,8994,4641,4625,4385,4352,17203,13106,9010,8993,4641,4385,4370,4369,17203,13090,8994,8994,4386,4370,4369,8465,0,17203,13090,8994,8754,4370,8465,8465,529,4096,17203,13090,8498,8723,8465,8721,4625,4129,4352,17203,8994,8498,8739,8465,8465,4625,4129,4368,17203,8994,8498,8723,8465,8465,4625,4354,4369,0,17203,8994,8498,8723,8465,8721,4129,4368,8465,0,17203,8994,8498,8467,8465,4641,4354,4369,529,4096,17202,8994,4402,8721,12817,4386,4368,8465,4129,4352,17202,8994,8467,8737,4641,4370,8465,529,4098,4368,0,17202,8994,8467,8737,4641,4370,4369,529,4098,4369,0,17202,8994,4371,8737,4641,4370,4369,529,4352,8465,4096,17202,8994,4371,8721,4641,4370,8465,33,4368,529,4352,13106,8994,4371,8721,4641,4369,8721,4098,4369,33,4368,0,13106,8994,4371,8721,4386,4369,4641,4352,8465,4098,4368,0,13106,8994,4369,12833,4370,8465,4386,4368,529,4096,8465,0,13106,8994,4369,12833,4370,8465,4130,4368,529,4096,8465,4096,13106,8994,4369,12833,4370,8465,4130,4368,529,4352,529,4096,0,13106,8994,4369,12817,4370,8465,4130,4368,33,4368,33,4368,0,13090,8993,4369,12833,4370,8465,4354,8465,2,4369,2,4369,0,13090,8993,4369,12833,4369,8721,4368,8721,4096,8465,4096,8465,0,13090,8994,4369,802,4369,545,4369,545,4352,529,4352,529,4096,0,13090,8994,4369,802,4369,545,4369,545,4352,529,4096,529,4352,0,13090,8994,4369,802,4369,545,4369,545,4352,529,4352,33,4352,0};
static const uint16_t OFFS[12] = {2,14,30,50,74,102,134,170,210,254,302,354};

void alloc_of(int L, uint8_t al[56])
{
	const unsigned i = (unsigned)(L - 10), at = L == 9 ? 0u : OFFS[i >> 2] + (3u + (i >> 2)) * (i & 3u);

	for (int k = 0; k < L - 1; k++)
		al[k] = bit_allocation_tbl[at + (unsigned)k / 4u] >> (12u - 4u * ((unsigned)k & 3u)) & 15u;
}
#pragma clang attribute pop

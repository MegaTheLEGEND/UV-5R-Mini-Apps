// NXDN48 and NXDN96 sent (conventional). NXDN48: a preamble, then a frame each 80 ms with four AMBE+2 voice frames; who
// calls whom is spread over four frames (SACCH). NXDN96: frames of 40 ms, by turns one with the four voice frames and one
// with two FACCH1s, between a header (VCALL) and a release (TX_REL). NXDN TS 1-B, 4.1. SPDX-License-Identifier: GPL-3.0-or-later
#include "txmode.h"
#include "ambeq.h"
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)

// the receiver's tables, used both ways: the scrambler (nxdnrx.c) and where the voice's bits go (amend.c)
extern const uint8_t SCRAMBLER[48], W[36], X[36], Y[36], Z[36];

uint32_t imbe_t[5];                                  // imbe.cpp's own timing
unsigned imbe_stage;

typedef struct {
	uint8_t  bits[48];                               // the frame's 384 bits
	uint8_t  l3[9];
	uint8_t  ran;
	uint32_t n;
	char     d[4][49];
} Tx_t;
static Tx_t *t;

unsigned TXM_Size(void) { return ((sizeof(Tx_t) + 7u) & ~7u) + AMBEQ_Size(); }

void TXM_Begin(void *room, const Call_t *c)
{
	t = room;
	for (unsigned i = 0; i < sizeof *t; i++)
		((uint8_t *)room)[i] = 0;
	t->l3[0] = 0x01;
	t->l3[2] = 0x20;
	t->l3[3] = (uint8_t)(c->id >> 8);
	t->l3[4] = (uint8_t)c->id;
	t->l3[5] = (uint8_t)(c->dst >> 8);
	t->l3[6] = (uint8_t)c->dst;
	t->ran = (uint8_t)(c->code & 63u);
	AMBEQ_Init((uint8_t *)room + ((sizeof(Tx_t) + 7u) & ~7u));
}

static void put(unsigned at, uint32_t v, unsigned n)    // the highest of v's n bits first
{
	while (n--) {
		if (v >> n & 1u)
			t->bits[at >> 3] |= (uint8_t)(0x80u >> (at & 7u));
		at++;
	}
}

// Both channels are coded the same way: a CRC (all ones to start), zeros, the K=5 code as M17's, every so many bits one
// left out, and interleaved rows x cols. n information bits in d, which has room for the rest (len bits in all).
static void coded(unsigned at, uint8_t *d, unsigned n, unsigned len, unsigned cbits, unsigned poly,
                  unsigned every, unsigned skip, unsigned rows, unsigned cols)
{
	unsigned crc = (1u << cbits) - 1u, s = 0, k = 0;

	for (unsigned i = 0; i < n; i++) {
		const unsigned top = crc >> (cbits - 1u) & 1u;
		crc = (crc << 1) & ((1u << cbits) - 1u);
		if (d[i] ^ top)
			crc ^= poly;
	}
	for (unsigned i = n; i < len; i++)
		d[i] = (uint8_t)(i < n + cbits ? crc >> (n + cbits - 1u - i) & 1u : 0u);
	for (unsigned i = 0, j = 0; i < len; i++) {
		const unsigned x = d[i], a = (x ^ s >> 2 ^ s >> 3) & 1u, b = (x ^ s ^ s >> 1 ^ s >> 3) & 1u;
		s = (s << 1 | x) & 15u;
		for (unsigned h = 0; h < 2u; h++, j++)
			if (j % every != skip) {
				put(at + (k % rows) * cols + k / rows, h ? b : a, 1);
				k++;
			}
	}
}

static void bits(uint8_t *d, const uint8_t *msg, unsigned from, unsigned n)   // n bits of msg from bit from, one a byte
{
	for (unsigned i = from; i < from + n; i++)
		*d++ = (uint8_t)(msg[i >> 3] >> (7u - (i & 7u)) & 1u);
}

static void sacch_put(unsigned at, unsigned sr, const uint8_t *msg, unsigned from)   // 18 bits of msg from bit from
{
	uint8_t d[36];
	const uint8_t head = (uint8_t)(sr << 6 | t->ran);

	bits(d, &head, 0, 8);
	bits(d + 8, msg, from, 18);
	coded(at, d, 26, 36, 6, 0x27u, 6, 5, 12, 5);
}

static void sacch(unsigned at)                       // the superframe: a quarter of the call each frame
{
	const unsigned part = t->n % 4u;

	sacch_put(at, 3u - part, t->l3, 18u * part);
}

static uint32_t golay(uint32_t d)
{
	uint32_t r = d << 11;

	for (int k = 22; k >= 11; k--)
		if (r >> k & 1u)
			r ^= 0xC75u << (k - 11);
	const uint32_t w = d << 11 | r;
	uint32_t p = 0;
	for (uint32_t x = w; x; x &= x - 1u)
		p ^= 1u;
	return w * 2u + p;
}

static uint32_t num(const char *d, unsigned n)
{
	uint32_t v = 0;

	while (n--)
		v = v << 1 | (uint32_t)*d++;
	return v;
}

static void voice(unsigned at, const char *d)        // 49 bits -> the 72 sent
{
	const uint32_t a = num(d, 12);
	uint32_t c[4], mix = 0, p = 16u * a;

	for (unsigned i = 0; i < 23u; i++) {
		p = (173u * p + 13849u) & 65535u;
		mix = mix << 1 | p >> 15;
	}
	c[0] = golay(a);
	c[1] = golay(num(d + 12, 12)) >> 1 ^ mix;
	c[2] = num(d + 24, 11);
	c[3] = num(d + 35, 14);
	for (unsigned i = 0; i < 36u; i++) {
		put(at + 2u * i, c[W[i]] >> X[i] & 1u, 1);
		put(at + 2u * i + 1u, c[Y[i]] >> Z[i] & 1u, 1);
	}
}

static void frame_begin(uint8_t lich)
{
	for (unsigned i = 0; i < 48u; i++)
		t->bits[i] = 0;
	put(0, 0xCDF59u, 20);                            // the sync word
	for (unsigned i = 0; i < 8u; i++)                // LICH, each of its bits followed by a 1
		put(20u + 2u * i, (lich >> (7u - i) & 1u) << 1 | 1u, 2);
}

static unsigned frame_end(uint8_t *out)              // scrambled, as levels
{
	static const uint8_t LEVEL[4] = { 2, 3, 1, 0 };  // by dibit: +1 +3 -1 -3

	for (unsigned i = 0; i < 48u; i++) {
		const unsigned b = t->bits[i] ^ SCRAMBLER[i];
		out[i] = (uint8_t)(LEVEL[b >> 6] | LEVEL[b >> 4 & 3u] << 2 | LEVEL[b >> 2 & 3u] << 4 | LEVEL[b & 3u] << 6);
	}
	t->n++;
	return 48;
}

// the frame of t->d, its levels into out (48 bytes)
unsigned NXDN_Make(uint8_t *out)
{
	frame_begin(0xAE);                               // conventional, superframe, voice in both halves
	sacch(36);
	for (unsigned v = 0; v < 4u; v++)
		voice(96u + 72u * v, t->d[v]);
	return frame_end(out);
}

#if TXM_BAUD == 4800u                                // NXDN96
// A layer 3 message of 80 bits as a FACCH1 (NXDN TS 1-B 4.5)
static void facch1(unsigned at, const uint8_t *msg)
{
	uint8_t d[96];

	bits(d, msg, 0, 80);
	coded(at, d, 80, 96, 12, 0x80Fu, 4, 1, 16, 9);
}

static void message(uint8_t *m, uint8_t type)        // VCALL (0x01) or TX_REL (0x08), of this call
{
	for (unsigned i = 0; i < 10u; i++)
		m[i] = i < sizeof t->l3 ? t->l3[i] : 0;
	m[0] = type;
}

static unsigned facch_frame(uint8_t *out, uint8_t lich, uint8_t type)
{
	static const uint8_t IDLE[3] = { 0x10, 0, 0 };
	uint8_t m[10];

	message(m, type);
	frame_begin(lich);
	if (lich == 0x83)                                // a header or release: its SACCH alone, idle
		sacch_put(36, 0, IDLE, 0);
	else
		sacch(36);
	facch1(96, m);
	facch1(240, m);
	return frame_end(out);
}
#endif

char (*NXDN_Bits(void))[49] { return t->d; }         // for the PC test

unsigned TXM_Start(uint8_t *out)
{
	for (unsigned i = 0; i < 24u; i++)
		out[i] = 0x33;                               // +3 -3 +3 -3
#if TXM_BAUD == 4800u
	facch_frame(out + 24, 0x83, 0x01);               // the header
	t->n = 0;                                        // the superframe starts with the voice
	return 72;
#else
	return 24;
#endif
}

unsigned TXM_Frame(const int16_t *pcm, uint8_t *out)
{
	for (unsigned v = 0; v < 4u; v++)
		AMBEQ_Frame((int16_t *)pcm + 160u * v, t->d[v]);
#if TXM_BAUD == 4800u
	NXDN_Make(out);
	return 48u + facch_frame(out + 48, 0xA2, 0x01);
#else
	return NXDN_Make(out);
#endif
}

unsigned TXM_End(uint8_t *out)
{
#if TXM_BAUD == 4800u
	return facch_frame(out, 0x83, 0x08);
#else
	(void)out;
	return 0;
#endif
}
#pragma clang attribute pop

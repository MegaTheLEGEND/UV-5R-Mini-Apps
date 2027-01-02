// dPMR (ETSI TS 102 658, FDMA) sent: a preamble, then 160 ms frames of a sync word, control channel, four voice frames,
// the color code, control channel, four voice frames; then the end sync word. Each call here makes one half of a frame.
// The layout the receiver (dpmrrx.c) reads. SPDX-License-Identifier: GPL-3.0-or-later
#include "txmode.h"
#include "ambeq.h"
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)

uint32_t imbe_t[5];                                  // imbe.cpp's own timing
unsigned imbe_stage;

typedef struct {
	uint16_t part[4];                                // the called and the calling address, 12 bits at a time
	uint8_t  colour;
	uint32_t n;                                      // halves made
	char     d[4][49];
} Tx_t;
static Tx_t *t;
static uint8_t *s_out;
static unsigned s_at;

unsigned TXM_Size(void) { return ((sizeof(Tx_t) + 7u) & ~7u) + AMBEQ_Size(); }

static uint32_t address(uint32_t id)                 // seven decimal digits, each by the standard's own weight
{
	static const uint32_t OF[7] = { 1u, 11u, 121u, 1331u, 14641u, 146410u, 1464100u };
	uint32_t a = 0;

	for (unsigned i = 0; i < 7u; i++, id /= 10u)
		a += id % 10u * OF[i];
	return a;
}

void TXM_Begin(void *room, const Call_t *c)
{
	const uint32_t to = address(c->dst), from = address(c->id);

	t = room;
	for (unsigned i = 0; i < sizeof *t; i++)
		((uint8_t *)room)[i] = 0;
	t->part[0] = (uint16_t)(to >> 12);
	t->part[1] = (uint16_t)(to & 4095u);
	t->part[2] = (uint16_t)(from >> 12);
	t->part[3] = (uint16_t)(from & 4095u);
	t->colour = (uint8_t)(c->code & 63u);
	AMBEQ_Init((uint8_t *)room + ((sizeof(Tx_t) + 7u) & ~7u));
}

static void symbol(unsigned level)                   // 0..3 for -3 -1 +1 +3
{
	s_out[s_at >> 2] |= (uint8_t)(level << (2u * (s_at & 3u)));
	s_at++;
}
static void dibit(unsigned d)                        // by the bits: 00 +1, 01 +3, 10 -1, 11 -3
{
	static const uint8_t LEVEL[4] = { 2, 3, 1, 0 };
	symbol(LEVEL[d]);
}
static void word(uint32_t v, unsigned n)             // n bits, the highest first
{
	while (n) {
		n -= 2u;
		dibit(v >> n & 3u);
	}
}

static void control(unsigned fn)                     // 72 bits: 41 of message and a CRC-7, Hamming (12,8), interleaved, mixed
{
	static const uint8_t G[8] = { 0xE, 0x7, 0xA, 0x5, 0xB, 0xC, 0x6, 0x3 };
	uint8_t b[48], w[72];
	unsigned n = 0, c = 0, r = 0x1FF;

	for (int i = 1; i >= 0; i--)
		b[n++] = (uint8_t)(fn >> i & 1u);
	for (int i = 11; i >= 0; i--)
		b[n++] = (uint8_t)(t->part[fn] >> i & 1u);
	while (n < 41u)
		b[n++] = 0;                                  // voice, to all, version 0
	for (unsigned i = 0; i < 41u; i++)
		c = (c << 1 & 0x7Fu) ^ ((c >> 6 ^ b[i]) & 1u ? 9u : 0u);
	for (int i = 6; i >= 0; i--)
		b[n++] = (uint8_t)(c >> i & 1u);
	for (unsigned i = 0; i < 6u; i++) {
		unsigned p = 0;
		for (unsigned k = 0; k < 8u; k++) {
			w[12u * i + k] = b[8u * i + k];
			if (b[8u * i + k])
				p ^= G[k];
		}
		for (unsigned k = 0; k < 4u; k++)
			w[12u * i + 8u + k] = (uint8_t)(p >> (3u - k) & 1u);
	}
	for (unsigned k = 0; k < 72u; k += 2u) {
		unsigned d = 0;
		for (unsigned j = 0; j < 2u; j++) {
			d = d << 1 | (unsigned)(w[(k + j) % 6u * 12u + (k + j) / 6u] ^ (r & 1u));
			r = r >> 1 | ((r >> 4 ^ r) & 1u) << 8;
		}
		dibit(d);
	}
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

// the header's 72 bits of who calls whom and a CRC-8, as ten Hamming (12,8) words, interleaved and mixed: 60 symbols
static void header_info(uint32_t to, uint32_t from)
{
	static const uint8_t G[8] = { 0xE, 0x7, 0xA, 0x5, 0xB, 0xC, 0x6, 0x3 };
	uint8_t b[10] = { 0 }, w[120];
	unsigned c = 0, r = 0x1FF;

	// 4 bits of header type (0: a call starts), the called and the calling address, then zeros: voice, to all, as the
	// control channel says
	b[0] = (uint8_t)(to >> 20 & 15u);
	b[1] = (uint8_t)(to >> 12);
	b[2] = (uint8_t)(to >> 4);
	b[3] = (uint8_t)(to << 4 | (from >> 20 & 15u));
	b[4] = (uint8_t)(from >> 12);
	b[5] = (uint8_t)(from >> 4);
	b[6] = (uint8_t)(from << 4);
	for (unsigned i = 0; i < 72u; i++)
		c = (c << 1 & 0xFFu) ^ ((c >> 7 ^ b[i >> 3] >> (7u - (i & 7u))) & 1u ? 7u : 0u);
	b[9] = (uint8_t)c;
	for (unsigned i = 0; i < 10u; i++) {
		unsigned p = 0;
		for (unsigned k = 0; k < 8u; k++) {
			w[12u * i + k] = (uint8_t)(b[i] >> (7u - k) & 1u);
			if (w[12u * i + k])
				p ^= G[k];
		}
		for (unsigned k = 0; k < 4u; k++)
			w[12u * i + 8u + k] = (uint8_t)(p >> (3u - k) & 1u);
	}
	for (unsigned k = 0; k < 120u; k += 2u) {
		unsigned d = 0;
		for (unsigned j = 0; j < 2u; j++) {
			d = d << 1 | (unsigned)(w[(k + j) % 10u * 12u + (k + j) / 10u] ^ (r & 1u));
			r = r >> 1 | ((r >> 4 ^ r) & 1u) << 8;
		}
		dibit(d);
	}
}

// the color code: 12 outer symbols
static void colour_word(void)
{
	static const uint16_t ADD[6] = { 0x070, 0x091, 0x123, 0x236, 0x41C, 0x838 };
	unsigned w = 0x135;

	for (unsigned k = 0; k < 6u; k++)
		if (t->colour >> k & 1u)
			w ^= ADD[k];
	for (unsigned k = 0; k < 12u; k++)
		symbol(w >> (11u - k) & 1u ? 0u : 3u);
}

static void voice(const char *d)                     // 49 bits -> the 36 symbols sent (AMBE+2, as NXDN's and DMR's)
{
	static const uint8_t AX[36] = { 23,10,22,9,21,8,20,7,19,6,18,5,17,4,16,3,15,2,14,1,13,0,12,10,11,9,10,8,9,7,8,6,7,5,6,4 };
	static const uint8_t AZ[36] = { 5,3,4,2,3,1,2,0,1,13,0,12,22,11,21,10,20,9,19,8,18,7,17,6,16,5,15,4,14,3,13,2,12,1,11,0 };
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
		const unsigned w = i < 22u ? (i & 1u ? 1u : 0u) : (i & 1u ? 2u : 0u);
		const unsigned y = i < 8u ? (i & 1u ? 2u : 0u) : i < 12u ? (i & 1u ? 3u : 0u) : (i & 1u ? 3u : 1u);
		dibit((c[w] >> AX[i] & 1u) << 1 | (c[y] >> AZ[i] & 1u));
	}
}

// half a frame of t->d into out (48 bytes, 192 symbols)
unsigned DPMR_Make(uint8_t *out)
{
	const unsigned half = t->n & 1u, fn = t->n & 3u;

	for (unsigned i = 0; i < 48u; i++)
		out[i] = 0;
	s_out = out;
	s_at = 0;
	if (!half) {
		word(0x5FF77Du, 24);                         // the sync word
	} else
		colour_word();
	control(fn);
	for (unsigned v = 0; v < 4u; v++)
		voice(t->d[v]);
	t->n++;
	return 48;
}

char (*DPMR_Bits(void))[49] { return t->d; }         // for the PC test

unsigned TXM_Start(uint8_t *out)
{
	for (unsigned i = 0; i < 18u; i++)
		out[i] = 0x0F;                               // +3 +3 -3 -3
	// the header frame: its sync word, who calls whom, the color code, who calls whom again
	const uint32_t to = (uint32_t)t->part[0] << 12 | t->part[1], from = (uint32_t)t->part[2] << 12 | t->part[3];

	for (unsigned i = 18u; i < 57u; i++)
		out[i] = 0;
	s_out = out + 18;
	s_at = 0;
	word(0x57FF5Fu, 24);
	word(0x75D577u, 24);
	header_info(to, from);
	colour_word();
	header_info(to, from);
	return 57;
}

unsigned TXM_Frame(const int16_t *pcm, uint8_t *out)
{
	for (unsigned v = 0; v < 4u; v++)
		AMBEQ_Frame((int16_t *)pcm + 160u * v, t->d[v]);
	return DPMR_Make(out);
}

unsigned TXM_End(uint8_t *out)
{
	unsigned n = 0;

	if (t->n & 1u)
		n = DPMR_Make(out);                          // the frame is ended: its second half, the last voice again
	for (unsigned i = 0; i < 12u; i++)
		out[n + i] = 0;
	s_out = out + n;
	s_at = 0;
	word(0x7DDFF5u, 24);
	for (unsigned i = 0; i < 36u; i++)
		symbol((i >> 1) & 1u ? 0u : 3u);
	return n + 12u;
}
#pragma clang attribute pop

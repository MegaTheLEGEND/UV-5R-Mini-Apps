// YSF (Yaesu System Fusion) sent, voice narrow (DN, AMBE+2): a header, a frame each 100 ms (five voice frames, each
// with a piece of the names beside it), a terminator. The layout the receiver (ysfrx.c) reads. SPDX-License-Identifier: GPL-3.0-or-later
#include "txmode.h"
#include "ambeq.h"
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)

uint32_t imbe_t[5];                                  // imbe.cpp's own timing
unsigned imbe_stage;

typedef struct {
	char     to[10], from[10];
	uint32_t n;
	uint8_t  bit[384], out[384];                     // bits worked on, one a byte
	char     d[5][49];
} Tx_t;
static Tx_t *t;
static uint8_t *s_to;
static unsigned s_at;

unsigned TXM_Size(void) { return ((sizeof(Tx_t) + 7u) & ~7u) + AMBEQ_Size(); }

static void name(char *o, const char *s)            // ten characters, capitals, spaces behind
{
	unsigned i = 0;

	for (; i < 10u && s[i]; i++)
		o[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 32) : s[i];
	for (; i < 10u; i++)
		o[i] = ' ';
}

void TXM_Begin(void *room, const Call_t *c)
{
	t = room;
	for (unsigned i = 0; i < sizeof *t; i++)
		((uint8_t *)room)[i] = 0;
	name(t->to, c->to);
	name(t->from, c->from);
	AMBEQ_Init((char *)room + ((sizeof(Tx_t) + 7u) & ~7u));
}

static void symbol(unsigned level)                   // 0..3 for -3 -1 +1 +3
{
	s_to[s_at >> 2] |= (uint8_t)(level << (2u * (s_at & 3u)));
	s_at++;
}
static void dibit(const uint8_t *b)                  // 00 +1, 01 +3, 10 -1, 11 -3
{
	static const uint8_t LEVEL[4] = { 2, 3, 1, 0 };
	symbol(LEVEL[b[0] << 1 | b[1]]);
}

static void sync_word(void)
{
	static const int8_t S[20] = { -3, 3, 3, 1, 3, -3, 1, 3, -3, 1, -1, 3, 3, -1, 1, -3, 3, 1, -3, 3 };
	for (unsigned i = 0; i < 20u; i++)
		symbol((unsigned)(S[i] + 3) >> 1);
}

// K=5 as M17's over bit[0..n) and four zeros: 2n + 8 bits into out
static void conv(unsigned n)
{
	unsigned s = 0;

	for (unsigned k = 0; k < n + 4u; k++) {
		const unsigned x = k < n ? t->bit[k] : 0u;
		t->out[2u * k] = (uint8_t)((x ^ s >> 2 ^ s >> 3) & 1u);
		t->out[2u * k + 1u] = (uint8_t)((x ^ s ^ s >> 1 ^ s >> 3) & 1u);
		s = (s << 1 | x) & 15u;
	}
}

static void crc(unsigned n)                          // CCITT over bit[0..n), inverted, its 16 bits behind
{
	uint32_t c = 0;

	for (unsigned i = 0; i < n + 16u; i++) {
		c = c << 1 | (i < n ? t->bit[i] : 0u);
		if (c & 0x10000u)
			c ^= 0x11021u;
	}
	c ^= 0xFFFFu;
	for (unsigned i = 0; i < 16u; i++)
		t->bit[n + i] = (uint8_t)(c >> (15u - i) & 1u);
}

// part `part` (of 36 symbols; all: 100) of a block laced over w columns: symbol o is out's pair (o / 20) + (o % 20) * w
static void laced(unsigned from, unsigned count, unsigned w)
{
	for (unsigned o = from; o < from + count; o++)
		dibit(t->out + 2u * (o / 20u + o % 20u * w));
}

// 20 bytes scrambled, checked, coded: the block of 180 symbols in out
static void block(const char *a, const char *b)
{
	unsigned r = 0x1C9;

	for (unsigned i = 0; i < 160u; i++) {
		const char c = i < 80u ? a[i / 8u] : b[(i - 80u) / 8u];
		t->bit[i] = (uint8_t)((c >> (7u - (i & 7u)) & 1u) ^ (r & 1u));
		r = r >> 1 | ((r >> 4 ^ r) & 1u) << 8;
	}
	crc(160);
	conv(176);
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

static void fich(unsigned fi, unsigned fn)           // kind of frame and its number; voice narrow, seven a round
{
	const uint32_t head = fi << 30 | 1u << 28 | fn << 19 | 6u << 16 | 2u << 8;
	unsigned at = 0;
	uint8_t b[48];

	for (unsigned i = 0; i < 32u; i++)
		t->bit[i] = (uint8_t)(head >> (31u - i) & 1u);
	crc(32);
	for (unsigned i = 0; i < 48u; i++)
		b[i] = t->bit[i];
	for (unsigned w = 0; w < 4u; w++) {
		uint32_t d = 0;
		for (unsigned i = 0; i < 12u; i++)
			d = d << 1 | b[12u * w + i];
		const uint32_t g = golay(d);
		for (unsigned i = 0; i < 24u; i++)
			t->bit[at++] = (uint8_t)(g >> (23u - i) & 1u);
	}
	conv(96);
	laced(0, 100, 5);
}

static void names(void)                              // who and to whom, over which repeater (not said): two blocks in turn
{
	static const char none[10] = { ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' };

	for (unsigned i = 0; i < 5u; i++) {
		block(t->to, t->from);
		laced(36u * i, 36, 9);
		block(none, none);
		laced(36u * i, 36, 9);
	}
}

static unsigned begin(uint8_t *out)
{
	for (unsigned i = 0; i < 120u; i++)
		out[i] = 0;
	s_to = out;
	s_at = 0;
	sync_word();
	return 120;
}

// a voice frame's 49 bits -> 52 symbols: the first 27 three times over, mixed and interleaved
static void voice(const char *d)
{
	unsigned r = 0x1C9;

	for (unsigned i = 0; i < 27u; i++)
		t->bit[3u * i] = t->bit[3u * i + 1u] = t->bit[3u * i + 2u] = (uint8_t)d[i];
	for (unsigned i = 27; i < 49u; i++)
		t->bit[54u + i] = (uint8_t)d[i];
	t->bit[103] = 0;
	for (unsigned i = 0; i < 104u; i++) {
		t->bit[i] ^= (uint8_t)(r & 1u);
		r = r >> 1 | ((r >> 4 ^ r) & 1u) << 8;
	}
	for (unsigned k = 0; k < 104u; k++)
		t->out[k] = t->bit[(k & 3u) * 26u + (k >> 2)];
	for (unsigned i = 0; i < 104u; i += 2u)
		dibit(t->out + i);
}

unsigned TXM_Start(uint8_t *out)
{
	begin(out);
	fich(0, 0);
	names();
	return 120;
}

unsigned YSF_Make(uint8_t *out)
{
	static const char none[10] = { ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' };
	static const char down[10] = { ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ', ' ' };
	const unsigned fn = t->n % 7u;
	const char *n = fn == 0u ? t->to : fn == 1u ? t->from : fn < 4u ? down : none;

	begin(out);
	fich(1, fn);
	for (unsigned v = 0; v < 5u; v++) {
		// the piece of this frame's name: ten characters scrambled, checked, coded, laced over 5 columns
		unsigned r = 0x1C9;
		for (unsigned i = 0; i < 80u; i++) {
			t->bit[i] = (uint8_t)((n[i / 8u] >> (7u - (i & 7u)) & 1u) ^ (r & 1u));
			r = r >> 1 | ((r >> 4 ^ r) & 1u) << 8;
		}
		crc(80);
		conv(96);
		laced(20u * v, 20, 5);
		voice(t->d[v]);
	}
	t->n++;
	return 120;
}

char (*YSF_Bits(void))[49] { return t->d; }          // for the PC test

unsigned TXM_Frame(const int16_t *pcm, uint8_t *out)
{
	for (unsigned v = 0; v < 5u; v++)
		AMBEQ_Frame((int16_t *)pcm + 160u * v, t->d[v]);
	return YSF_Make(out);
}

unsigned TXM_End(uint8_t *out)
{
	begin(out);
	fich(2, 0);
	names();
	return 120;
}
#pragma clang attribute pop

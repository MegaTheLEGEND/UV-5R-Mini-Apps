// D-STAR (digital voice) sent: the radio header, then a frame each 20 ms of AMBE voice and 24 bits of slow data (a sync
// every 21, between them the header again and a short message). The same bits as the web page's sender made. Two levels,
// a 1 is up. SPDX-License-Identifier: GPL-3.0-or-later
#include "txmode.h"
#include "ambeq.h"
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)

uint32_t imbe_t[5];                                  // imbe.cpp's own timing
unsigned imbe_stage;

typedef struct {
	uint8_t  h[41];                                  // the header, with its check
	uint8_t  msg[20];
	uint32_t n;                                      // voice frames sent
	char     d[49];
	uint8_t  code[84];                               // the header coded: 660 bits
} Tx_t;
static Tx_t *t;
static uint8_t *s_out;
static unsigned s_at;

unsigned TXM_Size(void) { return ((sizeof(Tx_t) + 7u) & ~7u) + AMBEQ_Size(); }

static void text(uint8_t *o, const char *s, unsigned n)   // capitals, spaces behind
{
	unsigned i = 0;

	for (; i < n && s[i]; i++)
		o[i] = (uint8_t)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]);
	for (; i < n; i++)
		o[i] = ' ';
}

// a repeater's callsign in its 8 places: the module letter last ("W1ABC B" is W1ABC and two spaces, then B)
static void repeater(uint8_t *o, const char *s)
{
	unsigned n = 0;

	text(o, s, 8);
	while (n < 8u && s[n])
		n++;
	if (n >= 3u && n < 8u && s[n - 2u] == ' ') {
		const uint8_t module = o[n - 1u];

		for (unsigned i = n - 2u; i < 7u; i++)
			o[i] = ' ';
		o[7] = module;
	}
}

void TXM_Begin(void *room, const Call_t *c)
{
	uint32_t crc = 0xFFFF;

	t = room;
	for (unsigned i = 0; i < sizeof *t; i++)
		((uint8_t *)room)[i] = 0;
	if (c->rpt1[0]) {                                // through a repeater
		t->h[0] = 0x40;
		repeater(t->h + 11, c->rpt1);
		if (c->rpt2[0])
			repeater(t->h + 3, c->rpt2);
		else {                                   // its gateway: the same call, module G
			for (unsigned i = 0; i < 7u; i++)
				t->h[3u + i] = t->h[11u + i];
			t->h[10] = 'G';
		}
	} else {
		text(t->h + 3, "DIRECT", 8);
		text(t->h + 11, "DIRECT", 8);
	}
	text(t->h + 19, c->to, 8);
	text(t->h + 27, c->from, 8);
	text(t->h + 35, "", 4);
	for (unsigned i = 0; i < 39u; i++) {
		crc ^= t->h[i];
		for (unsigned k = 0; k < 8u; k++)
			crc = crc >> 1 ^ (crc & 1u ? 0x8408u : 0u);
	}
	t->h[39] = (uint8_t)~crc;
	t->h[40] = (uint8_t)(~crc >> 8);
	text(t->msg, c->msg, 20);
	AMBEQ_Init((uint8_t *)room + ((sizeof(Tx_t) + 7u) & ~7u));
}

static void put(unsigned bit)                        // a symbol: level 0 or 3
{
	s_out[s_at >> 2] |= (uint8_t)((bit ? 3u : 0u) << (2u * (s_at & 3u)));
	s_at++;
}

static void begin(uint8_t *out, unsigned bytes)
{
	for (unsigned i = 0; i < bytes; i++)
		out[i] = 0;
	s_out = out;
	s_at = 0;
}

static void bits(uint32_t v, unsigned n)             // the highest first
{
	while (n--)
		put(v >> n & 1u);
}

unsigned TXM_Start(uint8_t *out)
{
	unsigned s = 0, k = 0, r = 0x7F;

	begin(out, 189);
	for (unsigned i = 0; i < 81u; i++)
		put(i & 1u);                                 // 0 1 0 ... 0: then the sync
	bits(0x7650u, 15);
	// K=3 over the header's bits (the lowest first) and two zeros; interleaved 24 deep; scrambled
	for (unsigned i = 0; i < 330u; i++) {
		const unsigned x = i < 328u ? t->h[i >> 3] >> (i & 7u) & 1u : 0u;
		const unsigned pair[2] = { (x ^ s ^ s >> 1) & 1u, (x ^ s >> 1) & 1u };

		s = (s << 1 | x) & 3u;
		for (unsigned j = 0; j < 2u; j++) {
			if (pair[j])
				t->code[k >> 3] |= (uint8_t)(1u << (k & 7u));
			k++;
		}
	}
	k = 0;                                           // sent a column at a time: every 24th coded bit
	for (unsigned i = 0; i < 660u; i++) {
		const unsigned x = (r >> 6 ^ r >> 3) & 1u;
		r = (r << 1 | x) & 127u;
		put((t->code[k >> 3] >> (k & 7u) & 1u) ^ x);
		k += 24u;
		k -= k >= 672u ? 671u : k >= 660u ? 647u : 0u;
	}
	return 189;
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

// byte i (0..5) of block `at` of the slow data: the header in fives, its last byte, then the message
static unsigned slow(unsigned at, unsigned i)
{
	if (at < 8u)
		return i ? t->h[5u * at + i - 1u] : 0x55u;
	if (at == 8u)
		return i == 0u ? 0x51u : i == 1u ? t->h[40] : 0x66u;
	if (at >= 10u && at < 14u)
		return i ? t->msg[5u * (at - 10u) + i - 1u] : 0x40u + (at - 10u);
	return 0x66u;
}

static void frame(void)                              // t->d and the slow data: 96 bits
{
	static const uint8_t TO[72] = { 0x0A, 0x16, 0x6B, 0x49, 0x2A, 0x36, 0x0B, 0x17, 0x28, 0x34, 0x09, 0x15, 0x6A, 0x48, 0x29, 0x35, 0x68, 0x46,
		0x27, 0x33, 0x08, 0x14, 0x69, 0x47, 0x06, 0x12, 0x67, 0x45, 0x26, 0x32, 0x07, 0x13, 0x24, 0x30, 0x05, 0x11, 0x66, 0x44, 0x25, 0x31, 0x64, 0x42,
		0x23, 0x2F, 0x04, 0x10, 0x65, 0x43, 0x02, 0x0E, 0x63, 0x41, 0x22, 0x2E, 0x03, 0x0F, 0x20, 0x2C, 0x01, 0x0D, 0x62, 0x40, 0x21, 0x2D, 0x60, 0x6C,
		0x4A, 0x2B, 0x00, 0x0C, 0x61, 0x6D };
	const uint32_t a = num(t->d, 12);
	uint32_t c[4], mix = 0, p = 16u * a;
	const unsigned k = t->n % 21u;

	for (unsigned i = 0; i < 23u; i++) {
		p = (173u * p + 13849u) & 65535u;
		mix = mix << 1 | p >> 15;
	}
	c[0] = golay(a);
	c[1] = golay(num(t->d + 12, 12)) >> 1 ^ mix;
	c[2] = num(t->d + 24, 11);
	c[3] = num(t->d + 35, 14);
	for (unsigned i = 0; i < 72u; i++)
		put(c[TO[i] >> 5] >> (TO[i] & 31u) & 1u);
	if (!k) {
		bits(0xAAB468u, 24);                         // the sync
	} else {                                         // two frames carry a block of six bytes
		static const uint8_t MIX[3] = { 0x70, 0x4F, 0x93 };
		const unsigned at = (t->n / 21u * 10u + (k - 1u) / 2u) % 20u;

		for (unsigned i = 0; i < 3u; i++) {
			const unsigned v = slow(at, (k - 1u) % 2u * 3u + i) ^ MIX[i];
			for (unsigned j = 0; j < 8u; j++)
				put(v >> j & 1u);
		}
	}
	t->n++;
}

char *DSTAR_Bits(void) { return t->d; }              // for the PC test
unsigned DSTAR_Make(uint8_t *out)                    // t->d as one frame
{
	begin(out, 24);
	frame();
	return 24;
}

unsigned TXM_Frame(const int16_t *pcm, uint8_t *out)
{
	begin(out, 48);
	for (unsigned v = 0; v < 2u; v++) {
		AMBEQ_Frame((int16_t *)pcm + 160u * v, t->d);
		frame();
	}
	return 48;
}

unsigned TXM_End(uint8_t *out)
{
	begin(out, 22);
	for (unsigned i = 0; i < 32u; i++)
		put(!(i & 1u));
	bits(0x135Eu, 16);
	for (unsigned i = 0; i < 40u; i++)
		put(!(i & 1u));
	return 22;
}
#pragma clang attribute pop

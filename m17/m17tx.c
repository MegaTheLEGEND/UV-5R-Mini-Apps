// M17 (specification 2.0) sent: a preamble and the link setup, a stream frame each 40 ms (two Codec 2 frames at 3200),
// the end. The same frames as the web page's sender made. SPDX-License-Identifier: GPL-3.0-or-later
#include "txmode.h"
#include "c2enc.h"

typedef struct {
	uint8_t lsf[30];
	uint8_t code[62];                    // bits coded
	uint8_t v[16];                       // two voice frames
	uint16_t n;
} Tx_t;
static Tx_t *t;

unsigned TXM_Size(void) { return sizeof(Tx_t) + 8u + C2E_Size(); }

static int bit(const uint8_t *b, unsigned i) { return b[i >> 3] >> (7u - (i & 7u)) & 1; }
static void put(uint8_t *b, unsigned i, int v) { if (v) b[i >> 3] |= (uint8_t)(0x80u >> (i & 7u)); }

static void call(const char *c, uint8_t *out)            // a callsign in base 40, the first character lowest; ALL: everyone
{
	static const char SET[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/.";
	uint64_t v = 0;
	unsigned n = 0;

	if (c[0] == 'A' && c[1] == 'L' && c[2] == 'L' && !c[3]) {
		v = 0xFFFFFFFFFFFFull;
	} else {
		while (c[n] && n < 9u)
			n++;
		while (n--) {
			unsigned k = 0;
			for (unsigned i = 0; i < sizeof SET - 1u; i++)
				if (SET[i] == c[n])
					k = i;
			v = v * 40u + k;
		}
	}
	for (int i = 0; i < 6; i++)
		out[i] = (uint8_t)(v >> (8 * (5 - i)));
}

void TXM_Begin(void *room, const Call_t *c)
{
	uint32_t crc = 0xFFFF;

	t = room;
	for (unsigned i = 0; i < sizeof *t; i++)
		((uint8_t *)room)[i] = 0;
	call(c->to, t->lsf);
	call(c->from, t->lsf + 6);
	t->lsf[13] = 5;                                      // a stream of voice at 3200, not encrypted
	for (unsigned i = 0; i < 28u; i++) {
		crc ^= (uint32_t)t->lsf[i] << 8;
		for (unsigned k = 0; k < 8u; k++)
			crc = (crc << 1 ^ (crc & 0x8000u ? 0x5935u : 0u)) & 0xFFFFu;
	}
	t->lsf[28] = (uint8_t)(crc >> 8);
	t->lsf[29] = (uint8_t)crc;
	C2E_Init((uint8_t *)room + ((sizeof(Tx_t) + 7u) & ~7u));
}

// K=5, 1+D3+D4 and 1+D+D2+D4, four zeros behind; bit i of the result is kept where keep(i); into out from bit `at`
static unsigned conv(const uint8_t *in, unsigned n, unsigned kind, uint8_t *out, unsigned at)
{
	unsigned s = 0, i = 0;                               // s bit 0: the last bit in

	for (unsigned k = 0; k < n + 4u; k++) {
		const unsigned x = k < n ? (unsigned)bit(in, k) : 0u;
		const unsigned a = (x ^ s >> 2 ^ s >> 3) & 1u, b = (x ^ s ^ s >> 1 ^ s >> 3) & 1u;

		s = (s << 1 | x) & 15u;
		for (unsigned j = 0; j < 2u; j++, i++) {
			const bool keep = kind ? i % 12u != 11u : !(i % 61u && i % 61u % 4u == 2u);
			if (keep)
				put(out, at++, (int)(j ? b : a));
		}
	}
	return at;
}

// a sync (the signs of its eight symbols, a 1 for +3) and 368 bits mixed and interleaved: 48 bytes of levels
static unsigned frame(uint8_t sync, uint8_t *out)
{
	static const uint8_t MIX[46] = {
		0xD6, 0xB5, 0xE2, 0x30, 0x82, 0xFF, 0x84, 0x62, 0xBA, 0x4E, 0x96, 0x90, 0xD8, 0x98, 0xDD, 0x5D, 0x0C, 0xC8, 0x52, 0x43, 0x91, 0x1D, 0xF8,
		0x6E, 0x68, 0x2F, 0x35, 0xDA, 0x14, 0xEA, 0xCD, 0x76, 0x19, 0x8D, 0xD5, 0x80, 0xD1, 0x33, 0x87, 0x13, 0x57, 0x18, 0x2D, 0x29, 0x78, 0xC3 };
	static const uint8_t LEVEL[4] = { 2, 3, 1, 0 };      // by dibit: +1 +3 -1 -3

	for (unsigned i = 0; i < 48u; i++)
		out[i] = 0;
	for (unsigned i = 0; i < 8u; i++)
		out[i >> 2] |= (uint8_t)((sync >> (7u - i) & 1u ? 3u : 0u) << (2u * (i & 3u)));
	for (unsigned i = 0; i < 368u; i += 2u) {
		unsigned d = 0;
		for (unsigned j = 0; j < 2u; j++) {
			const unsigned p = i + j;
			d = d << 1 | (unsigned)(bit(t->code, (45u * p + 92u * p * p) % 368u) ^ bit(MIX, p));
		}
		const unsigned k = 8u + i / 2u;
		out[k >> 2] |= (uint8_t)(LEVEL[d] << (2u * (k & 3u)));
	}
	return 48;
}

static void clear(void)
{
	for (unsigned i = 0; i < sizeof t->code; i++)
		t->code[i] = 0;
}

unsigned TXM_Start(uint8_t *out)
{
	for (unsigned i = 0; i < 48u; i++)
		out[i] = 0x33;                                   // +3 -3 +3 -3
	clear();
	conv(t->lsf, 240, 0, t->code, 0);
	return 48u + frame(0xF2, out + 48);                  // +3 +3 +3 +3 -3 -3 +3 -3
}

static uint32_t golay(uint32_t d)                        // 12 bits -> 24: the data, 11 check bits, the parity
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

static unsigned stream(const uint8_t *voice, bool last, uint8_t *out)
{
	const unsigned k = t->n % 6u;
	uint8_t lich[6], data[18];

	clear();
	for (unsigned i = 0; i < 5u; i++)
		lich[i] = t->lsf[5u * k + i];
	lich[5] = (uint8_t)(k << 5);
	for (unsigned w = 0; w < 4u; w++) {
		const unsigned a = 12u * w / 8u;
		const uint32_t d = w & 1u ? ((uint32_t)(lich[a] & 15u) << 8 | lich[a + 1]) : ((uint32_t)lich[a] << 4 | lich[a + 1] >> 4);
		const uint32_t g = golay(d);
		for (unsigned i = 0; i < 24u; i++)
			put(t->code, 24u * w + i, (int)(g >> (23u - i) & 1u));
	}
	const unsigned fn = (t->n & 0x7FFFu) | (last ? 0x8000u : 0u);
	data[0] = (uint8_t)(fn >> 8);
	data[1] = (uint8_t)fn;
	for (unsigned i = 0; i < 16u; i++)
		data[2 + i] = voice[i];
	conv(data, 144, 1, t->code, 96);
	t->n++;
	return frame(0x0D, out);                             // -3 -3 -3 -3 +3 +3 -3 +3
}

unsigned TXM_Frame(const int16_t *pcm, uint8_t *out)
{
	C2E_Frame(pcm, t->v);
	C2E_Frame(pcm + 160, t->v + 8);
	return stream(t->v, false, out);
}

unsigned TXM_End(uint8_t *out)
{
	static const int16_t quiet[160];

	C2E_Frame(quiet, t->v);
	for (unsigned i = 0; i < 8u; i++)
		t->v[8 + i] = t->v[i];
	stream(t->v, true, out);
	for (unsigned i = 0; i < 48u; i += 2u)
		out[48 + i] = 0xFF, out[49 + i] = 0xDF;          // +3 +3 +3 +3 +3 +3 -3 +3
	return 96;
}

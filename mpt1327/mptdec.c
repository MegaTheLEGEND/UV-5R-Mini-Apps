// MPT-1327 codewords: see mptdec.h.
#include "mptdec.h"

#define POLY 0xE815u                                 // x^15 + x^14 + x^13 + x^11 + x^4 + x^2 + 1, the x^15 term in bit 15

static uint32_t rem15(uint64_t info48)               // info(x) * x^15 mod g(x)
{
	uint32_t r = 0;

	for (int i = 47; i >= 0; i--) {
		uint32_t top = (r >> 14 & 1u) ^ ((uint32_t)(info48 >> i) & 1u);
		r = (r << 1) & 0x7FFFu;
		if (top)
			r ^= POLY & 0x7FFFu;
	}
	return r;
}

static unsigned ones(uint64_t v)
{
	unsigned n = 0;

	while (v) {
		v &= v - 1u;
		n++;
	}
	return n;
}

uint64_t MPT_Make(uint64_t info48, unsigned inv)
{
	uint64_t c = (info48 & 0xFFFFFFFFFFFFull) << 16 | (uint64_t)((rem15(info48) ^ (inv ? 1u : 0u)) << 1);

	return c | (ones(c) & 1u);
}

bool MPT_Check(uint64_t cw, unsigned inv)
{
	if (ones(cw) & 1u)
		return false;
	return ((cw >> 1) & 0x7FFFu) == (rem15(cw >> 16) ^ (inv ? 1u : 0u));
}

// way bit 0: the low byte of a word first; bit 1: a byte's lowest bit first; bit 2: inverted. The SYNC goes first, as this
// way reads the rest (the modem finds it in either polarity).
int MPT_Bit(const uint16_t *w, unsigned nw, unsigned way, unsigned i)
{
	unsigned v;

	if (i < 16u)
		v = MPT_SYNC >> (15u - i) & 1u;
	else {
		unsigned k = i - 16u, wi = k >> 4, byte = (k >> 3) & 1u, bit = k & 7u;
		uint8_t b;
		if (wi >= nw)
			return -1;
		b = (way & 1u) ? (uint8_t)(byte ? w[wi] >> 8 : w[wi]) : (uint8_t)(byte ? w[wi] : w[wi] >> 8);
		v = (way & 2u) ? (b >> bit & 1u) : (b >> (7u - bit) & 1u);
		if (way & 4u)
			v ^= 1u;
	}
	return (int)v;
}

unsigned MPT_Scan(const uint16_t *w, unsigned nw, MptGot_t *best, uint32_t hits[MPT_WAYS])
{
	MptGot_t g;

	best->n = 0;
	for (unsigned way = 0; way < 8u; way++)
		for (unsigned inv = 0; inv < 2u; inv++) {
			uint64_t c = 0;
			unsigned have = 0;                       // bits in c since the last codeword
			int b;
			g.n = 0;
			g.way = (uint8_t)(way | inv << 3);
			for (unsigned i = 0; (b = MPT_Bit(w, nw, way, i)) >= 0; i++) {
				c = c << 1 | (uint64_t)b;
				if (++have < 64u || !MPT_Check(c, inv))
					continue;
				if (g.n < MPT_MAXCW) {
					g.cw[g.n] = c;
					g.at[g.n] = (uint16_t)(i - 63u);
					g.n++;
				}
				have = 0;                            // the next one starts after this one
			}
			if (g.n) {
				hits[g.way] += g.n;
				if (g.n > best->n)
					*best = g;
			}
		}
	return best->n;
}

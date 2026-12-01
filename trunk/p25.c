// P25 Phase 1 control channels from one bit a symbol.
//
// P25 sends one of four tones a symbol, +3 +1 -1 -3 (dibits 01 00 10 11); a modem for two tones only says + or -, the first bit of the
// dibit. The messages of a control channel (TSBK) are sent through a code that makes two dibits of each, and in each of its four
// states the two signs alone are different for the four dibits that can come: so the signs are enough to follow it (Z below). Nothing
// is left to correct errors with, but the CRC-16 and the last dibit (always 0) tell a good block from a bad one.
// After the published descriptions of TIA-102.BAAA and AABB; tests/p25_host.py in the firmware checks it.
#include "p25.h"

void *memcpy(void *to, const void *from, __SIZE_TYPE__ n);
void *memset(void *to, int v, __SIZE_TYPE__ n);

P25_t gP25;

#define SYNC      0x04CF5Fu       // the signs of the 24 sync symbols
#define BLOCK     98u             // symbols a block
#define OLD       6u              // messages remembered

// [state][sign pair]: the dibit, also the next state
static const uint8_t Z[4][4] = { { 2, 0, 1, 3 }, { 1, 3, 2, 0 }, { 3, 1, 0, 2 }, { 0, 2, 3, 1 } };

typedef struct {
	uint32_t sh;                  // the last 24 bits
	uint16_t pos, fly;            // symbol of the frame, 0: none; fly: bits until the next sync should end
	uint8_t  n, blk;              // signs of the block so far, blocks so far
	bool     inv;
	uint8_t  sign[13];            // a bit each
} Rx_t;
static Rx_t    s_rx[4];           // high or low byte first, high or low bit first
static uint8_t s_only;            // 1 + the order that worked
static uint8_t s_old[OLD][25];    // signs, message
static uint8_t s_old_n;
static struct { uint32_t base; uint16_t step; uint8_t slots; } s_band[16];

static bool bit(const uint8_t *p, unsigned i) { return p[i >> 3] >> (7u - (i & 7u)) & 1u; }

static unsigned ones(uint32_t v)
{
	unsigned n = 0;

	for (; v; v &= v - 1u)
		n++;
	return n;
}

// pair i of the message is pair (its place) of the 49 received
static unsigned place(unsigned i)
{
	static const uint8_t at[4] = { 0, 13, 25, 37 };
	return at[i & 3u] + (i >> 2);
}

static bool decode(const uint8_t *sign, uint8_t *out)
{
	unsigned st = 0, crc = 0;

	for (unsigned i = 0; i < 48u; i++) {
		unsigned k = 2u * place(i);
		st = Z[st][(unsigned)bit(sign, k) << 1 | bit(sign, k + 1u)];
		out[i >> 2] = (uint8_t)(out[i >> 2] << 2 | st);
	}
	if (Z[st][(unsigned)bit(sign, 2u * place(48)) << 1 | bit(sign, 2u * place(48) + 1u)])
		return false;
	for (unsigned i = 0; i < 10u; i++) {
		crc ^= (unsigned)out[i] << 8;
		for (int b = 0; b < 8; b++)
			crc = crc & 0x8000u ? crc << 1 ^ 0x1021u : crc << 1;
	}
	return ((crc ^ 0xFFFFu) & 0xFFFFu) == ((unsigned)out[10] << 8 | out[11]);
}

static uint16_t b16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t b24(const uint8_t *p) { return (uint32_t)p[0] << 16 | b16(p + 1); }

// a channel's frequency in 10 Hz
static uint32_t freq(uint16_t ch)
{
	unsigned i = ch >> 12;

	if (!s_band[i].base)
		return 0;
	return (s_band[i].base + (uint32_t)(ch & 0xFFFu) / s_band[i].slots * s_band[i].step * 25u) / 2u;   // base in 5 Hz, steps of 125
}

static void call(uint16_t tg, uint16_t ch, bool known, uint8_t opts, uint32_t src, uint32_t now)
{
	P25Call_t c = { tg, opts, known, src, freq(ch), now };
	unsigned i = 0;

	if (!tg)
		return;
	while (i < P25_CALLS - 1u && gP25.call[i].tg != tg)
		i++;
	if (gP25.call[i].tg == tg && !known) {       // an update: what the grant said stays
		c.opts = gP25.call[i].opts;
		c.known = gP25.call[i].known;
		c.src = gP25.call[i].src;
	}
	if (gP25.call[i].tg == tg && now - gP25.call[i].at <= 3000u) {     // still on: its line stays where it is
		gP25.news |= gP25.call[i].freq != c.freq;
		gP25.call[i] = c;
		return;
	}
	gP25.news = true;
	for (; i; i--)
		gP25.call[i] = gP25.call[i - 1u];
	gP25.call[0] = c;
}

static void take(const uint8_t *m, uint32_t now)
{
	const uint8_t *a = m + 2;
	unsigned op = m[0] & 0x3Fu, i;

	gP25.at = now;
	if (m[0] & 0x40u || (m[1] && !(m[1] == 0x90u && (op == 2u || op == 3u)))) {   // encrypted, or a maker's own; 0x90: Motorola's patched groups
		gP25.other++;
		return;
	}
	if (m[1] && op == 3u)
		op = 2;                                  // laid out as the standard update
	else if (m[1])
		op = 0;                                  // and as the standard grant
	switch (op) {
	case 0x00:
		call(b16(a + 3), b16(a + 1), true, a[0], b24(a + 5), now);
		break;
	case 0x02:
		call(b16(a + 2), b16(a), false, 0, 0, now);
		if (b16(a + 6) != b16(a + 2))
			call(b16(a + 6), b16(a + 4), false, 0, 0, now);
		break;
	case 0x03:
		call(b16(a + 6), b16(a + 2), false, 0, 0, now);
		break;
	case 0x33:
	case 0x34:
	case 0x3D:
		i = a[0] >> 4;
		s_band[i].base = (uint32_t)b16(a + 4) << 16 | b16(a + 6);
		s_band[i].step = (uint16_t)((a[2] & 3u) << 8 | a[3]);
		s_band[i].slots = op != 0x33u || (a[0] & 15u) < 3u || (a[0] & 15u) > 5u ? 1u : (a[0] & 15u) == 4u ? 4u : 2u;
		break;
	case 0x3A:
		gP25.sys = b16(a + 1) & 0xFFFu;
		gP25.rfss = a[3];
		gP25.site = a[4];
		gP25.cc = freq(b16(a + 5));
		break;
	case 0x3B:
		gP25.wacn = b24(a + 1) >> 4;
		gP25.sys = b16(a + 3) & 0xFFFu;
		break;
	default:
		gP25.other++;
		break;
	}
}

static void remember(const uint8_t *sign, const uint8_t *m)
{
	uint8_t *o = s_old[s_old_n++ % OLD];

	memcpy(o, sign, 13);
	memcpy(o + 13, m, 12);
}

static bool block(uint8_t *sign, uint32_t now)      // true: whole, without help
{
	uint8_t m[12];

	if (decode(sign, m)) {
		gP25.good++;
		remember(sign, m);
		take(m, now);
		return true;
	}
	for (unsigned k = 0; k < OLD; k++) {         // one that came before, with a few errors: they are repeated all the time
		unsigned d = 0;
		for (unsigned i = 0; i < 13u; i++)
			d += ones((uint32_t)(sign[i] ^ s_old[k][i]));
		if (d <= 8u && k < s_old_n) {
			gP25.again++;
			take(s_old[k] + 13, now);
			return false;
		}
	}
	for (unsigned k = 0; k < BLOCK; k++) {       // one error
		bool ok;
		sign[k >> 3] ^= (uint8_t)(0x80u >> (k & 7u));
		ok = decode(sign, m) && (m[1] == 0 || m[1] == 0x90u);
		if (ok) {
			gP25.fixed++;
			take(m, now);                        // not remembered: it may be wrong, one time in thousands
			return false;
		}
		sign[k >> 3] ^= (uint8_t)(0x80u >> (k & 7u));
	}
	gP25.bad++;
	return false;
}

static void one(Rx_t *r, unsigned b, uint32_t now, unsigned me)
{
	unsigned e, p;

	r->sh = (r->sh << 1 | b) & 0xFFFFFFu;
	if (r->fly)
		r->fly--;
	e = ones(r->sh ^ SYNC);
	if (e > 12u)
		e = 24u - e;
	// anywhere two errors, in a frame none, where the next should be six
	if (e <= (r->pos ? 0u : r->fly == 1u ? 6u : s_only ? 2u : 1u)) {
		r->inv = ones(r->sh ^ SYNC) > 12u;
		r->pos = 24;
		r->n = r->blk = 0;
		r->fly = 0;
		gP25.syncs++;
		return;
	}
	if (!r->pos)
		return;
	p = r->pos++;
	if (p % 36u == 35u || p < 57u)               // status symbols; the sync, the NID (32 symbols and one status symbol)
		return;
	if (b ^ r->inv)
		r->sign[r->n >> 3] |= (uint8_t)(0x80u >> (r->n & 7u));
	else
		r->sign[r->n >> 3] &= (uint8_t)~(0x80u >> (r->n & 7u));
	if (++r->n < BLOCK)
		return;
	r->n = 0;
	if (block(r->sign, now))
		s_only = (uint8_t)(me + 1u);
	else if (!s_only)
		r->pos = 0;
	if (++r->blk == 3u) {
		r->pos = 0;
		// the last status symbol, and the next sync after it
		r->fly = (uint16_t)(360u - p - 1u + 24u + 1u);
	}
}

void P25_Word(uint16_t w, uint32_t now)
{
	for (unsigned k = 0; k < 4u; k++) {
		if (s_only && s_only != k + 1u)
			continue;
		for (unsigned i = 0; i < 16u; i++) {
			unsigned at = 15u - i;               // high byte, high bit first
			if (k & 1u)
				at ^= 8u;
			if (k & 2u)
				at ^= 7u;
			one(&s_rx[k], w >> at & 1u, now, k);
		}
	}
}

void P25_Gap(void)
{
	memset(s_rx, 0, sizeof s_rx);
	if (!gP25.good)
		s_only = 0;
}

void P25_Reset(void)
{
	memset(&gP25, 0, sizeof gP25);
	memset(s_band, 0, sizeof s_band);
	memset(s_old, 0, sizeof s_old);
	s_old_n = s_only = 0;
	P25_Gap();
}

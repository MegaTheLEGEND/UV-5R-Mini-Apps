// P25 Phase 1 control channel messages (TSBK), as c4fm.c hands them over (checked). The site says which bands its channel numbers are
// in (IDEN_UP: a base frequency, a step, and for TDMA the slots), so a grant's channel number is a frequency without a list.
// After the published descriptions of TIA-102.AABC and AABF. Grants and updates (op 0x00, 0x02, 0x03, and Motorola's patched groups,
// maker 0x90) make the calls; 0x3A RFSS status gives the site, 0x3B the network.
#include "tsbk.h"
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)

void *memset(void *to, int v, __SIZE_TYPE__ n);

P25_t gP25;

static struct { uint32_t base; uint16_t step; uint8_t slots; } s_band[16];

static uint16_t b16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t b24(const uint8_t *p) { return (uint32_t)p[0] << 16 | b16(p + 1); }

static uint32_t freq(uint16_t ch)                  // a channel's frequency in 10 Hz, 0: not known
{
	unsigned i = ch >> 12;

	if (!s_band[i].base)
		return 0;
	return (s_band[i].base + (uint32_t)(ch & 0xFFFu) / s_band[i].slots * s_band[i].step * 25u) / 2u;   // base in 5 Hz, steps of 125
}

static void call(uint16_t tg, uint16_t ch, bool known, uint8_t opts, uint32_t src, uint32_t now)
{
	P25Call_t c = { tg, opts, known, src, freq(ch), now, s_band[ch >> 12].slots, 0 };
	unsigned i = 0;

	if (!tg)
		return;
	if (c.slots)
		c.slot = (uint8_t)((ch & 0xFFFu) % c.slots);
	gP25.grants++;
	while (i < P25_CALLS - 1u && gP25.call[i].tg != tg)
		i++;
	if (gP25.call[i].tg == tg && !known) {       // an update: what the grant said stays
		c.opts = gP25.call[i].opts;
		c.known = gP25.call[i].known;
		c.src = gP25.call[i].src;
	}
	for (; i; i--)
		gP25.call[i] = gP25.call[i - 1u];
	gP25.call[0] = c;
}

void P25_Tsbk(const uint8_t m[10], uint32_t now)
{
	const uint8_t *a = m + 2;
	unsigned op = m[0] & 0x3Fu, i;

	gP25.msgs++;
	if (m[0] & 0x40u || (m[1] && !(m[1] == 0x90u && (op == 2u || op == 3u))))   // encrypted, or a maker's own
		return;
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
		if (!s_band[i].base)
			gP25.bands++;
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
	}
}

void P25_Reset(void)
{
	memset(&gP25, 0, sizeof gP25);
	memset(s_band, 0, sizeof s_band);
}
#pragma clang attribute pop

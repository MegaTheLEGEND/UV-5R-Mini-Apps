// The name sent with a DMR call (talker alias): a part of dmrdata.c of the app DMR 2.3 (UV-5R-Mini-Apps). Its text messages and trunked
// systems are left out: what the receiver (dmrrx.c) hands over of those goes nowhere.
#include "dmri.h"

static DmrData_t *s;

void DMRD_Reset(DmrData_t *d)
{
	s = d;
}

// ---- letters ----
typedef struct { char *to; unsigned n, max; } Text_t;

static void letter(Text_t *x, uint32_t c)             // the radio's font: capitals, digits, signs
{
	if (c == '\r' || c == '\n' || c == '\t')
		c = ' ';
	if (c < 32u || (c >= 0x80u && c < 0xC0u && x->n == 0u))
		return;
	if (c >= 'a' && c <= 'z')
		c -= 32u;
	if (c > 95u)
		c = '?';
	if (c == ' ' && x->n == 0u)
		return;
	if (x->n + 1u < x->max)
		x->to[x->n++] = (char)c;
}

static void done(Text_t *x)
{
	while (x->n && x->to[x->n - 1u] == ' ')
		x->n--;
	x->to[x->n] = 0;
}

// ---- the talker alias ----
void DMRD_AliasClear(unsigned t)
{
	if (!s)
		return;
	s->almask[t] = 0;
	gDmr.t[t].alias[0] = 0;
}

// four pieces of 7 bytes. The first byte: the format (2 bits), the length in letters (5), one more bit that the 7-bit text uses
void DMRD_Alias(unsigned t, unsigned piece, const uint8_t b[7])
{
	if (!s || piece > 3u)
		return;
	uint8_t *a = s->al[t];
	for (unsigned i = 0; i < 7u; i++)
		a[piece * 7u + i] = b[i];
	s->almask[t] |= (uint8_t)(1u << piece);
	if (!(s->almask[t] & 1u))
		return;
	unsigned have = 0;
	while (have < 4u && (s->almask[t] >> have & 1u))
		have++;
	have *= 7u;
	unsigned form = a[0] >> 6, len = (a[0] >> 1) & 31u;
	Text_t x = { gDmr.t[t].alias, 0, sizeof gDmr.t[t].alias };
	for (unsigned i = 0; i < len; i++) {
		if (form == 0u) {
			if (7u + 7u * (i + 1u) > have * 8u)
				break;
			letter(&x, field(a, 7u + 7u * i, 7));
		} else if (form < 3u) {
			if (1u + i >= have)
				break;
			if ((a[1u + i] & 0xC0u) != 0x80u)
				letter(&x, a[1u + i]);
		} else {
			if (2u + 2u * i >= have)
				break;
			unsigned c = (unsigned)(a[1u + 2u * i] << 8 | a[2u + 2u * i]);
			letter(&x, c > 127u ? '?' : c);
		}
	}
	done(&x);
}

void DMRD_Private(unsigned t) { (void)t; }
void DMRD_Header(unsigned t, const uint8_t d[12]) { (void)t, (void)d; }
void DMRD_Block(unsigned t, unsigned type, const uint8_t *b) { (void)t, (void)type, (void)b; }
void DMRD_Csbk(unsigned t, const uint8_t d[12]) { (void)t, (void)d; }
void DMRD_Mbc(unsigned t, const uint8_t d[12], bool header) { (void)t, (void)d, (void)header; }

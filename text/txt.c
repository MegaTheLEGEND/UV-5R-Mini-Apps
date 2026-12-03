/* Open-UV5R-Mini: text message packets. See radio/txt.h. Our own code. */
#include "radio/txt.h"

#define MAGIC 0xB5u

void TXT_Scramble(uint8_t *p)
{
	uint8_t l = 0xA5;

	for (unsigned i = 0; i < TXT_LEN; i++) {
		p[i] ^= l;
		l = (uint8_t)((l << 1) ^ ((l & 0x80u) ? 0x1Du : 0u));
	}
}

static uint8_t sum(const uint8_t *p)
{
	uint8_t s = 0x5A;

	for (unsigned i = 0; i < 29u; i++)
		s = (uint8_t)(s + p[i]);
	return s;
}

void TXT_Seal(const TxtPkt_t *k, uint8_t *p)
{
	__builtin_memset(p, 0, 29);
	p[0] = MAGIC;
	p[1] = k->from;
	p[2] = k->id;
	p[3] = (uint8_t)(k->part << 4 | k->total);
	if (!k->total) {
		p[4] = k->to;
		p[5] = k->re;
	} else
		for (unsigned i = 0; i < TXT_CHARS && k->text[i]; i++)
			p[4u + i] = (uint8_t)k->text[i];
	p[29] = sum(p);
	p[30] = p[31] = 0x55;
	TXT_Scramble(p);
}

bool TXT_Open(const uint8_t *in, TxtPkt_t *k)
{
	uint8_t p[TXT_LEN];
	unsigned i;

	__builtin_memcpy(p, in, TXT_LEN);
	TXT_Scramble(p);
	if (p[0] != MAGIC || p[29] != sum(p) || p[30] != 0x55 || p[31] != 0x55)
		return false;
	k->from = p[1];
	k->id = p[2];
	k->part = p[3] >> 4;
	k->total = p[3] & 15u;
	k->to = p[4];
	k->re = p[5];
	k->text[0] = 0;
	if (!k->total)
		return true;
	if (k->total > 2u || k->part >= k->total)
		return false;
	for (i = 0; i < TXT_CHARS && p[4u + i]; i++)
		k->text[i] = p[4u + i] < 0x20u || p[4u + i] > 0x7Eu ? '?' : (char)p[4u + i];
	k->text[i] = 0;
	return true;
}

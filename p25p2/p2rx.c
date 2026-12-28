// P25 Phase 2 (TIA-102.BBAC, the site's side: 6000 symbols a second, two calls in turns). The facts are from published descriptions; this is
// written anew from them.
//   A superframe is 360 ms, 12 slots of 180 symbols: 20 between bursts, 160 of burst. Of the 20s the ones before slots 2, 3, 6, 7, 10 and 11
//   are the sync, the others a number (not read here: the scrambling fits in one place only, which says the same).
//   Slots 0 2 4 6 8 11 are the first call's, the others the second's.
//   A burst: four symbols say its kind; four voice frames of 36 (AMBE+2, as DMR's) and 24 bits about the encryption, or two frames and
//   the check of those, or a message (its Reed-Solomon check is not used here: only one received whole counts, they are repeated).
//   All but the kind and the 20s is scrambled: a register of 44 bits started from the network, the system and the access code.
#include "p2.h"

void *memset(void *to, int v, __SIZE_TYPE__ n);

const DvKind_t DV_KIND[DV_KINDS] = {
	{ { 3, 3, 3, -3, 3, 3, -3, 3, 3, 3, 3, -3, -3, -3, 3, -3, -3, -3, -3, -3 }, 20, 0, 160, 0.72f },
};
P2_t gP2;
static struct { uint32_t wacn; uint16_t sys, nac; uint8_t slot; bool enc; } s_tune;

#define ALIVE 12u                                // slots without a sync that a signal lives through
enum { V4 = 0, SACCH_S = 3, V2 = 6, FACCH_S = 9, SACCH_U = 12, LCCH_U = 13, FACCH_U = 15 };

typedef struct {
	int8_t   y[160];
	uint8_t  mix[12][40];                        // the scrambling of each slot's burst, two bits a symbol
	int16_t  tab[256];
	AVoiceLast_t vlast;
	uint8_t  seen, n;                            // the last 8 slots, the newest lowest: did it begin with a sync; and how many are known
	uint8_t  quad, third;                        // which slot of a group of four this is, 4: not known; which group, 3: not known
	bool     hold;
	uint8_t  alive, wrong, ess, last;            // wrong: bursts in a row that the scrambling did not fit
} P2Rx_t;
_Static_assert(sizeof(P2Rx_t) <= MODE_ROOM, "MODE_ROOM too small");
static P2Rx_t *s;

static void scramble(void)
{
	uint32_t hi = s_tune.wacn >> 8 & 0xFFFu, lo = s_tune.wacn << 24 | (uint32_t)(s_tune.sys & 0xFFFu) << 12 | (s_tune.nac & 0xFFFu);

	for (unsigned i = 0; i < 12u; i++)
		for (unsigned k = 0; k < 40u; k++)
			s->mix[i][k] = 0;
	for (unsigned i = 0; i < 4320u; i++) {       // it begins halfway through the 20 symbols before slot 0
		unsigned at = i % 360u;
		if (at >= 20u && at < 340u)
			dv_put(s->mix[i / 360u], at - 20u, hi >> 11 & 1u);
		uint32_t f = (hi >> 11 ^ hi >> 1 ^ lo >> 19 ^ lo >> 14 ^ lo >> 8 ^ lo >> 3) & 1u;   // bits 43, 33, 19, 14, 8, 3
		hi = (hi << 1 | lo >> 31) & 0xFFFu;
		lo = lo << 1 | f;
	}
}

void MODE_Reset(void *room)
{
	s = room;
	memset(&gP2, 0, sizeof gP2);
	if (!s)
		return;
	s->quad = 4;
	s->third = 3;
	s->ess = 255;
	s->vlast = (AVoiceLast_t){ 255, 0, 0 };
	gDv.sealed = s_tune.enc;
	scramble();
}

void P2_Tune(uint32_t wacn, uint16_t sys, uint16_t nac, unsigned slot, bool enc)
{
	s_tune.wacn = wacn;
	s_tune.sys = sys;
	s_tune.nac = nac;
	s_tune.slot = (uint8_t)slot;
	s_tune.enc = enc;
}

bool MODE_Call(void) { return s->alive != 0; }
bool MODE_Symbol(unsigned k, int soft) { s->y[k] = (int8_t)soft; return true; }

void MODE_Begin(unsigned kind, float r)
{
	int best = -1, next = -1, pick = 4;

	(void)kind;
	if (!s->alive) {                             // a signal begins
		s->n = 0;
		s->quad = 4;
		s->third = 3;
	}
	s->seen = (uint8_t)(s->seen << 1 | (r > DV_ALIVE));
	if (s->n < 8u)
		s->n++;
	if (r > DV_ALIVE)
		s->alive = ALIVE;
	else if (s->alive)
		s->alive--;
	for (int q = 0; q < 4; q++) {                // syncs before the third and fourth of a group: which is this one?
		int hit = 0;
		for (int i = 0; i < s->n; i++)
			hit += (s->seen >> i & 1) == ((q - i) >> 1 & 1);
		if (hit > best)
			next = best, best = hit, pick = q;
		else if (hit > next)
			next = hit;
	}
	unsigned was = s->quad;
	if (was < 4u) {
		was = (was + 1u) & 3u;
		if (!was && s->third < 3u)
			s->third = (uint8_t)((s->third + 1u) % 3u);
	}
	if (s->n > 1u && best > next && (unsigned)pick != was) {
		s->quad = (uint8_t)pick;
		s->third = 3;
	} else
		s->quad = (uint8_t)was;
}

static unsigned mixed(const uint8_t *mix, unsigned k) { return (unsigned)(mix[k >> 2] >> (6u - 2u * (k & 3u)) & 3u); }
static unsigned dibit(unsigned k) { int v = s->y[k]; return (v < 0 ? 2u : 0u) | (v > 32 || v < -32 ? 1u : 0u); }

static unsigned kind_of(void)                    // four symbols of eight bits: one of sixteen words, at least four bits apart
{
	static const uint8_t WORD[16] = { 0x00, 0x17, 0x2E, 0x39, 0x4B, 0x5C, 0x65, 0x72, 0x8D, 0x9A, 0xA3, 0xB4, 0xC6, 0xD1, 0xE8, 0xFF };
	static const uint8_t AT[4] = { 0, 37, 122, 159 };
	int best = -30000, pick = 0;

	for (int w = 0; w < 16; w++) {
		int sum = 0;
		for (unsigned i = 0; i < 4u; i++) {
			int y = s->y[AT[i]], hi = dv_hi(y), lo = dv_lo(y);
			hi = hi > 32 ? 32 : hi < -32 ? -32 : hi;
			lo = lo > 32 ? 32 : lo;
			sum += (WORD[w] >> (7u - 2u * i) & 1 ? hi : -hi) + (WORD[w] >> (6u - 2u * i) & 1 ? lo : -lo);
		}
		if (sum > best)
			best = sum, pick = w;
	}
	return (unsigned)pick;
}

static const uint8_t FRAME[4] = { 1, 38, 86, 123 };      // where a voice frame begins

static unsigned misfit(unsigned slot, unsigned frames)   // wrong bits of the frames' first words, read as this slot's
{
	unsigned sum = 0, off;

	for (unsigned f = 0; f < frames; f++) {
		uint32_t w = 0;
		for (unsigned i = 0; i < 24u; i++) {     // its 24 bits: the first of each symbol, then the second of the first 12, every other
			static const uint8_t AT[24] = { 0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60, 64, 68, 1, 5, 9, 13, 17, 21 };
			unsigned k = FRAME[f] + (AT[i] >> 1), d = dibit(k) ^ mixed(s->mix[slot], k);
			w = w << 1 | (AT[i] & 1u ? d & 1u : d >> 1);
		}
		FEC_Golay(w, &off);
		sum += off;
	}
	return sum;
}

// Which group of four slots this is: only there the scrambling comes off. Back: whether these are voice frames, not noise (of which a
// first word is 3 to 4 wrong bits off the nearest right one)
static bool place(unsigned frames)
{
	unsigned best = 99, next = 99, pick = 3;

	if (s->third < 3u && misfit(s->third * 4u + s->quad, frames) <= (s->seen & 15u && gP2.op != 2u ? 5u * frames / 2u : frames)) {   // over, or no sync lately
		s->wrong = 0;
		return true;
	}
	if (s->third < 3u && ++s->wrong < 6u)
		return false;
	for (unsigned t = 0; t < 3u; t++) {
		unsigned m = misfit(t * 4u + s->quad, frames);
		if (m < best)
			next = best, best = m, pick = t;
		else if (m < next)
			next = m;
	}
	if (best <= 3u * frames / 2u && next >= best + 3u * frames / 2u) {
		s->third = (uint8_t)pick;
		s->wrong = 0;
		return true;
	}
	return false;
}

static void encryption(uint8_t alg)              // read without its check: the same known one twice in a row; clear at once
{
	bool known = alg == 0x81u || alg == 0x83u || alg == 0x84u || alg == 0x85u || alg == 0x9Fu || alg == 0xAAu;

	s->hold = known && gP2.alg != 0x80u;         // once is enough to wait with the voice, unless the call was clear so far
	if (alg == 0x80u) {
		gDv.sealed = false;
		gP2.alg = alg;
	} else if (known && alg == s->last) {
		gDv.sealed = true;
		gP2.alg = alg;
	}
	s->last = alg;
}

static void bits_of(const uint8_t *mix, bool fast, unsigned len, uint8_t *m)
{
	unsigned n = 0;

	for (unsigned i = 2; n < len; i++) {
		if (i == 74u || i == 244u)               // the kind's bits are in between
			i += 2u;
		if (fast && i == 138u)
			i = 180;
		unsigned d = dibit(i >> 1) ^ (mix ? mixed(mix, i >> 1) : 0u);
		dv_put(m, n++, i & 1u ? d & 1u : d >> 1);
	}
}

static bool checked(const uint8_t *m, unsigned len, unsigned n, unsigned poly)   // n check bits after len, sent turned over
{
	unsigned c = 0;

	for (unsigned i = 0; i < len + n; i++) {
		c = c << 1 | (unsigned)(dv_bit(m, i) ^ (i >= len));
		if (c >> n)
			c ^= poly;
	}
	return !c;
}

static bool message(const uint8_t *mix, bool fast)      // false: its checksum is wrong
{
	uint8_t m[23];
	unsigned len = fast ? 144u : 168u, op;

	bits_of(mix, fast, len + 12u, m);
	if (!checked(m, len, 12, 0x1897))            // x12 + x11 + x7 + x4 + x2 + x + 1
		return false;
	gP2.macs++;
	op = m[0] >> 5;
	gP2.op = (uint8_t)op;
	if (op == 1u || op == 2u) {
		gP2.src = dv_get(m, 104, 24);
		gP2.tg = (uint16_t)dv_get(m, 128, 16);
	}
	if (op == 1u) {
		gDv.calls++;
		gP2.alg = m[10];
		gDv.sealed = m[10] != 0x80u && m[10] != 0;
		s->hold = false;
		s->last = 0;
		s->vlast = (AVoiceLast_t){ 255, 0, 0 };
	}
	return true;
}

static bool ours(void)                           // the slot's call is the one asked for
{
	unsigned slot = s->third * 4u + s->quad;

	return (slot >= 10u ? !(slot & 1u) : slot & 1u) == s_tune.slot;
}

static void messages(unsigned kind)
{
	bool fast = kind == FACCH_U || kind == FACCH_S, mix = kind == FACCH_S || kind == SACCH_S, good = false;

	if (s->third < 3u) {
		if (!ours())
			return;
		good = message(mix ? s->mix[s->third * 4u + s->quad] : 0, fast);
	} else if (mix)                              // where we are is not known yet: a message fits in one place only, too
		for (unsigned t = 0; t < 3u && !good; t++) {
			s->third = (uint8_t)t;
			if (ours())
				good = message(s->mix[t * 4u + s->quad], fast);
			if (!good)
				s->third = 3;
		}
	if (s->third == 3u)
		return;
	gP2.placed = true;
	gP2.slots++;
	gP2.badmacs += !good;
	if (fast)
		s->ess = 255;                            // the round of five begins anew: the next pair of frames says where
}

bool MODE_End(void)
{
	unsigned kind, slot, frames;

	if (!s->alive)
		return false;
	if (s->quad == 4u)
		return true;
	kind = kind_of();
	if (kind == LCCH_U) {                        // a control channel: not scrambled, no matter where
		uint8_t m[23];
		bits_of(0, false, 180, m);
		if (checked(m, 164, 16, 0x11021)) {
			gP2.macs++;
			P2_Control(m + 1, 19);
		} else {
			gP2.badmacs++;
		}
	}
	frames = kind == V4 ? 4u : kind == V2 ? 2u : 0u;
	if (kind == FACCH_U || kind == FACCH_S || kind == SACCH_U || kind == SACCH_S)
		messages(kind);
	if (!frames)
		return true;
	bool fits = place(frames);
	gP2.placed = s->third < 3u;
	if (!gP2.placed || !ours())
		return true;
	slot = s->third * 4u + s->quad;
	gP2.slots++;
	if (kind == V2)
		s->ess = 0;
	else if (s->ess < 4u) {
		if (!s->ess) {
			unsigned a = 0;
			for (unsigned k = 74; k < 78u; k++)
				a = a << 2 | (dibit(k) ^ mixed(s->mix[slot], k));
			encryption((uint8_t)a);
		}
		s->ess++;
	}
	for (unsigned f = 0; f < frames; f++) {
		uint8_t bits[AVOICE_BITS], mix[36];
		for (unsigned i = 0; i < 36u; i++)
			mix[i] = (uint8_t)mixed(s->mix[slot], FRAME[f] + i);
		P2_Mend(s->y + FRAME[f], bits, s->tab, &s->vlast, mix);
		if (bits[7] & 1u)
			gDv.bad++;
		else
			gDv.good++;
		gDv.wrong = s->vlast.wrong / 5u;
		gDv.voice++;
		if (!gDv.sealed && !s->hold && fits)
			DV_Voice(bits);
	}
	return true;
}

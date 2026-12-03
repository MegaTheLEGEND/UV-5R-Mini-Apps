// What DMR carries besides voice: the talker alias (the name sent with a call), text messages (short data, packet data over
// IP as Motorola's and the standard's text services send it) and the signalling of trunked systems (Tier III, Motorola's
// Capacity Plus and Connect Plus). The facts are from ETSI TS 102 361 as MMDVMHost's and DSD-FME's sources describe it (both
// GPL); written anew, nothing copied. Only the standard parts are sure; the makers' own formats are as others worked them out.
#include "dmri.h"

static DmrData_t *s;

void DMRD_Reset(DmrData_t *d)
{
	s = d;
}

const DmrMsg_t *DMR_Msg(unsigned back)
{
	if (!s || back >= NMSG || back >= gDmr.msgs)
		return 0;
	return &s->msg[(gDmr.msgs - 1u - back) % NMSG];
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

static void say(Text_t *x, const char *w)
{
	while (*w)
		letter(x, (uint8_t)*w++);
}

static void number(Text_t *x, uint32_t v)
{
	char d[10];
	unsigned n = 0;

	do
		d[n++] = (char)('0' + v % 10u);
	while ((v /= 10u) != 0u);
	while (n)
		letter(x, (uint8_t)d[--n]);
}

static void seven(Text_t *x, const uint8_t *p, unsigned from, unsigned bits)
{
	for (unsigned i = from; i + 7u <= bits; i += 7u) {
		unsigned c = field(p, i, 7);
		if (!c)
			break;
		letter(x, c);
	}
}

static void eight(Text_t *x, const uint8_t *p, unsigned n)      // ISO 8859 and UTF-8: what the font hasn't is a ?
{
	for (unsigned i = 0; i < n && p[i]; i++)
		if ((p[i] & 0xC0u) != 0x80u)
			letter(x, p[i]);
}

static bool plain(unsigned c) { return (c >= 32u && c < 127u) || c == '\r' || c == '\n'; }

// UTF-16, either way round, from the first pair that looks like a letter (text services put a few bytes of their own before it)
static void sixteen(Text_t *x, const uint8_t *p, unsigned n)
{
	for (unsigned q = 0; q + 1u < n; q++) {
		bool be = !p[q] && plain(p[q + 1u]), le = !p[q + 1u] && plain(p[q]);
		if (!be && !le)
			continue;
		for (unsigned i = q; i + 1u < n; i += 2u) {
			unsigned c = be ? (unsigned)(p[i] << 8 | p[i + 1u]) : (unsigned)(p[i + 1u] << 8 | p[i]);
			if (!c)
				break;
			letter(x, c > 127u ? '?' : c);
		}
		return;
	}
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

// ---- data messages ----
static uint16_t crc16(const uint8_t *d, unsigned n)   // CRC-CCITT from 0, inverted
{
	uint16_t c = 0;

	for (unsigned i = 0; i < n * 8u; i++) {
		unsigned top = (unsigned)(c >> 15) ^ (unsigned)bit(d, i);
		c = (uint16_t)(c << 1);
		if (top)
			c ^= 0x1021u;
	}
	return (uint16_t)~c;
}

static bool crc32_ok(const uint8_t *d, unsigned n)    // the last four bytes: the CRC-32 of the rest, taken two bytes swapped
{
	uint32_t c = 0;

	for (unsigned i = 0; i + 4u < n; i++) {
		uint8_t v = d[i ^ 1u];
		for (unsigned b = 0; b < 8u; b++) {
			unsigned top = (c >> 31) ^ (v >> (7u - b) & 1u);
			c <<= 1;
			if (top)
				c ^= 0x04C11DB7u;
		}
	}
	return __builtin_bswap32(c) == ((uint32_t)d[n - 4u] << 24 | (uint32_t)d[n - 3u] << 16 | (uint32_t)d[n - 2u] << 8 | d[n - 1u]);
}

// a text message service's packet (UDP port 4007): its length, a header byte, an address, header extensions, then UTF-16
static void tms(Text_t *x, const uint8_t *p, unsigned n)
{
	if (n < 5u)
		return;
	unsigned q = 4u + p[3];
	while (q < n && (p[q] & 0x80u))
		q++;
	if (q < n)
		sixteen(x, p + q, n - q);
}

static void port(Text_t *x, unsigned pt, const uint8_t *p, unsigned n)
{
	if (pt == 4007u)
		tms(x, p, n);
	else if (pt == 5016u)
		sixteen(x, p, n);                             // the standard's text service
	else if (pt == 4001u)
		say(x, "(LOCATION REPORT)");
	else if (pt != 4005u) {                           // 4005: registrations, no news
		say(x, "(DATA, UDP PORT ");
		number(x, pt);
		letter(x, ')');
	}
}

static void packet(Text_t *x, const Pdu_t *u, const uint8_t *p, unsigned n)
{
	if (u->sap == 4u && n >= 28u && (p[0] >> 4) == 4u && p[9] == 17u) {      // IPv4, UDP
		unsigned ihl = (p[0] & 15u) * 4u, total = (unsigned)(p[2] << 8 | p[3]);
		if (total < n)
			n = total;
		if (ihl + 8u <= n)
			port(x, (unsigned)(p[ihl + 2u] << 8 | p[ihl + 3u]), p + ihl + 8u, n - ihl - 8u);
		return;
	}
	if (u->sap == 3u && n > 5u) {                     // UDP with its headers squeezed: ports as numbers 1 (text) and 2, or written out
		unsigned sp = p[3] & 127u, dp = p[4] & 127u, q = 5, pt = 0;
		if (!sp && q + 2u <= n)
			q += 2u;
		if (!dp && q + 2u <= n) {
			pt = (unsigned)(p[q] << 8 | p[q + 1u]);
			q += 2u;
		}
		if (q >= n)
			return;
		if (dp == 1u)
			sixteen(x, p + q, n - q);
		else if (dp == 2u)
			say(x, "(LOCATION REPORT)");
		else if (pt)
			port(x, pt, p + q, n - q);
		return;
	}
	say(x, "(DATA, ");
	number(x, n);
	say(x, " BYTES)");
}

static void finish(Pdu_t *u)
{
	unsigned n = u->len;

	u->on = false;
	if (u->over || !n)
		return;
	if (!u->enc) {                                     // an encrypted one's checksum is over what we cannot read anyway
		bool ok = u->dpf == 0u ? n > 2u && crc16(u->buf, n - 2u) == (uint16_t)(u->buf[n - 2u] << 8 | u->buf[n - 1u])
		                       : n > 4u && crc32_ok(u->buf, n);
		if (!ok) {
			gDmr.msg_bad++;
			return;
		}
	}
	DmrMsg_t *m = &s->msg[gDmr.msgs % NMSG];
	Text_t x = { m->text, 0, DMR_TEXT };
	m->src = u->src;
	m->dst = u->dst;
	m->group = u->group;
	if (u->enc)
		say(&x, "(ENCRYPTED DATA)");
	else if (u->dpf == 0u) {                           // unified data: a few formats are text
		if (u->fmt == 3u)
			seven(&x, u->buf, 0, (n - 2u) * 8u);
		else if (u->fmt == 4u)
			eight(&x, u->buf, n - 2u);
		else if (u->fmt == 7u)
			sixteen(&x, u->buf, n - 2u);
	} else if (u->dpf == 13u) {                        // short data, its format named in the header
		if (u->fmt == 2u)
			seven(&x, u->buf, 0, (n - 4u) * 8u);
		else if (u->fmt >= 3u && u->fmt <= 0x12u)
			eight(&x, u->buf, n - 4u);
		else if (u->fmt >= 0x13u && u->fmt <= 0x15u)
			sixteen(&x, u->buf, n - 4u);
		else
			say(&x, "(SHORT DATA)");
	} else if (n > 4u + u->poc)
		packet(&x, u, u->buf, n - 4u - u->poc);
	done(&x);
	if (x.n)
		gDmr.msgs++;
}

void DMRD_Private(unsigned t)
{
	if (s && s->pdu[t].on)
		s->pdu[t].enc = true;
}

void DMRD_Header(unsigned t, const uint8_t d[12])
{
	if (!s)
		return;
	Pdu_t *u = &s->pdu[t];
	unsigned dpf = d[0] & 15u;

	if (dpf == 15u) {                                  // a maker's own second header, one of the blocks counted
		if (!u->on || u->got || !u->blocks)
			return;
		if (d[1] == 0x68u)
			u->enc = true;                             // Hytera's: its encryption
		else
			u->sap = d[0] >> 4;
		if (--u->blocks == 0u)
			u->on = false;
		return;
	}
	memset(u, 0, sizeof *u);
	u->dpf = (uint8_t)dpf;
	u->group = (d[0] & 0x80u) != 0;
	u->sap = d[1] >> 4;
	u->dst = field(d, 16, 24);
	u->src = field(d, 40, 24);
	if (dpf == 2u || dpf == 3u) {                      // packet data, unconfirmed and confirmed
		u->conf = dpf == 3u;
		u->poc = (uint8_t)((d[1] & 15u) | (d[0] & 0x10u));
		u->blocks = d[8] & 127u;
	} else if (dpf == 13u) {
		u->blocks = (uint8_t)((d[0] & 0x30u) | (d[1] & 15u));
		u->fmt = d[8] >> 2;
	} else if (dpf == 0u) {
		u->fmt = d[1] & 15u;
		u->blocks = (uint8_t)((d[8] & 3u) + 1u);
	}
	u->on = u->blocks != 0u;
}

// the rate 3/4 code: 144 bits as 48 groups of three and one of zeros, each group a step of an 8-state trellis giving one of 16
// pairs of symbols; Viterbi over the pairs (levels apart as the cost)
static void trellis(const uint8_t *b, uint8_t out[18])
{
	static const uint8_t TO[8][8] = { { 0, 8, 4, 12, 2, 10, 6, 14 }, { 4, 12, 2, 10, 6, 14, 0, 8 }, { 1, 9, 5, 13, 3, 11, 7, 15 },
		{ 5, 13, 3, 11, 7, 15, 1, 9 }, { 3, 11, 7, 15, 1, 9, 5, 13 }, { 7, 15, 1, 9, 5, 13, 3, 11 }, { 2, 10, 6, 14, 0, 8, 4, 12 }, { 6, 14, 0, 8, 4, 12, 2, 10 } };
	static const int8_t PT[16][2] = { { 1, -1 }, { -1, -1 }, { 3, -3 }, { -3, -3 }, { -3, -1 }, { 3, -1 }, { -1, -3 }, { 1, -3 },
		{ -3, 3 }, { 3, 3 }, { -1, 1 }, { 1, 1 }, { 1, 3 }, { -1, 3 }, { 3, 1 }, { -3, 1 } };
	static const int8_t LV[4] = { 1, 3, -1, -3 };
	int8_t lv[98];
	unsigned n = 0;
	uint16_t cost[8], next[8];

	for (unsigned off = 0; off < 8u; off += 2u)         // the interleaving: pairs, every fourth
		for (unsigned i = off; i < 98u; i += 8u)
			for (unsigned j = 0; j < 2u; j++, n++) {
				unsigned at = n < 49u ? 2u * n : 2u * n + 68u;
				lv[i + j] = LV[field(b, at, 2)];
			}
	for (unsigned i = 0; i < 8u; i++)
		cost[i] = i ? 1000u : 0u;
	for (unsigned k = 0; k < 49u; k++) {
		for (unsigned to = 0; to < 8u; to++) {
			unsigned best = 0xFFFFu, from = 0;
			for (unsigned st = 0; st < 8u; st++) {
				const int8_t *p = PT[TO[st][to]];
				int a = lv[2u * k] - p[0], c = lv[2u * k + 1u] - p[1];
				unsigned v = cost[st] + (unsigned)((a < 0 ? -a : a) + (c < 0 ? -c : c));
				if (v < best)
					best = v, from = st;
			}
			next[to] = (uint16_t)best;
			s->path[k][to] = (uint8_t)from;
		}
		for (unsigned i = 0; i < 8u; i++)
			cost[i] = next[i];
	}
	memset(out, 0, 18);
	unsigned st = 0;                                    // the last group is zeros
	for (unsigned k = 49u; k-- > 0u;) {
		if (k < 48u)
			for (unsigned j = 0; j < 3u; j++)
				put(out, 3u * k + j, (int)(st >> (2u - j) & 1u));
		st = s->path[k][st];
	}
}

static bool crc9_ok(const uint8_t *d, unsigned n, unsigned mask)   // a confirmed block: 7 bits of number, 9 of CRC, the bytes
{
	unsigned c = 0, have = (unsigned)((d[0] & 1u) << 8 | d[1]) ^ mask;

	for (unsigned i = 0; i < (n - 2u) * 8u + 7u; i++) {
		unsigned v = (unsigned)(i < (n - 2u) * 8u ? bit(d, 16u + i) : bit(d, i - (n - 2u) * 8u));
		unsigned top = (c >> 8 & 1u) ^ v;
		c = (c << 1) & 0x1FFu;
		if (top)
			c ^= 0x59u;
	}
	return (c ^ 0x1FFu) == have;
}

void DMRD_Block(unsigned t, unsigned type, const uint8_t *b)
{
	if (!s || !s->pdu[t].on)
		return;
	Pdu_t *u = &s->pdu[t];
	uint8_t *d = s->tmp;
	unsigned n;

	if (type == 7u) {
		n = 12;
		for (unsigned i = 0; i < n; i++)
			d[i] = b[i];
	} else if (type == 8u) {
		n = 18;
		trellis(b, d);
	} else {                                            // rate 1: the 196 bits as they are, four of them padding in the middle
		n = 24;
		for (unsigned i = 0; i < 192u; i++) {
			unsigned r = i < 96u ? i : i + 4u;
			put(d, i, bit(b, r < 98u ? r : r + 68u));
		}
	}
	gDmr.blocks++;
	if (u->conf) {
		if (!u->enc && !crc9_ok(d, n, type == 7u ? 0x0F0u : type == 8u ? 0x1FFu : 0x10Fu))
			gDmr.msg_bad++;                             // the message's own checksum has the last word
		d += 2;
		n -= 2u;
	}
	if (u->len + n > PDU_MAX)
		u->over = true;
	else
		for (unsigned i = 0; i < n; i++)
			u->buf[u->len++] = d[i];
	if (++u->got >= u->blocks)
		finish(u);
}

// ---- trunking ----
static void grant(uint32_t src, uint32_t dst, unsigned ch, unsigned slot, bool group, bool emerg, uint32_t freq)
{
	DmrGrant_t *g = &gDmr.grant;

	g->src = src;
	g->dst = dst;
	g->ch = (uint16_t)ch;
	g->slot = (uint8_t)slot;
	g->group = group;
	g->emerg = emerg;
	g->freq = freq;
	g->seq++;
}

static bool voice_grant(unsigned op) { return op == 48u || op == 49u || op == 50u || op == 53u; }

static void tier3(const uint8_t *d, uint32_t freq, unsigned ch)
{
	unsigned op = d[0] & 63u;

	gDmr.sys = DMR_TIER3;
	grant(field(d, 56, 24), field(d, 32, 24), ch, field(d, 28, 1) + 1u, op == 49u || op == 50u, field(d, 30, 1) != 0u, freq);
}

// Capacity Plus status, in one to a few blocks: the rest slot; a bit for each of slots 1..8 with a group call, their talkgroups
// (a byte each); the same for slots 9..16
static void capplus(unsigned t, const uint8_t *d)
{
	unsigned fl = d[2] >> 6;

	if (fl >= 2u) {
		for (unsigned i = 0; i < 10u; i++)
			s->cap[t][i] = d[i];
		s->ncap[t] = 10;
		s->cap_on[t] = true;
	} else if (s->cap_on[t] && s->ncap[t] + 7u <= sizeof s->cap[t]) {
		for (unsigned i = 3; i < 10u; i++)
			s->cap[t][s->ncap[t]++] = d[i];
	}
	if (!(fl & 1u) || !s->cap_on[t])
		return;
	s->cap_on[t] = false;
	DmrCap_t *c = &gDmr.cap;
	const uint8_t *b = s->cap[t];
	unsigned at = 3, end = s->ncap[t], n = 0;

	gDmr.sys = DMR_CAPPLUS;
	c->rest = d[2] & 15u;
	for (unsigned bank = 0; bank < 2u && at < end; bank++) {
		unsigned bits = b[at++];
		for (unsigned i = 0; i < 8u; i++)
			if ((bits & (0x80u >> i)) && at < end) {
				if (n < 8u) {
					c->lsn[n] = (uint8_t)(bank * 8u + i + 1u);
					c->tg[n] = b[at];
					n++;
				}
				at++;
			}
	}
	c->n = (uint8_t)n;
	c->seq++;
}

void DMRD_Csbk(unsigned t, const uint8_t d[12])
{
	unsigned op = d[0] & 63u, fid = d[1];

	if (!s)
		return;
	if (fid == 0x10u && op == 0x3Eu)
		capplus(t, d);
	else if (fid == 0x06u && op == 0x03u) {             // Connect Plus: a voice channel granted
		gDmr.sys = DMR_CONPLUS;
		grant(field(d, 16, 24), field(d, 40, 24), d[8] >> 4, (d[8] >> 3 & 1u) + 1u, d[9] != 3u, false, 0);
	} else if (fid == 0u && voice_grant(op)) {          // Tier III
		unsigned ch = field(d, 16, 12);
		if (ch && ch != 0xFFFu)
			tier3(d, 0, ch);
	} else if (fid == 0u && op == 25u) {                // Tier III: the control channel's call to all
		gDmr.sys = DMR_TIER3;
		gDmr.syscode = (uint16_t)field(d, 40, 14);
	}
}

// a control block with continuations: a Tier III grant that spells its channel's frequency out
void DMRD_Mbc(unsigned t, const uint8_t d[12], bool header)
{
	if (!s)
		return;
	if (header) {
		s->mbc_on[t] = d[1] == 0u && voice_grant(d[0] & 63u);
		s->ncont[t] = 0;
		if (!s->mbc_on[t])
			return;
		for (unsigned i = 0; i < 12u; i++)
			s->mbc[t][i] = d[i];
		unsigned ch = field(d, 16, 12);
		if (ch && ch != 0xFFFu) {
			tier3(d, 0, ch);
			s->mbc_on[t] = false;
		}
		return;
	}
	if (!s->mbc_on[t] || s->ncont[t] + 12u > sizeof s->cont[t]) {
		s->mbc_on[t] = false;
		return;
	}
	for (unsigned i = 0; i < 12u; i++)
		s->cont[t][s->ncont[t]++] = d[i];
	if (!(d[0] & 0x80u))                                // not the last block yet
		return;
	s->mbc_on[t] = false;
	const uint8_t *c = s->cont[t];
	unsigned n = s->ncont[t];
	if (crc16(c, n - 2u) != (uint16_t)(c[n - 2u] << 8 | c[n - 1u]) || field(c, 16, 4) != 0u)
		return;
	uint32_t mhz = field(c, 57, 10), step = field(c, 67, 13);       // the frequency we receive: MHz and steps of 125 Hz
	tier3(s->mbc[t], mhz * 100000u + step * 25u / 2u, field(c, 22, 12));
}

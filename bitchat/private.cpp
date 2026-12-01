// BITCHAT: private chats: Noise XX, as the phones do it.
#include "bitchat.hpp"

static uint8_t s_hs_n;
static u32     s_hs_ms;

void random32(uint8_t o[32])             // from the chip's random numbers
{
	u32 b[16];

	for (int n = 0; n < 4; n++) {
		for (int i = 0; i < 16; i++) {
			b[i] = (u32)Random(0x7FFFFFFF);
			SYSTEM_DelayUs(40u + (b[i] & 31u));
		}
		CRYPT_Sha256(W->pool, W->pool, 32, (const uint8_t *)b, sizeof b);
	}
	CRYPT_Hmac(o, W->pool, (const uint8_t *)"key", 3, 0, 0);
}

void name_of(char *who, const uint8_t *id)
{
	Peer *e = find(id);

	if (e)
		Put(who, e->nick);
	else {                                      // its name not heard yet
		UI_FormatHex(who + 1, (u32)id[0] << 8 | id[1], 4);
		who[0] = '?';
	}
}

void *slot_of(void *of, unsigned size, unsigned n, const uint8_t *id)
{
	uint8_t *p = static_cast<uint8_t *>(of);

	for (; n--; p += size) {
		Slot *s = reinterpret_cast<Slot *>(p);
		if (s->on && same(s->id, id, 8))
			return s;
	}
	return 0;
}

void *slot_for(void *of, unsigned size, unsigned n, const uint8_t *id)
{
	Slot *s = static_cast<Slot *>(slot_of(of, size, n, id));

	if (!s) {
		uint8_t *p = static_cast<uint8_t *>(of);
		for (s = static_cast<Slot *>(of); n--; p += size) {
			Slot *q = reinterpret_cast<Slot *>(p);
			if (s->on && (!q->on || q->ms - s->ms > 0x7FFFFFFFu))
				s = q;
		}
	}
	memset(static_cast<void *>(s), 0, size);
	s->on = 1;
	s->ms = gAppsUptimeMs;
	memcpy(s->id, id, 8);
	return s;
}

void Handshake::mix(const uint8_t *p, unsigned n) { CRYPT_Sha256(h, h, 32, p, n); }

// the next two keys of ck and something: both outputs
static void derive(const uint8_t ck[32], const uint8_t *p, unsigned n, uint8_t one[32], uint8_t two[32])
{
	uint8_t t[32], c = 1;

	CRYPT_Hmac(t, ck, p, n, 0, 0);
	CRYPT_Hmac(one, t, &c, 1, 0, 0);
	c = 2;
	CRYPT_Hmac(two, t, one, 32, &c, 1);
}

bool Handshake::dh(const uint8_t *mine, const uint8_t *theirs)
{
	uint8_t x[32];

	if (!CRYPT_X25519(&W->c, x, mine, theirs))
		return false;
	derive(ck, x, 32, ck, k);
	n = 0;
	return true;
}

void Handshake::seal(uint8_t *p, unsigned len)
{
	CRYPT_Seal(k, n++, h, 32, p, len);
	mix(p, len + 16u);
}

bool Handshake::unseal(uint8_t *p, unsigned len)
{
	uint8_t next[32];

	CRYPT_Sha256(next, h, 32, p, len + 16u);
	if (!CRYPT_Open(k, n++, h, 32, p, len))
		return false;
	memcpy(h, next, 32);
	return true;
}

// a new one with id: not more than 10 a minute, each takes a second
static Handshake *hands(const uint8_t *id, uint8_t step)
{
	static const char NAME[] = "Noise_XX_25519_ChaChaPoly_SHA256";
	Handshake *s;

	if (gAppsUptimeMs - s_hs_ms > 60000u) {
		s_hs_ms = gAppsUptimeMs;
		s_hs_n = 0;
	}
	if (s_hs_n >= 10)
		return 0;
	s_hs_n++;
	s = take(W->hs, id);
	s->on = step;
	memcpy(s->h, NAME, 32);
	memcpy(s->ck, NAME, 32);
	s->mix(0, 0);                               // an empty prologue
	random32(s->e);
	(void)CRYPT_X25519(&W->c, s->ep, s->e, 0);
	return s;
}

void greet(const uint8_t *id)            // ours to begin
{
	Handshake *s = hands(id, 1);

	if (!s)
		return;
	s->mix(s->ep, 32);
	s->mix(0, 0);                               // the payload: none
	memcpy(W->out + 30, s->ep, 32);
	(void)direct(T_HANDS, id, 32);
	s_dirty = true;
}

static bool right_key(const uint8_t *key, const uint8_t *id)
{
	uint8_t h[32];

	CRYPT_Sha256(h, key, 32, 0, 0);
	return same(h, id, 8);
}

static void agreed(Handshake *s, const uint8_t *key, bool began)
{
	Chat *c = take(W->chat, s->id);

	CRYPT_Sha256(c->print, key, 32, 0, 0);
	derive(s->ck, 0, 0, began ? c->tx : c->rx, began ? c->rx : c->tx);
	for (int i = 0; i < s_msgs; i++)            // what went into an older chat and wasn't answered: again
		if (W->msg[i].kind == M_SENT && same(W->msg[i].id, s->id, 8))
			W->msg[i].kind = M_WAIT;
	s->clear();
	s_dirty = true;
}

void shake(const uint8_t *id, uint8_t *p, unsigned n)
{
	Handshake *s = hs_of(id);
	uint8_t *o = W->out + 30;
	bool ok = false;

	if (n == 32) {                              // theirs to begin
		if (s && s->on == 1 && compare(W->id, id) < 0)
			return;                             // both did: the lower id stays with it
		s = hands(id, 2);
		if (!s)
			return;
		memcpy(s->re, p, 32);
		s->mix(p, 32);
		s->mix(0, 0);
		memcpy(o, s->ep, 32);
		s->mix(o, 32);
		if (s->dh(s->e, s->re)) {
			memcpy(o + 32, W->noise, 32);
			s->seal(o + 32, 32);
			if (s->dh(W->sk, s->re)) {
				s->seal(o + 80, 0);
				ok = direct(T_HANDS, id, 96);
			}
		}
	} else if (n == 96 && s && s->on == 1) {
		memcpy(s->re, p, 32);
		s->mix(p, 32);
		if (s->dh(s->e, s->re) && s->unseal(p + 32, 32) && right_key(p + 32, id) && s->dh(s->e, p + 32) && s->unseal(p + 80, 0)) {
			memcpy(o, W->noise, 32);
			s->seal(o, 32);
			if (s->dh(W->sk, s->re)) {
				s->seal(o + 48, 0);
				(void)direct(T_HANDS, id, 64);
				agreed(s, p + 32, true);
				return;
			}
		}
	} else if (n == 64 && s && s->on == 2) {
		if (s->unseal(p, 32) && right_key(p, id) && s->dh(s->e, p) && s->unseal(p + 48, 0)) {
			agreed(s, p, false);
			return;
		}
	} else
		return;
	if (!ok) {
		s->clear();
		s_bad++;
	}
}

// kind, then up to two values with their types and lengths (a 0: just the bytes) into the chat
bool Chat::send(uint8_t kind, const char *a, unsigned an, const char *b, unsigned bn)
{
	uint8_t *o = W->out + 30;
	unsigned n = 4;

	for (int i = 0; i < 4; i++)
		o[i] = (uint8_t)(tx_n >> (24 - 8 * i));
	o[n++] = kind;
	if (kind == P_TEXT) {
		o[n++] = 0;
		o[n++] = (uint8_t)an;
	}
	memcpy(o + n, a, an);
	n += an;
	if (kind == P_TEXT) {
		o[n++] = 1;
		o[n++] = (uint8_t)bn;
		memcpy(o + n, b, bn);
		n += bn;
	}
	CRYPT_Seal(tx, tx_n++, 0, 0, o + 4, n - 4u);
	ms = gAppsUptimeMs;
	return direct(T_SECRET, id, n + 16u);
}

void whisper(const uint8_t *id, uint8_t *p, unsigned n)
{
	Chat *c = chat_of(id);
	const uint8_t *ref = 0, *body = 0;
	unsigned ref_n = 0, body_n = 0;
	Msg *m;
	u32 at = (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];

	if (n < 21)
		return;
	if (!c) {                                   // theirs is from before: a new one
		if (!hs_of(id))
			greet(id);
		return;
	}
	if (c->rx_n > at && (c->rx_n - at > 32u || c->rx_seen >> (c->rx_n - at - 1u) & 1u))
		return;                                 // come already
	if (at == 0xFFFFFFFFu || !CRYPT_Open(c->rx, at, 0, 0, p + 4, n - 20u)) {
		s_bad++;
		return;
	}
	if (at >= c->rx_n) {
		u32 more = at + 1u - c->rx_n;
		c->rx_seen = more > 31u ? 0 : c->rx_seen << more;
		c->rx_n = at + 1u;
	}
	c->rx_seen |= 1u << (c->rx_n - at - 1u);
	c->ms = gAppsUptimeMs;
	n -= 21;
	uint8_t kind = p[4];
	p += 5;
	if (kind == P_GOT || kind == P_READ) {
		for (int i = 0; i < s_msgs; i++) {
			m = &W->msg[i];
			if (m->kind > M_NEW && same(m->id, id, 8) && n == REF && same((const uint8_t *)m->ref, p, REF) && m->kind != M_READ) {
				m->kind = kind == P_GOT ? M_GOT : M_READ;
				s_dirty = true;
			}
		}
		return;
	}
	if (kind == P_TEXT)
		for (unsigned i = 0; i + 2 <= n && i + 2u + p[i + 1] <= n; i += 2u + p[i + 1]) {
			if (p[i] == 0) {
				ref = p + i + 2;
				ref_n = p[i + 1];
			} else if (p[i] == 1) {
				body = p + i + 2;
				body_n = p[i + 1];
			}
		}
	else if (kind == P_FILE || kind == P_FILE_OLD) {
		body = (const uint8_t *)"(A FILE. NOT SHOWN HERE)";
		body_n = 24;
	}
	if (!body)
		return;
	if (ref)                                    // it came. Also when it did before: the word of that was lost
		(void)c->send(P_GOT, (const char *)ref, ref_n, 0, 0);
	if (ref_n != REF)
		ref = 0;
	for (int i = 0; i < s_msgs && ref; i++)
		if (W->msg[i].kind && W->msg[i].kind <= M_NEW && same(W->msg[i].id, id, 8) && same((const uint8_t *)W->msg[i].ref, ref, REF))
			return;
	if ((body_n >= 11 && same(body, (const uint8_t *)"[FAVORITED]", 11)) || (body_n >= 13 && same(body, (const uint8_t *)"[UNFAVORITED]", 13)))
		return;                                 // a note from app to app
	char who[NICK + 1];
	name_of(who, id);
	m = add(who);
	m->kind = M_NEW;
	memcpy(m->id, id, 8);
	if (ref)
		memcpy(m->ref, ref, REF);
	else
		m->kind = M_IN;                         // nobody waits to hear that it was read
	text_of(m->text, body, body_n, SAY);
	APP_Notify();
	RADIO_Beep(1600, 60);
}

// private ones of ours that wait, the oldest first; handshakes nobody answered
void errands()
{
	for (int i = 0; i < HANDS; i++) {
		Handshake *s = &W->hs[i];
		if (s->on && gAppsUptimeMs - s->ms > (s->on == 1 ? 10000u : 20000u))
			s->on = 0;
	}
	for (int i = s_msgs - 1; i >= 0; i--) {
		Msg *m = &W->msg[i];
		Chat *c;
		if (m->kind != M_WAIT)
			continue;
		c = chat_of(m->id);
		if (c) {
			if (!c->send(P_TEXT, m->ref, REF, m->text, long_of(m->text)))
				continue;
			m->kind = M_SENT;
			s_dirty = true;
		} else if (!hs_of(m->id) && linked()) {
			if (m->tries == 3) {
				m->kind = M_FAILED;
				s_dirty = true;
			} else {
				m->tries++;
				greet(m->id);
			}
		}
	}
}

#pragma clang attribute pop

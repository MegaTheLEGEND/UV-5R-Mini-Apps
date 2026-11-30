// BITCHAT: the chat of the Bitchat mesh over Bluetooth LE, by itself: radios with this app and phones with Bitchat find each other,
// everybody reads the public chat, two can have a private one, and the radio passes messages on.
//
// The protocol is the one of permissionlesstech/bitchat (public domain, Unlicense), worked out from its source; the code here is
// ours. The radio is both sides of Bluetooth: it advertises the Bitchat service, and looks for others that do and connects to them;
// up to three links at once. What comes on one goes out on the others (ttl one less), also the kinds it doesn't read itself. Its name and
// messages are signed with Ed25519, with keys made new each time the app opens. Nothing is stored. Others' signatures are checked.
// Private chats are Noise_XX_25519_ChaChaPoly_SHA256, with the marks of what came and was read. The cryptography is the system's
// (driver/crypt.h). No groups, pictures, voice or internet.
#include "app/userapp.h"
#include "app/monitor.h"
#include "app/scratch.h"
#include "bt/bt.h"
#include "driver/crypt.h"
#include "platform/jl_sdk/bt_le.h"
#include "store/name.h"

#define APP_VERSION  "3.0"
#define APP_NEEDS    "CRYPT_Open"            // the system function that tells whether the system is new enough
#define APP_TITLE    "Bitchat"
#define APP_CATEGORY "Bluetooth"

typedef uint32_t u32;
typedef uint64_t u64;

#define TYPED    60                   // characters in a message of ours. A payload of 100 bytes may be compressed by the phone
                                      // before it checks our signature, which would then not fit: ours stay below
#define NICK     ((int)NAME_LEN)
#define SAY      160                  // of others', shown
#define MSGS     14
#define PEERS    10
#define LINKS    3
#define OUT      512                  // one of ours
#define CHATS    6                    // private ones at once
#define HANDS    2                    // about to be
#define REF      36                   // a message's own id, as the phones have it
#define FRAGS    2                    // packets in pieces
#define FRAG     700
#define PKT      1280                 // a packet with its padding
#define MTU      517
#define RING     4096u
#define TXQ      1536
#define IN       1024                 // the longest packet taken
#define FAST     24u                  // a connection interval (1.25 ms) below this is too quick for the radio
#define ANN_MS   30000u

enum { OWN = 7 };                    // the colour of what the radio says; the others' are below it
enum { T_ANNOUNCE = 1, T_MESSAGE = 2, T_LEAVE = 3, T_HANDS = 0x10, T_SECRET = 0x11, T_PIECE = 0x20, T_PING = 0x26, T_PONG = 0x27 };
enum { P_TEXT = 1, P_READ = 2, P_GOT = 3, P_FILE_OLD = 9, P_FILE = 0x20 };            // in a private chat
enum { M_ALL, M_IN, M_NEW, M_WAIT, M_SENT, M_GOT, M_READ, M_FAILED };                 // a message: public; private from others; ours
enum { F_TO = 1, F_SIGNED = 2, F_PACKED = 4, F_ROUTE = 8, F_RSR = 16 };

typedef struct { uint8_t id[8], key[32]; char nick[NICK + 1]; u32 ms; } Peer_t;
// id: with whom, if private. ref: what the receipts name
typedef struct { char who[NICK + 1]; uint8_t color, kind, tries, id[8]; char ref[REF], text[SAY + 1]; } Msg_t;
// the next three begin alike: when last used, whether it is (a handshake's step, the pieces of a packet), whose
typedef struct { u32 ms; uint8_t on, id[8]; } Slot_t;
typedef struct { u32 ms; uint8_t on, id[8], tx[32], rx[32], print[32]; u32 tx_n, rx_n, rx_seen; } Chat_t;
// a handshake: step 1 we began, 2 they did. e: our key for this one, re: theirs
typedef struct { u32 ms; uint8_t step, id[8], h[32], ck[32], k[32], e[32], ep[32], re[32]; u32 n; } Hs_t;
typedef struct { u32 ms; uint8_t all, id[8], who[8]; uint16_t got, size, last; uint8_t b[FRAG]; } Frag_t;

// one link. out: we connected to it, and use its GATT server; else it connected to us and uses ours
typedef struct {
	bool     up, out, radio, sub, exec, known;
	uint8_t  stage, asked;            // of finding its characteristic, 0 at the end; how often a slower connection was asked for
	uint8_t  sent;                    // ACL packets, and the controller's word that they are gone
	volatile uint8_t done;
	uint8_t  type, addr[6], id[8];    // id: of who is at the other end
	uint16_t handle, mtu, last, value;   // of its server: the service's last handle, the characteristic's value
	u32      since, tx_ms, in_ms;
	uint16_t l2_n, in_n, tx_n, tx_at, tx_left;   // tx_left: of the frame that has started
	uint8_t  l2[MTU + 8];             // the L2CAP frame coming in
	uint8_t  in[IN];                  // the Bitchat packet coming in
	uint8_t  txq[TXQ];                // L2CAP frames going out, one after another
} Link_t;
typedef struct { uint8_t addr[6]; u32 until; } Bar_t;   // not to connect to for a while

typedef struct {
	// from the controller, in its order: length, kind, connection handle (2), bytes
	volatile uint16_t ring_w, ring_r;
	volatile bool lost;
	Link_t  *links;
	uint8_t  ring[RING];
	uint8_t  in[PKT];                 // the Bitchat packet being read
	uint16_t in_n;
	uint8_t  out[OUT];
	uint8_t  plain[1024];             // unpacked
	union {                           // never both at once
		Crypt_t c;
		struct {                  // unpacking
			uint16_t count[2][16], symbol[2][288];
			uint8_t  lengths[320];
			uint16_t offs[16];
		};
	};
	// ours
	uint8_t  pool[32], secret[64], pub[32], sk[32], noise[32], id[8];   // sk, noise: of the private chats, noise the public one
	Chat_t   chat[CHATS];
	Hs_t     hs[HANDS];
	Frag_t   frag[FRAGS];
	uint8_t  with[8];                 // whose private chat is open
	// chat
	Peer_t   peer[PEERS];
	Msg_t    msg[MSGS];               // newest first
	u32      seen[24];                // shown already
	u32      passed[64];              // come already
	Bar_t    bar[6];
	char     edit[TYPED + 1];
} Work_t;
_Static_assert(sizeof(Work_t) <= SCRATCH_LEN, "too much RAM");

enum { V_CHAT, V_WRITE, V_NICK, V_PEERS, V_PRIV, V_KEYS };
static Work_t     *W;
static Link_t     *L, *s_l;                   // all of them; the one at work
static TextEntry_t s_te;
static uint8_t     s_view, s_back, s_sel, s_peers, s_msgs, s_seen, s_passed, s_bar, s_scroll, s_colors, s_hs_n;
static bool        s_dirty, s_full;
static bool        s_adv, s_scan;             // advertising, looking
static uint8_t     s_try;                     // connecting to s_want; 2: called off
static uint8_t     s_want[7], s_want_radio;   // its address type and address, least significant first
static uint16_t    s_bad;
static u32         s_ann, s_next, s_try_ms, s_hs_ms, s_refs;
static u64         s_last;
static u64         s_time;                    // ms since 1970 at s_time_at: the latest anybody said, or when this was written
static u32         s_time_at;
#define WRITTEN    1795996800000u             // 2026-11-30: the radio has no clock, and radios alone need no right one
static const char *s_note;
static bool        s_runs, s_ends;            // in the background; not to be

// from here on small rather than fast
#pragma clang attribute push(__attribute__((minsize)), apply_to = function)

// ------------------------------------------------------------------ unpacking (deflate)

typedef struct { const uint8_t *p; unsigned n, at, bit; uint8_t *out; unsigned len, max; bool bad; } Inf_t;

static unsigned bits(Inf_t *f, unsigned n)
{
	unsigned v = 0;

	for (unsigned i = 0; i < n; i++) {
		if (f->at >= f->n) {
			f->bad = true;
			return 0;
		}
		v |= (unsigned)(f->p[f->at] >> f->bit & 1) << i;
		if (++f->bit == 8) {
			f->bit = 0;
			f->at++;
		}
	}
	return v;
}

static void codes(int t, const uint8_t *len, unsigned n)
{
	uint16_t *c = W->count[t];

	for (int i = 0; i < 16; i++)
		c[i] = 0;
	for (unsigned i = 0; i < n; i++)
		c[len[i]]++;
	c[0] = 0;
	W->offs[1] = 0;
	for (int i = 1; i < 15; i++)
		W->offs[i + 1] = (uint16_t)(W->offs[i] + c[i]);
	for (unsigned i = 0; i < n; i++)
		if (len[i])
			W->symbol[t][W->offs[len[i]]++] = (uint16_t)i;
}

static unsigned code(Inf_t *f, int t)
{
	int c = 0, first = 0, at = 0;

	for (int i = 1; i < 16; i++) {
		int n = W->count[t][i];
		c |= (int)bits(f, 1);
		if (c - n < first)
			return W->symbol[t][at + (c - first)];
		at += n;
		first = (first + n) << 1;
		c <<= 1;
		if (f->bad)
			return 256;
	}
	f->bad = true;
	return 256;
}

static void give(Inf_t *f, uint8_t b)
{
	if (f->len >= f->max)
		f->bad = true;
	else
		f->out[f->len++] = b;
}

static void block(Inf_t *f)
{
	static const uint16_t LB[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
	for (;;) {
		unsigned s = code(f, 0);
		if (f->bad || s == 256)
			return;
		if (s < 256) {
			give(f, (uint8_t)s);
			continue;
		}
		s -= 257;
		if (s > 28) {
			f->bad = true;
			return;
		}
		unsigned n = LB[s] + (s < 8 || s == 28 ? 0 : bits(f, (s - 4) / 4)), d = code(f, 1);
		if (d > 29) {
			f->bad = true;
			return;
		}
		d = d < 4 ? d + 1 : (((2u + (d & 1u)) << ((d - 2) / 2)) + 1u + bits(f, (d - 2) / 2));
		if (d > f->len) {
			f->bad = true;
			return;
		}
		while (n-- && !f->bad)
			give(f, f->out[f->len - d]);
	}
}

// what p packs into W->plain: its length, -1: it can't be
static int inflate(const uint8_t *p, unsigned n)
{
	static const uint8_t ORD[] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
	Inf_t f = { p, n, 0, 0, W->plain, 0, sizeof W->plain, false };
	bool last;

	if (n > 2 && (p[0] & 15) == 8 && !((p[0] << 8 | p[1]) % 31))
		f.at = 2;                               // with zlib's two bytes in front
	do {
		last = bits(&f, 1);
		unsigned kind = bits(&f, 2);
		uint8_t *l = W->lengths;
		if (kind == 0) {
			if (f.bit) {
				f.bit = 0;
				f.at++;
			}
			unsigned k = bits(&f, 16);
			(void)bits(&f, 16);
			while (k-- && !f.bad)
				give(&f, (uint8_t)bits(&f, 8));
		} else if (kind == 1) {
			for (int i = 0; i < 288; i++)
				l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
			codes(0, l, 288);
			for (int i = 0; i < 30; i++)
				l[i] = 5;
			codes(1, l, 30);
			block(&f);
		} else if (kind == 2) {
			unsigned nl = bits(&f, 5) + 257, nd = bits(&f, 5) + 1, nc = bits(&f, 4) + 4, i;
			for (i = 0; i < 19; i++)
				l[ORD[i]] = i < nc ? (uint8_t)bits(&f, 3) : 0;
			codes(0, l, 19);
			for (i = 0; i < nl + nd && !f.bad; ) {
				unsigned s = code(&f, 0), k = 1;
				uint8_t v = (uint8_t)s;
				if (s > 15) {
					v = s == 16 && i ? l[i - 1] : 0;
					k = s == 16 ? 3 + bits(&f, 2) : s == 17 ? 3 + bits(&f, 3) : 11 + bits(&f, 7);
				}
				while (k-- && i < nl + nd)
					l[i++] = v;
			}
			codes(0, l, nl);
			codes(1, l + nl, nd);
			block(&f);
		} else
			f.bad = true;
	} while (!last && !f.bad);
	return f.bad ? -1 : (int)f.len;
}

// ------------------------------------------------------------------ Bluetooth: L2CAP and the GATT server

// connectable advertising: flags, the service's UUID, F47B5E2D-4A9E-4C5A-9B3F-8E1D2C3A4B5C, and that this is a radio (company FFFF: none)
static const uint8_t ADV[] = { 2, 0x01, 0x06, 17, 0x07, 0x5C, 0x4B, 0x3A, 0x2C, 0x1D, 0x8E, 0x3F, 0x9B, 0x5A, 0x4C, 0x9E, 0x4A, 0x2D, 0x5E, 0x7B, 0xF4, 5, 0xFF, 0xFF, 0xFF, 'U', 'V' };
#define SERVICE (ADV + 5)
// the characteristic, A1B2C3D4-E5F6-4A5B-8C9D-0E1F2A3B4C5D: anything, to write and to be told about
static const uint8_t CHAR[] = { 0x1C, 6, 0, 0x5D, 0x4C, 0x3B, 0x2A, 0x1F, 0x0E, 0x9D, 0x8C, 0x5B, 0x4A, 0xF6, 0xE5, 0xD4, 0xC3, 0xB2, 0xA1 };
static const uint8_t GAP[] = { 0x00, 0x18 }, NAME_CH[] = { 0x02, 3, 0, 0x00, 0x2A };
#define H_VALUE 6
#define H_CCCD  7
static const struct { uint16_t type; uint8_t len; const uint8_t *data; } DB[] = {      // handles 1 and up
	{ 0x2800, 2, GAP }, { 0x2803, 5, NAME_CH }, { 0x2A00, 0, (const uint8_t *)gRadioName },
	{ 0x2800, 16, SERVICE }, { 0x2803, 19, CHAR }, { 0, 0, 0 }, { 0x2902, 0, 0 },
};
#define ROWS ((int)(sizeof DB / sizeof DB[0]))
static unsigned len_of(int h)                 // of handle h's value; the radio's name is as long as it is
{
	unsigned n = DB[h - 1].len;

	if (DB[h - 1].type == 0x2A00)
		while (gRadioName[n])
			n++;
	return n;
}

enum { K_MORE, K_FIRST, K_UP, K_DOWN, K_FAILED, K_RATE };

// inside the controller: keep it. Events have 64 bytes that data can't take
static void put(uint8_t kind, const uint8_t *handle, const uint8_t *p, unsigned n)
{
	Work_t *W = gBtRaw.own;                     // in the background the app's own variables are away
	uint16_t w = W->ring_w;
	uint8_t h[4] = { (uint8_t)n, kind, handle[0], handle[1] & 0x0Fu };

	if ((uint16_t)(w - W->ring_r) + n + 4u + (kind <= K_FIRST ? 64u : 0u) > RING) {
		W->lost = true;
		return;
	}
	for (unsigned i = 0; i < n + 4u; i++)
		W->ring[w++ & (RING - 1u)] = i < 4 ? h[i] : p[i - 4];
	W->ring_w = w;
}

static bool acl(const uint8_t *p, uint16_t size)
{
	unsigned n = size < 4 ? 0 : (unsigned)(p[2] | p[3] << 8);

	if (n && n + 4u <= size && n < 256)
		put((p[1] & 0x30u) != 0x10u ? K_FIRST : K_MORE, p, p + 4, n);
	return true;
}

static Link_t *link_of(unsigned handle)
{
	for (int i = 0; i < LINKS; i++)
		if (L[i].up && L[i].handle == handle)
			return &L[i];
	return 0;
}

static bool evt(const uint8_t *p, uint16_t n)
{
	if (p[0] == 0x13)                           // packets that are gone
		for (int i = 0; i < p[2] && 7 + 4 * i <= n; i++) {
			const uint8_t *e = p + 3 + 4 * i;
			for (Link_t *l = ((Work_t *)gBtRaw.own)->links, *z = l + LINKS; l < z; l++)
				if (l->up && l->handle == (unsigned)(e[0] | (e[1] & 15) << 8))
					l->done = (uint8_t)(l->done + e[2]);
		}
	else if (p[0] == 0x05 && n >= 6)
		put(K_DOWN, p + 3, p, 0);
	else if (p[0] == 0x3E && n >= 14 && p[2] == 1)   // role, its address
		put(p[3] ? K_FAILED : K_UP, p + 4, p + 6, 8);
	else if (p[0] == 0x3E && n >= 8 && p[2] == 3 && !p[3])
		put(K_RATE, p + 4, p + 6, 2);
	else
		return false;
	return true;
}

static uint8_t *frame(uint16_t cid, unsigned n)                 // room on s_l for one to go out; 0: none
{
	Link_t *l = s_l;
	uint8_t *f;

	if (l->tx_n + n + 4u > TXQ) {                               // what is gone makes room
		for (unsigned i = l->tx_at; i < l->tx_n; i++)
			l->txq[i - l->tx_at] = l->txq[i];
		l->tx_n = (uint16_t)(l->tx_n - l->tx_at);
		l->tx_at = 0;
	}
	if (l->tx_n + n + 4u > TXQ)
		return 0;
	f = l->txq + l->tx_n;
	f[0] = (uint8_t)n;
	f[1] = (uint8_t)(n >> 8);
	f[2] = (uint8_t)cid;
	f[3] = 0;
	l->tx_n = (uint16_t)(l->tx_n + n + 4u);
	return f + 4;
}

static void pump(void)                                          // every link; the controller has 8 places
{
	static uint8_t b[31];
	int all = 0;

	for (int i = 0; i < LINKS; i++)
		if (L[i].up)
			all += (uint8_t)(L[i].sent - L[i].done);
	for (Link_t *l = L; l < L + LINKS; l++)
		while (l->up && l->tx_at < l->tx_n) {
			const uint8_t *f = l->txq + l->tx_at;
			bool first = !l->tx_left;
			uint16_t left = first ? (uint16_t)(4 + (f[0] | f[1] << 8)) : l->tx_left, n = left > 27 ? 27 : left;
			if (all >= 7 || (uint8_t)(l->sent - l->done) >= 4) {
				if ((uint8_t)(l->sent - l->done) && gAppsUptimeMs - l->tx_ms > 1000u) {
					l->done++;                  // its word never came: don't wait for ever
					all--;
				}
				break;
			}
			b[0] = (uint8_t)l->handle;
			b[1] = (uint8_t)(l->handle >> 8 | (first ? 0 : 0x10));
			b[2] = (uint8_t)n;
			b[3] = 0;
			memcpy(b + 4, f, n);
			l->sent++;
			all++;
			l->tx_ms = gAppsUptimeMs;
			le_hci_send_acl_packet(b, (uint16_t)(n + 4));
			l->tx_at = (uint16_t)(l->tx_at + n);
			l->tx_left = (uint16_t)(left - n);
		}
}

static void slower(void)                                        // the side that connected sets the rate: ask it
{
	static const uint8_t ASK[12] = { 0x12, 1, 8, 0, FAST, 0, 40, 0, 0, 0, 0x90, 1 };
	uint8_t *f;

	if (!s_l->out && s_l->asked < 3 && (f = frame(5, 12)) != 0) {
		memcpy(f, ASK, 12);
		f[1] = ++s_l->asked;
	}
}

static void bar(const uint8_t *addr, u32 ms)
{
	Bar_t *b = &W->bar[s_bar++ % (sizeof W->bar / sizeof W->bar[0])];

	memcpy(b->addr, addr, 6);
	b->until = gAppsUptimeMs + ms;
}

static void answer(const uint8_t *p, unsigned n)
{
	uint8_t *f = frame(4, n);

	if (f)
		memcpy(f, p, n);
}

static void refuse(uint8_t op, uint16_t h, uint8_t why)
{
	uint8_t e[5] = { 1, op, (uint8_t)h, (uint8_t)(h >> 8), why };
	answer(e, 5);
}

static void packet(void);
static int whole(const uint8_t *p, unsigned n);
static bool same(const uint8_t *a, const uint8_t *b, unsigned n);

// bytes written to the characteristic: packets, whole or in pieces
static void written(const uint8_t *p, unsigned n)
{
	int want;

	Link_t *l = s_l;
	if (l->in_n && gAppsUptimeMs - l->in_ms > 4000u)
		l->in_n = 0;
	if (n > IN - l->in_n)                       // more than any packet: padding
		n = IN - l->in_n;
	memcpy(l->in + l->in_n, p, n);
	l->in_n = (uint16_t)(l->in_n + n);
	l->in_ms = gAppsUptimeMs;
	want = whole(l->in, l->in_n);
	if (want < 0) {
		l->in_n = 0;
		s_bad++;
	} else if (want && l->in_n >= want) {
		memcpy(W->in, l->in, (unsigned)want);   // what follows is padding
		W->in_n = (uint16_t)want;
		l->in_n = 0;
		packet();
	}
}

// ---- their server: one question after another until its characteristic is found
enum { S_READY, S_MTU, S_SERVICE, S_CHAR, S_CCCD, S_ON };

static void ask(uint8_t stage, uint8_t op, uint16_t a, uint16_t b, const uint8_t *more, unsigned n)
{
	uint8_t o[23] = { op, (uint8_t)a, (uint8_t)(a >> 8), (uint8_t)b, (uint8_t)(b >> 8) };

	s_l->stage = stage;
	memcpy(o + 5, more, n);
	answer(o, (stage == S_MTU ? 3u : 5u) + n);
}

static const uint8_t CHARS[] = { 0x03, 0x28 };
static void found(const uint8_t *p, unsigned n)
{
	Link_t *l = s_l;
	uint8_t st = l->stage;
	uint16_t a = n >= 3 ? (uint16_t)(p[1] | p[2] << 8) : 0, b = n >= 5 ? (uint16_t)(p[3] | p[4] << 8) : 0;

	if (st == S_MTU && (p[0] == 3 || p[0] == 1)) {
		if (p[0] == 3)
			l->mtu = a < 23 ? 23 : a > MTU ? MTU : a;
		uint8_t q[18] = { 0x00, 0x28 };
		memcpy(q + 2, SERVICE, 16);
		ask(S_SERVICE, 0x06, 1, 0xFFFF, q, 18);
	} else if (st == S_SERVICE && p[0] == 7 && n >= 5) {
		l->last = b;
		ask(S_CHAR, 0x08, a, b, CHARS, 2);
	} else if (st == S_CHAR && p[0] == 9 && n >= 9 && p[1] >= 7) {
		uint16_t h = 0;
		for (unsigned i = 2; i + p[1] <= n; i += p[1]) {
			h = (uint16_t)(p[i] | p[i + 1] << 8);
			bool is = p[1] == 21;
			for (int k = 0; is && k < 16; k++)
				is = p[i + 5 + k] == CHAR[3 + k];
			if (is) {
				l->value = (uint16_t)(p[i + 3] | p[i + 4] << 8);
				ask(S_CCCD, 0x04, (uint16_t)(l->value + 1u), l->last, p, 0);
				return;
			}
		}
		if (h < l->last)
			ask(S_CHAR, 0x08, (uint16_t)(h + 1u), l->last, CHARS, 2);
		else
			l->since = gAppsUptimeMs - 60000u;  // it hasn't it
	} else if (st == S_CCCD && p[0] == 5 && n >= 6 && p[1] == 1) {
		uint16_t h = 0;
		for (unsigned i = 2; i + 4 <= n; i += 4) {
			h = (uint16_t)(p[i] | p[i + 1] << 8);
			if (p[i + 2] == 0x02 && p[i + 3] == 0x29) {
				ask(S_ON, 0x12, h, 1, p, 0);
				return;
			}
		}
		if (h && h < l->last)
			ask(S_CCCD, 0x04, (uint16_t)(h + 1u), l->last, p, 0);
		else
			l->since = gAppsUptimeMs - 60000u;
	} else if (st == S_ON && p[0] == 0x13) {
		l->stage = S_READY;
		l->sub = true;
		s_ann = gAppsUptimeMs;
		s_dirty = true;
	} else if (p[0] == 1)
		l->since = gAppsUptimeMs - 60000u;
}

static void att(const uint8_t *p, unsigned n)
{
	uint8_t o[26], op = p[0];
	uint16_t a = n >= 3 ? (uint16_t)(p[1] | p[2] << 8) : 0, b = n >= 5 ? (uint16_t)(p[3] | p[4] << 8) : 0;
	unsigned k = 0;

	if (op == 0x02 && n >= 3) {                 // MTU
		s_l->mtu = a < 23 ? 23 : a > MTU ? MTU : a;
		o[0] = 3;
		o[1] = (uint8_t)MTU;
		o[2] = MTU >> 8;
		answer(o, 3);
	} else if (op == 0x04 && n >= 5) {          // the types of handles a to b: of one kind of UUID
		for (int h = a ? a : 1; h <= b && h <= ROWS && k + 18 <= 22; h++) {
			bool is = h == H_VALUE;
			if (k && is != (o[1] == 2))
				break;
			o[0] = 5;
			o[1] = is ? 2 : 1;
			o[2 + k++] = (uint8_t)h;
			o[2 + k++] = 0;
			if (is) {
				memcpy(o + 2 + k, CHAR + 3, 16);
				k += 16;
				break;
			}
			o[2 + k++] = (uint8_t)DB[h - 1].type;
			o[2 + k++] = (uint8_t)(DB[h - 1].type >> 8);
			if (k >= 20)
				break;
		}
		if (k)
			answer(o, 2 + k);
		else
			refuse(op, a, 0x0A);
	} else if ((op == 0x10 || op == 0x08) && n >= 7) {   // services or characteristics (or a value by its type)
		uint16_t type = (uint16_t)(p[5] | p[6] << 8);
		int h = a ? a : 1;
		if (n == 7)
			for (; h <= b && h <= ROWS; h++)
				if (DB[h - 1].type == type)
					break;
		if (n != 7 || h > b || h > ROWS || (op == 0x10 && type != 0x2800))
			refuse(op, a, 0x0A);
		else {
			unsigned len = len_of(h);
			o[0] = op + 1;
			o[2] = (uint8_t)h;
			o[3] = 0;
			if (op == 0x10) {
				o[4] = h == 1 ? 3 : ROWS;
				o[5] = 0;
				k = 2;
			}
			if (len > 22u - 4u - k)                 // the 128 bit characteristic is 21: it fits
				len = DB[h - 1].type == 0x2803 ? len : 22u - 4u - k;
			o[1] = (uint8_t)(2 + k + len);
			if (DB[h - 1].data)
				memcpy(o + 4 + k, DB[h - 1].data, len);
			answer(o, 4 + k + len);
		}
	} else if (op == 0x06 && n >= 7) {          // the service with this UUID
		unsigned len = n - 7;
		int h = a ? a : 1;
		for (; h <= b && h <= ROWS; h++) {
			unsigned i = 0;
			if (DB[h - 1].type != 0x2800 || (p[5] | p[6] << 8) != 0x2800 || DB[h - 1].len != len)
				continue;
			while (i < len && p[7 + i] == DB[h - 1].data[i])
				i++;
			if (i == len)
				break;
		}
		if (h <= b && h <= ROWS) {
			o[0] = 7;
			o[1] = (uint8_t)h;
			o[2] = 0;
			o[3] = h == 1 ? 3 : ROWS;
			o[4] = 0;
			answer(o, 5);
		} else
			refuse(op, a, 0x0A);
	} else if ((op == 0x0A && n >= 3) || (op == 0x0C && n >= 5)) {  // read
		unsigned at = op == 0x0C ? b : 0;
		if (!a || a > ROWS)
			refuse(op, a, 0x01);
		else {
			unsigned len = a == H_CCCD ? 2 : len_of(a);
			o[0] = op + 1;
			o[1] = s_l->sub;
			o[2] = 0;
			if (a != H_CCCD && at < len)
				memcpy(o + 1, DB[a - 1].data + at, len - at);
			answer(o, 1 + (at < len ? len - at : 0));
		}
	} else if ((op == 0x12 || op == 0x52) && n >= 3) {   // write
		if (a == H_CCCD && n >= 4) {
			s_l->sub = p[3] & 1;
			s_ann = gAppsUptimeMs;
			s_dirty = true;
		} else if (a != H_VALUE) {
			if (op == 0x12)
				refuse(op, a, 0x03);
			return;
		}
		if (op == 0x12) {
			o[0] = 0x13;
			answer(o, 1);
		}
		if (a == H_VALUE)
			written(p + 3, n - 3);
	} else if (op == 0x16 && n >= 5) {          // a long write, in pieces
		if (a != H_VALUE || b + n - 5u > IN) {
			refuse(op, a, a != H_VALUE ? 0x03 : 0x09);
			return;
		}
		if (!b && !s_l->exec)
			s_l->in_n = 0;
		s_l->exec = true;
		memcpy(s_l->in + b, p + 5, n - 5u);
		if (b + n - 5u > s_l->in_n)
			s_l->in_n = (uint16_t)(b + n - 5u);
		s_l->in_ms = gAppsUptimeMs;
		uint8_t *f = frame(4, n);
		if (f) {
			memcpy(f, p, n);
			f[0] = 0x17;
		}
	} else if (op == 0x18 && n >= 2) {
		o[0] = 0x19;
		answer(o, 1);
		if (s_l->exec && p[1] == 1)
			written(s_l->in, 0);                // all there: see what it is
		else
			s_l->in_n = 0;
		s_l->exec = false;
	} else if (op == 0x1B && n > 3) {           // told, by theirs
		if (a == s_l->value)
			written(p + 3, n - 3);
	} else if (op == 0x1D && n > 3) {
		o[0] = 0x1E;
		answer(o, 1);
		if (a == s_l->value)
			written(p + 3, n - 3);
	} else if (op & 1 || op == 0x1E) {          // an answer
		if (s_l->stage)
			found(p, n);
	} else if (!(op & 0x40))
		refuse(op, 0, 0x06);
}

static void l2cap(const uint8_t *p, unsigned n)
{
	uint16_t cid = (uint16_t)(p[2] | p[3] << 8);
	uint8_t *f;

	p += 4;
	if (!n)
		return;
	if (cid == 4)
		att(p, n);
	else if (cid == 6 && p[0] == 1 && (f = frame(6, 2)) != 0) {   // pairing isn't needed and isn't offered
		f[0] = 5;
		f[1] = 5;
	} else if (cid == 5 && n >= 4 && !(p[0] & 1) && p[0] != 0x0A && (f = frame(5, 6)) != 0) {  // a request we don't know
		f[0] = 1;
		f[1] = p[1];
		f[2] = 2;
		f[3] = f[4] = f[5] = 0;
	}
}

static void off(Link_t *l, u32 ms)              // the link goes, and isn't made again for a while
{
	if (l->out)
		bar(l->addr, ms);
	ll_hci_disconnect(l->handle, 0x13);
}

static void arrived(unsigned handle, const uint8_t *d)
{
	Link_t *l = L;

	if (!d[0])
		s_try = 0;
	else
		s_adv = false;                          // it ends with a connection
	while (l < L + LINKS && l->up)
		l++;
	if (l == L + LINKS) {
		ll_hci_disconnect((uint16_t)handle, 0x13);
		return;
	}
	memset(l, 0, sizeof *l);
	l->handle = (uint16_t)handle;
	l->out = !d[0];
	l->radio = l->out && s_want_radio;
	l->type = d[1];
	memcpy(l->addr, d + 2, 6);
	l->mtu = 23;
	l->since = gAppsUptimeMs;
	l->up = true;
	s_l = l;
	if (l->out)
		ask(S_MTU, 0x02, MTU, 0, d, 0);
	else
		slower();
	s_dirty = true;
}

static void receive(void)
{
	uint8_t d[8];

	while (W->ring_r != W->ring_w) {
		uint16_t r = W->ring_r;
		unsigned n = W->ring[r & (RING - 1u)], kind = W->ring[(r + 1u) & (RING - 1u)];
		unsigned handle = W->ring[(r + 2u) & (RING - 1u)] | (unsigned)W->ring[(r + 3u) & (RING - 1u)] << 8;
		Link_t *l = s_l = link_of(handle);
		r = (uint16_t)(r + 4u);
		if (kind > K_FIRST)
			for (unsigned i = 0; i < n && i < 8; i++)
				d[i] = W->ring[(r + i) & (RING - 1u)];
		else if (l) {
			if (kind == K_FIRST)
				l->l2_n = 0;
			if ((kind != K_FIRST && !l->l2_n) || l->l2_n + n > sizeof l->l2)   // of a frame that was dropped, or too long
				l->l2_n = 0;
			else
				for (unsigned i = 0; i < n; i++)
					l->l2[l->l2_n++] = W->ring[(r + i) & (RING - 1u)];
		}
		W->ring_r = (uint16_t)(r + n);
		if (kind == K_UP)
			arrived(handle, d);
		else if (kind == K_FAILED)
			s_try = 0;
		else if (l && kind == K_DOWN) {
			if (l->out && !l->sub)
				bar(l->addr, 30000);
			l->up = false;
			s_dirty = true;
		} else if (l && kind == K_RATE) {
			if ((d[0] | d[1] << 8) < (int)FAST)
				slower();
		} else if (l && kind <= K_FIRST && l->l2_n >= 4) {
			unsigned want = 4u + (unsigned)(l->l2[0] | l->l2[1] << 8);
			if (l->l2_n >= want) {
				l->l2_n = 0;
				l2cap(l->l2, want - 4u);
				pump();
			}
		}
	}
	if (W->lost) {
		W->lost = false;
		for (int i = 0; i < LINKS; i++)
			L[i].l2_n = 0;
		s_bad++;
	}
}

// looks for others, connects to them, keeps itself to be found
static void search(void)
{
	BT_LeReport_t r;
	int n = 0, out = 0;

	for (Link_t *l = L; l < L + LINKS; l++)
		if (l->up) {
			n++;
			out += l->out;
			// 15 s to find what is wanted, or for the other one to ask to be told
			if (!l->sub && (int32_t)(gAppsUptimeMs - l->since) > 15000) {
				off(l, 120000);
				l->since = gAppsUptimeMs;
			}
		}
	gBtRaw.links = (uint8_t)n;
	if (n < LINKS && !s_adv) {
		BT_Raw(true);
		s_adv = true;
	}
	if (s_try) {
		if (gAppsUptimeMs - s_try_ms > 6000u) { // nobody there: its failure comes as an event
			if (s_try == 1) {
				ll_hci_create_conn_cancel();
				bar(s_want + 1, 30000);
				s_try = 2;
				s_try_ms += 2000u;
			} else                              // no event came: never mind
				s_try = 0;
		}
		return;
	}
	// alone: all the time. With links: four seconds in sixteen, so that they have their turn
	bool want = n < LINKS && out < 2 && (int32_t)(gAppsUptimeMs - s_next) >= 0 && (!n || (gAppsUptimeMs & 0x3FFFu) < 0x1000u);
	if (want != s_scan) {
		if (want)
			want = BT_LeScanStart(false);
		else
			BT_LeScanStop();
		s_scan = want;
	}
	while (s_scan && BT_LePoll(&r)) {
		bool is = false, radio = false, no = r.type != BT_ADV_IND;
		uint8_t a[6];
		for (unsigned i = 0; i + 1u < r.len && r.data[i] && i + r.data[i] < r.len; i += 1u + r.data[i]) {
			const uint8_t *e = r.data + i;
			if (e[0] >= 17 && (e[1] == 6 || e[1] == 7))
				is = is || same(e + 2, SERVICE, 16);
			if (e[0] == ADV[21] && same(e + 1, ADV + 22, 5))
				radio = true;
		}
		for (int i = 0; i < 6; i++)
			a[i] = r.addr[5 - i];
		for (Link_t *l = L; l < L + LINKS; l++)
			no = no || (l->up && same(l->addr, a, 6));
		for (unsigned i = 0; i < sizeof W->bar / sizeof W->bar[0]; i++)
			no = no || (same(W->bar[i].addr, a, 6) && (int32_t)(W->bar[i].until - gAppsUptimeMs) > 0);
		if (!is || no)
			continue;
		static const uint8_t HOW[6] = { 36, 0, 0, 0, 0x90, 1 };   // 45 ms, 4 s
		BT_LeScanStop();
		s_scan = false;
		s_want[0] = r.addr_type;
		memcpy(s_want + 1, a, 6);
		s_want_radio = radio;
		s_try = 1;
		s_try_ms = gAppsUptimeMs;
		s_next = gAppsUptimeMs + 1000u + (u32)Random(2000);
		(void)ll_hci_create_conn(HOW, s_want);
		s_dirty = true;
	}
}

// ------------------------------------------------------------------ Bitchat packets

static unsigned header(const uint8_t *p) { return p[0] == 2 ? 24u : 22u; }   // with the sender

// a packet's length from its first n bytes, 0: not known yet, -1: none of ours
static int whole(const uint8_t *p, unsigned n)
{
	u32 len, add;

	if (n && p[0] != 1 && p[0] != 2)
		return -1;
	if (n < 22 || n < header(p))
		return 0;
	len = p[0] == 2 ? (u32)p[12] << 24 | (u32)p[13] << 16 | (u32)p[14] << 8 | p[15] : (u32)p[12] << 8 | p[13];
	add = header(p) + (p[11] & F_TO ? 8 : 0) + (p[11] & F_SIGNED ? 64 : 0);
	if (p[0] == 2 && p[11] & F_ROUTE) {
		unsigned at = header(p) + (p[11] & F_TO ? 8 : 0);
		if (n <= at)
			return 0;
		add += 1u + 8u * p[at];
	}
	return len > PKT - 256u || len + add > PKT - 256u ? -1 : (int)(len + add);
}

static u64 stamp(const uint8_t *p)
{
	u64 v = 0;

	for (int i = 0; i < 8; i++)
		v = v << 8 | p[3 + i];
	return v;
}

static unsigned long_of(const char *s);
static u64 now(void) { return s_time + (gAppsUptimeMs - s_time_at); }

// what is signed: the packet without its signature, the ttl 0, padded to the next 256 bytes
static unsigned to_sign(uint8_t *p, unsigned n)
{
	unsigned to = (n + 255u) / 256u * 256u;

	p[2] = 0;
	p[11] &= (uint8_t)~(F_SIGNED | F_RSR);
	memset(p + n, (int)(to - n), to - n);
	return to;
}

static bool same(const uint8_t *a, const uint8_t *b, unsigned n)
{
	while (n && *a == *b) {
		a++;
		b++;
		n--;
	}
	return !n;
}

static Peer_t *find(const uint8_t *id)
{
	for (int i = 0; i < s_peers; i++)
		if (same(W->peer[i].id, id, 8))
			return &W->peer[i];
	return 0;
}

static void text_of(char *to, const uint8_t *p, unsigned n, unsigned max)
{
	unsigned k = 0;

	for (unsigned i = 0; i < n && k < max; i++)
		if (p[i] < 0x80u)
			to[k++] = p[i] < ' ' ? ' ' : (char)p[i];
		else if (p[i] >= 0xC0u)                 // a letter the radio doesn't have
			to[k++] = '?';
	to[k] = 0;
}

static Msg_t *add(const char *who)
{
	for (int i = MSGS - 1; i; i--)
		W->msg[i] = W->msg[i - 1];
	if (s_msgs < MSGS)
		s_msgs++;
	memset(&W->msg[0], 0, sizeof W->msg[0]);
	Put(W->msg[0].who, who);
	int c = -1;                                 // a colour of their own, the same for all they say
	for (int i = 1; i < s_msgs && c < 0; i++)
		if (W->msg[i].kind <= M_NEW && same((const uint8_t *)W->msg[i].who, (const uint8_t *)who, long_of(who) + 1u))
			c = W->msg[i].color;
	W->msg[0].color = (uint8_t)(c < 0 ? s_colors++ % OWN : c);
	s_scroll = 0;
	s_dirty = true;
	return &W->msg[0];
}

static int memcmp_(const uint8_t *a, const uint8_t *b)
{
	for (int i = 0; i < 8; i++)
		if (a[i] != b[i])
			return a[i] - b[i];
	return 0;
}

static void announced(const uint8_t *p, unsigned n, const uint8_t *id, u64 at, uint8_t *pkt, unsigned len, const uint8_t *sig, uint8_t ttl)
{
	const uint8_t *nick = 0, *noise = 0, *key = 0;
	unsigned nick_n = 0;
	uint8_t h[32];
	Peer_t *e;

	for (unsigned i = 0; i + 2 <= n; i += 2u + p[i + 1]) {
		if (i + 2u + p[i + 1] > n)
			return;
		if (p[i] == 1) {
			nick = p + i + 2;
			nick_n = p[i + 1];
		} else if (p[i] == 2 && p[i + 1] == 32)
			noise = p + i + 2;
		else if (p[i] == 3 && p[i + 1] == 32)
			key = p + i + 2;
	}
	if (!nick || !noise || !key || !sig)
		return;
	CRYPT_Sha256(h, noise, 32, 0, 0);
	e = find(id);
	if (!same(h, id, 8) || (e && !same(e->key, key, 32)) || !CRYPT_EdCheck(&W->c, pkt, to_sign(pkt, len), sig, key)) {
		s_bad++;
		return;
	}
	if (at > now()) {                           // the radio has no clock: the latest anybody says
		if (at > now() + 60000u)                // who we are, again: phones don't take what is old
			s_ann = gAppsUptimeMs;
		s_time = at;
		s_time_at = gAppsUptimeMs;
	}
	if (ttl == 7) {                             // it is at the other end of this link
		memcpy(s_l->id, id, 8);
		s_l->known = true;
		for (Link_t *l = L; l < L + LINKS; l++)
			if (l != s_l && l->up && l->known && same(l->id, id, 8)) {   // twice: one is enough
				Link_t *o = s_l->out ? s_l : l;
				// two radios: the one with the lower id takes its own back, or both would
				if (o->out && !(o->radio && memcmp_(W->id, id) > 0))
					off(o, 300000);
				break;
			}
	}
	if (!e) {
		if (s_peers == PEERS) {                 // the one longest here goes
			for (int i = 1; i < PEERS; i++)
				W->peer[i - 1] = W->peer[i];
			s_peers--;
		}
		e = &W->peer[s_peers++];
		memcpy(e->id, id, 8);
		memcpy(e->key, key, 32);
		s_ann = gAppsUptimeMs;                  // say who we are
	}
	e->ms = gAppsUptimeMs;
	text_of(e->nick, nick, nick_n, NICK);
	s_dirty = true;
}

// a packet to the other end of s_l, in as many pieces as it takes
static bool tell(const uint8_t *p, unsigned size)
{
	Link_t *l = s_l;
	unsigned piece = l->mtu - 3u;

	if (!l->up || !l->sub || (unsigned)(l->tx_n - l->tx_at) + size + 7u * (size / piece + 1u) > TXQ)
		return false;
	for (unsigned i = 0; i < size; i += piece) {
		unsigned k = size - i < piece ? size - i : piece;
		uint16_t h = l->out ? l->value : H_VALUE;
		uint8_t *f = frame(4, 3u + k);
		if (!f)
			return false;
		f[0] = l->out ? 0x52 : 0x1B;            // written, or told
		f[1] = (uint8_t)h;
		f[2] = (uint8_t)(h >> 8);
		memcpy(f + 3, p + i, k);
	}
	return true;
}

static bool linked(void)
{
	for (int i = 0; i < LINKS; i++)
		if (L[i].up && L[i].sub)
			return true;
	return false;
}

// the start of a packet of ours
static void head(uint8_t type, unsigned n)
{
	uint8_t *p = W->out;
	u64 t = now();

	if (t <= s_last)                            // never the same time twice
		t = s_last + 1u;
	s_last = t;
	p[0] = 1;
	p[1] = type;
	p[2] = 7;                                   // ttl
	for (int i = 0; i < 8; i++)
		p[3 + i] = (uint8_t)(t >> (56 - 8 * i));
	p[11] = 0;
	p[12] = (uint8_t)(n >> 8);
	p[13] = (uint8_t)n;
	memcpy(p + 14, W->id, 8);
}

// one of ours for everybody: signed, then to all links
static bool send(uint8_t type, const uint8_t *body, unsigned n)
{
	uint8_t *p = W->out, sig[64];
	unsigned len = 22u + n;
	bool any = false;

	if (!linked())
		return false;
	head(type, n);
	memcpy(p + 22, body, n);
	CRYPT_EdSign(&W->c, p, to_sign(p, len), W->secret, W->pub, sig);
	p[2] = 7;
	p[11] = F_SIGNED;
	memcpy(p + len, sig, 64);
	for (s_l = L; s_l < L + LINKS; s_l++)
		any = tell(p, len + 64u) || any;
	return any;
}

// one of ours for id, its n bytes at W->out + 30: not signed, what is in it is. Filled up to 256 bytes like the phones', where that
// is still one piece: its length says nothing then
static bool direct(uint8_t type, const uint8_t *id, unsigned n)
{
	uint8_t *p = W->out;
	unsigned len = 30u + n;
	bool any = false;
	Link_t *was = s_l;

	head(type, n);
	p[11] = F_TO;
	memcpy(p + 22, id, 8);
	if (len < 256)
		memset(p + len, (int)(256u - len), 256u - len);
	for (s_l = L; s_l < L + LINKS; s_l++)
		any = tell(p, len < 256 && s_l->mtu >= 259 && type != T_PONG ? 256 : len) || any;
	s_l = was;
	return any;
}

static void announce(void)
{
	uint8_t b[2 + NICK + 34 + 34];
	unsigned n = 0;

	while (gRadioName[n]) {
		b[2 + n] = (uint8_t)gRadioName[n];
		n++;
	}
	b[0] = 1;
	b[1] = (uint8_t)n;
	n += 2;
	b[n++] = 2;
	b[n++] = 32;
	memcpy(b + n, W->noise, 32);
	n += 32;
	b[n++] = 3;
	b[n++] = 32;
	memcpy(b + n, W->pub, 32);
	if (send(T_ANNOUNCE, b, n + 32))
		s_ann = gAppsUptimeMs + ANN_MS;
}

// ------------------------------------------------------------------ private chats: Noise XX, as the phones do it

static void random32(uint8_t o[32])             // from the chip's random numbers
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

static void name_of(char *who, const uint8_t *id)
{
	Peer_t *e = find(id);

	if (e)
		Put(who, e->nick);
	else {                                      // its name not heard yet
		UI_FormatHex(who + 1, (u32)id[0] << 8 | id[1], 4);
		who[0] = '?';
	}
}

static __attribute__((noinline)) void *slot(void *of, unsigned size, unsigned n, const uint8_t *id)
{
	uint8_t *p = of;

	for (; n--; p += size)
		if (((Slot_t *)(void *)p)->on && same(((Slot_t *)(void *)p)->id, id, 8))
			return p;
	return 0;
}

// that one, a free one or the oldest, emptied
static __attribute__((noinline)) void *take(void *of, unsigned size, unsigned n, const uint8_t *id)
{
	Slot_t *s = slot(of, size, n, id);

	if (!s) {
		uint8_t *p = of;
		for (s = of; n--; p += size) {
			Slot_t *q = (Slot_t *)(void *)p;
			if (s->on && (!q->on || q->ms - s->ms > 0x7FFFFFFFu))
				s = q;
		}
	}
	memset(s, 0, size);
	s->on = 1;
	s->ms = gAppsUptimeMs;
	memcpy(s->id, id, 8);
	return s;
}
#define SLOTS(a) (a), sizeof (a)[0], sizeof (a) / sizeof (a)[0]
static Chat_t *chat_of(const uint8_t *id) { return slot(SLOTS(W->chat), id); }
static Hs_t *hs_of(const uint8_t *id) { return slot(SLOTS(W->hs), id); }

static void mix(Hs_t *s, const uint8_t *p, unsigned n) { CRYPT_Sha256(s->h, s->h, 32, p, n); }

// the next two keys of ck and something: both outputs
static void derive(const uint8_t ck[32], const uint8_t *p, unsigned n, uint8_t one[32], uint8_t two[32])
{
	uint8_t t[32], c = 1;

	CRYPT_Hmac(t, ck, p, n, 0, 0);
	CRYPT_Hmac(one, t, &c, 1, 0, 0);
	c = 2;
	CRYPT_Hmac(two, t, one, 32, &c, 1);
}

static bool dh(Hs_t *s, const uint8_t *mine, const uint8_t *theirs)
{
	uint8_t x[32];

	if (!CRYPT_X25519(&W->c, x, mine, theirs))
		return false;
	derive(s->ck, x, 32, s->ck, s->k);
	s->n = 0;
	return true;
}

static void seal(Hs_t *s, uint8_t *p, unsigned n)
{
	CRYPT_Seal(s->k, s->n++, s->h, 32, p, n);
	mix(s, p, n + 16u);
}

static bool unseal(Hs_t *s, uint8_t *p, unsigned n)
{
	uint8_t h[32];

	CRYPT_Sha256(h, s->h, 32, p, n + 16u);
	if (!CRYPT_Open(s->k, s->n++, s->h, 32, p, n))
		return false;
	memcpy(s->h, h, 32);
	return true;
}

// a new one with id: not more than 10 a minute, each takes a second
static Hs_t *hands(const uint8_t *id, uint8_t step)
{
	static const char NAME[] = "Noise_XX_25519_ChaChaPoly_SHA256";
	Hs_t *s;

	if (gAppsUptimeMs - s_hs_ms > 60000u) {
		s_hs_ms = gAppsUptimeMs;
		s_hs_n = 0;
	}
	if (s_hs_n >= 10)
		return 0;
	s_hs_n++;
	s = take(SLOTS(W->hs), id);
	s->step = step;
	memcpy(s->h, NAME, 32);
	memcpy(s->ck, NAME, 32);
	mix(s, 0, 0);                               // an empty prologue
	random32(s->e);
	(void)CRYPT_X25519(&W->c, s->ep, s->e, 0);
	return s;
}

static void greet(const uint8_t *id)            // ours to begin
{
	Hs_t *s = hands(id, 1);

	if (!s)
		return;
	mix(s, s->ep, 32);
	mix(s, 0, 0);                               // the payload: none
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

static void agreed(Hs_t *s, const uint8_t *key, bool began)
{
	Chat_t *c = take(SLOTS(W->chat), s->id);

	CRYPT_Sha256(c->print, key, 32, 0, 0);
	derive(s->ck, 0, 0, began ? c->tx : c->rx, began ? c->rx : c->tx);
	for (int i = 0; i < s_msgs; i++)            // what went into an older chat and wasn't answered: again
		if (W->msg[i].kind == M_SENT && same(W->msg[i].id, s->id, 8))
			W->msg[i].kind = M_WAIT;
	memset(s, 0, sizeof *s);
	s_dirty = true;
}

static void shake(const uint8_t *id, uint8_t *p, unsigned n)
{
	Hs_t *s = hs_of(id);
	uint8_t *o = W->out + 30;
	bool ok = false;

	if (n == 32) {                              // theirs to begin
		if (s && s->step == 1 && memcmp_(W->id, id) < 0)
			return;                             // both did: the lower id stays with it
		s = hands(id, 2);
		if (!s)
			return;
		memcpy(s->re, p, 32);
		mix(s, p, 32);
		mix(s, 0, 0);
		memcpy(o, s->ep, 32);
		mix(s, o, 32);
		if (dh(s, s->e, s->re)) {
			memcpy(o + 32, W->noise, 32);
			seal(s, o + 32, 32);
			if (dh(s, W->sk, s->re)) {
				seal(s, o + 80, 0);
				ok = direct(T_HANDS, id, 96);
			}
		}
	} else if (n == 96 && s && s->step == 1) {
		memcpy(s->re, p, 32);
		mix(s, p, 32);
		if (dh(s, s->e, s->re) && unseal(s, p + 32, 32) && right_key(p + 32, id) && dh(s, s->e, p + 32) && unseal(s, p + 80, 0)) {
			memcpy(o, W->noise, 32);
			seal(s, o, 32);
			if (dh(s, W->sk, s->re)) {
				seal(s, o + 48, 0);
				(void)direct(T_HANDS, id, 64);
				agreed(s, p + 32, true);
				return;
			}
		}
	} else if (n == 64 && s && s->step == 2) {
		if (unseal(s, p, 32) && right_key(p, id) && dh(s, s->e, p) && unseal(s, p + 48, 0)) {
			agreed(s, p, false);
			return;
		}
	} else
		return;
	if (!ok) {
		memset(s, 0, sizeof *s);
		s_bad++;
	}
}

// kind, then up to two values with their types and lengths (a 0: just the bytes) into the chat
static bool secret(Chat_t *c, uint8_t kind, const char *a, unsigned an, const char *b, unsigned bn)
{
	uint8_t *o = W->out + 30;
	unsigned n = 4;

	for (int i = 0; i < 4; i++)
		o[i] = (uint8_t)(c->tx_n >> (24 - 8 * i));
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
	CRYPT_Seal(c->tx, c->tx_n++, 0, 0, o + 4, n - 4u);
	c->ms = gAppsUptimeMs;
	return direct(T_SECRET, c->id, n + 16u);
}

static void whisper(const uint8_t *id, uint8_t *p, unsigned n)
{
	Chat_t *c = chat_of(id);
	const uint8_t *ref = 0, *body = 0;
	unsigned ref_n = 0, body_n = 0;
	Msg_t *m;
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
		(void)secret(c, P_GOT, (const char *)ref, ref_n, 0, 0);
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
static void errands(void)
{
	for (int i = 0; i < HANDS; i++) {
		Hs_t *s = &W->hs[i];
		if (s->step && gAppsUptimeMs - s->ms > (s->step == 1 ? 10000u : 20000u))
			s->step = 0;
	}
	for (int i = s_msgs - 1; i >= 0; i--) {
		Msg_t *m = &W->msg[i];
		Chat_t *c;
		if (m->kind != M_WAIT)
			continue;
		c = chat_of(m->id);
		if (c) {
			if (!secret(c, P_TEXT, m->ref, REF, m->text, long_of(m->text)))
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

// a piece of a packet. true: that was the last, the whole one is in W->in
static bool piece(const uint8_t *id, const uint8_t *p, unsigned n, uint8_t ttl)
{
	Frag_t *f;
	unsigned no, all;

	if (n < 14 || p[12] == T_PIECE)
		return false;
	no = (unsigned)p[8] << 8 | p[9];
	all = (unsigned)p[10] << 8 | p[11];
	n -= 13;
	if (all < 1 || all > 16 || no >= all || n > FRAG)
		return false;
	f = slot(SLOTS(W->frag), p);
	if (!f) {
		f = take(SLOTS(W->frag), p);
		f->all = (uint8_t)all;
		memcpy(f->who, id, 8);
	}
	f->ms = gAppsUptimeMs;
	if (f->all != all || !same(f->who, id, 8) || f->got >> no & 1u)
		return false;
	if (no + 1u == all) {                       // the last is the shorter one: at the end until the others are there
		f->last = (uint16_t)n;
		memcpy(f->b + FRAG - n, p + 13, n);
	} else {
		if (!f->size)
			f->size = (uint16_t)n;
		if (f->size == n && (no + 1u) * n <= FRAG)
			memcpy(f->b + no * n, p + 13, n);
	}
	if ((no + 1u < all && f->size != n) || (all - 1u) * f->size + f->last > FRAG) {
		f->all = 0;
		return false;
	}
	f->got |= (uint16_t)(1u << no);
	if (f->got != (1u << all) - 1u)
		return false;
	n = (all - 1u) * f->size;
	memcpy(W->in, f->b, n);
	memcpy(W->in + n, f->b + FRAG - f->last, f->last);
	n += f->last;
	f->all = 0;
	int k = whole(W->in, n);
	if (k <= 0 || (unsigned)k > n || W->in[1] == T_PIECE)
		return false;
	W->in_n = (uint16_t)k;
	W->in[2] = ttl;
	return true;
}

// true: it was the last piece of one, which is to be read now. inner: that one, which isn't passed on
static bool packet_(bool inner)
{
	uint8_t *p = W->in, *body = p + header(p), flags = p[11], type = p[1], ttl = p[2], id[8], sig[64];
	unsigned n, len = W->in_n - (flags & F_SIGNED ? 64u : 0u);
	u32 tag = 0x811C9DC5u;
	bool mine;
	Peer_t *e;

	memcpy(id, p + header(p) - 8, 8);
	for (unsigned i = 0; i < W->in_n; i++)      // one that came already, on another link: that's all. All but the ttl and the mark of
		tag = (tag ^ (i == 2 ? 0u : i == 11 ? p[i] & ~F_RSR : p[i])) * 0x01000193u;   // an answer to a sync request, which change on the way
	for (unsigned i = 0; i < sizeof W->passed / sizeof W->passed[0]; i++)
		if (W->passed[i] == tag)
			return false;
	W->passed[s_passed++ % (sizeof W->passed / sizeof W->passed[0])] = tag;
	if (same(id, W->id, 8))
		return false;
	mine = flags & F_TO && same(body, W->id, 8);
	if (!inner && ttl > 1 && !mine) {   // the others' turn
		Link_t *from = s_l;
		p[2]--;
		for (s_l = L; s_l < L + LINKS; s_l++)
			if (s_l != from)
				(void)tell(p, W->in_n);
		s_l = from;
		p[2] = ttl;
	}
	if (!type || (type > T_LEAVE && type != T_PIECE && (!mine || (type != T_HANDS && type != T_SECRET && type != T_PING))))
		return false;
	if (flags & F_TO) {                         // to everybody is eight times FF
		for (int i = 0; i < 8; i++)
			if (body[i] != 0xFF && (!mine || type <= T_LEAVE))
				return false;
		body += 8;
	}
	if (p[0] == 2 && flags & F_ROUTE)
		body += 1u + 8u * body[0];
	if (body > p + len)
		return false;
	n = (unsigned)(p + len - body);
	if (flags & F_SIGNED)
		memcpy(sig, p + len, 64);
	tag = type;                                 // of whom and when
	for (unsigned i = 3; i < header(p); i++)
		if (i < 11 || i >= header(p) - 8u)
			tag = (tag ^ p[i]) * 0x01000193u;
	for (unsigned i = 0; i < sizeof W->seen / sizeof W->seen[0]; i++)
		if (type <= T_LEAVE && W->seen[i] == tag)
			return false;
	if (flags & F_PACKED) {
		int k, skip = p[0] == 2 ? 4 : 2;
		k = n > (unsigned)skip ? inflate(body + skip, n - (unsigned)skip) : -1;
		if (k < 0) {
			s_bad++;
			return false;
		}
		body = W->plain;
		n = (unsigned)k;
	}
	if (type == T_PIECE)
		return !inner && piece(id, body, n, ttl);
	if (type > T_LEAVE) {
		if (type == T_PING && n >= 9) {
			memcpy(W->out + 30, body, 8);
			W->out[38] = 7;
			(void)direct(T_PONG, id, 9);
		} else if (type == T_HANDS)
			shake(id, body, n);
		else if (type == T_SECRET)
			whisper(id, body, n);
		return false;
	}
	// the signature is over the bytes as they came, padded behind: the body stays where it is
	if (type == T_ANNOUNCE)
		announced(body, n, id, stamp(p), p, len, flags & F_SIGNED ? sig : 0, ttl);
	else {
		char who[NICK + 1];
		e = find(id);
		name_of(who, id);
		if (e && (!(flags & F_SIGNED) || !CRYPT_EdCheck(&W->c, p, to_sign(p, len), sig, e->key))) {
			s_bad++;
			s_dirty = true;
			return false;
		}
		if (e)
			e->ms = gAppsUptimeMs;
		if (type == T_LEAVE) {
			if (e) {
				for (Peer_t *q = e; q + 1 < W->peer + s_peers; q++)
					*q = q[1];
				s_peers--;
				s_dirty = true;
			}
			return false;
		}
		text_of(add(who)->text, body, n, SAY);
		APP_Notify();
		RADIO_Beep(1200, 60);
	}
	W->seen[s_seen++ % (sizeof W->seen / sizeof W->seen[0])] = tag;
	return false;
}

static void packet(void)
{
	if (packet_(false))
		(void)packet_(true);
}

// ------------------------------------------------------------------ the app
static void bt_off(void);
static void behind(bool run);

static bool bt_on(void)
{
	W->ring_r = W->ring_w = 0;
	gBtRaw.adv = ADV;
	gBtRaw.adv_len = sizeof ADV;
	gBtRaw.ver = 1;
	gBtRaw.acl = acl;
	gBtRaw.evt = evt;
	gBtRaw.own = W;
	W->links = L = BT_Raw(true) ? malloc(LINKS * sizeof *L) : 0;   // of Bluetooth's heap
	if (!L) {
		bt_off();
		return false;
	}
	memset(L, 0, LINKS * sizeof *L);
	s_adv = true;
	s_scan = false;
	s_try = 0;
	s_next = gAppsUptimeMs + (u32)Random(2000);
	return true;
}

static void enter(void)
{
	u32 len;

	s_full = s_dirty = true;
	s_view = V_CHAT;
	if (s_runs)                                 // it was in the background
		return;
	uint8_t *s = SCRATCH_Get(&len);

	W = (Work_t *)(void *)s;
	memset(W, 0, sizeof *W);
	if (!(BT_Caps() & BT_CAP_LE_DATA)) {
		return;
	}
	random32(W->plain);                         // new keys
	CRYPT_EdKey(&W->c, W->plain, W->secret, W->pub);
	random32(W->sk);
	(void)CRYPT_X25519(&W->c, W->noise, W->sk, 0);
	CRYPT_Sha256(W->plain, W->noise, 32, 0, 0);
	memcpy(W->id, W->plain, 8);
	s_time = WRITTEN;
	s_time_at = gAppsUptimeMs;
	bt_on();
}

static void leave(void)
{
	TEXT_End();
	s_runs = !s_ends && gBtRaw.acl == acl && APP_Background(behind);
	if (s_runs)
		return;
	bt_off();
	if (W)                                      // the keys too
		memset(W, 0, sizeof *W);
}

static void bt_off(void)
{
	if (gBtRaw.acl == acl) {
		if (s_scan)
			BT_LeScanStop();
		if (s_try)
			ll_hci_create_conn_cancel();
		for (int i = 0; L && i < LINKS; i++)
			if (L[i].up)
				ll_hci_disconnect(L[i].handle, 0x13);
		for (int i = 0; i < 25; i++) {          // they get to say so
			BT_LeReport_t none;
			SYSTEM_WatchdogClear();
			SYSTEM_DelayMs(10);
			(void)BT_LePoll(&none);
		}
		gBtRaw.acl = 0;
		gBtRaw.evt = 0;
		if (L)
			free(L);
		L = 0;
		BT_Raw(false);
		gBtRaw.adv = 0;
		gBtRaw.ver = 0;
		gBtRaw.links = 0;
	}
}

static void say(void)
{
	Msg_t *m;
	unsigned n = 0;

	while (W->edit[n])
		n++;
	if (!n)
		return;
	if (s_back == V_PRIV) {
		static const char HEX[] = "0123456789ABCDEF";
		char who[NICK + 1];
		name_of(who, W->with);
		m = add(who);
		m->color = OWN;
		m->kind = M_WAIT;
		memcpy(m->id, W->with, 8);
		Put(m->text, W->edit);
		for (int i = 0, k = 0; i < REF; i++) {  // a UUID: the message's number, who we are
			if (i == 8 || i == 13 || i == 18 || i == 23)
				m->ref[i] = '-';
			else {
				m->ref[i] = HEX[k < 8 ? s_refs >> (28 - 4 * k) & 15u : k == 12 ? 4 : k == 16 ? 8 : W->id[(k - 8) / 2 % 8] >> (k & 1 ? 0 : 4) & 15];
				k++;
			}
		}
		s_refs++;
		W->edit[0] = 0;
		if (!linked())
			s_note = "WAITS FOR A LINK";
		return;
	}
	s_note = send(T_MESSAGE, (const uint8_t *)W->edit, n) ? 0 : "NOBODY IN REACH";
	if (s_note)
		return;
	m = add(gRadioName);
	m->color = OWN;
	Put(m->text, W->edit);
	W->edit[0] = 0;
}

static AppsResult_t key(KEY_Code_t k)
{
	s_dirty = true;
	if (s_view == V_WRITE || s_view == V_NICK) {
		TextResult_t r = TEXT_Key(&s_te, k, gAppsUptimeMs);
		if (r == TEXT_EDITING)
			return APPS_STAY;
		if (r == TEXT_DONE && s_view == V_WRITE)
			say();
		if (s_view == V_NICK) {
			if (r == TEXT_DONE)                 // the radio's, everywhere
				(void)NAME_Set(W->edit);
			W->edit[0] = 0;
			s_ann = gAppsUptimeMs;
		}
		s_view = s_back;
		s_full = true;
		return APPS_STAY;
	}
	if (k == KEY_ACT_EXIT) {
		if (s_view == V_CHAT)
			return APPS_EXIT;
		if (s_view == V_PRIV)
			W->edit[0] = 0;                     // begun for one: not for all
		s_view = s_view == V_KEYS ? V_PRIV : s_view == V_PRIV ? V_PEERS : V_CHAT;
		s_scroll = 0;
		s_note = 0;
		s_full = true;
		return APPS_STAY;
	}
	if (gBtRaw.acl != acl)
		return APPS_STAY;
	s_note = 0;
	s_back = s_view;
	if (s_view == V_PEERS) {
		if (k == KEY_ACT_UP && s_sel)
			s_sel--;
		else if (k == KEY_ACT_DOWN && s_sel + 1 < s_peers)
			s_sel++;
		else if ((k == KEY_ACT_MENU || k == KEY_1) && s_sel < s_peers) {
			memcpy(W->with, W->peer[s_sel].id, 8);
			W->edit[0] = 0;
			s_view = V_PRIV;
			s_scroll = 0;
			s_full = true;
		}
		return APPS_STAY;
	}
	if (s_view == V_PRIV && k == KEY_2) {
		s_view = V_KEYS;
		s_full = true;
		return APPS_STAY;
	}
	if (s_view == V_KEYS || (s_view == V_PRIV && k != KEY_1 && k != KEY_ACT_MENU && k != KEY_ACT_UP && k != KEY_ACT_DOWN))
		return APPS_STAY;
	if (k == KEY_1 || k == KEY_ACT_MENU) {
		s_view = V_WRITE;
		TEXT_Start(&s_te, W->edit, TYPED, TEXT_FREE);
	} else if (k == KEY_2) {
		s_view = V_PEERS;
		s_sel = 0;
	} else if (k == KEY_3) {
		s_view = V_NICK;
		Put(W->edit, gRadioName);
		TEXT_Start(&s_te, W->edit, NICK, TEXT_NAME);
	} else if (k == KEY_0)
		s_msgs = s_scroll = 0;
	else if (k == KEY_9) {
		s_ends = !s_ends;
		s_note = s_ends ? "EXIT ENDS IT" : "ON AFTER EXIT";
	} else if (k == KEY_ACT_UP && s_scroll < 60)
		s_scroll++;
	else if (k == KEY_ACT_DOWN && s_scroll)
		s_scroll--;
	s_full = s_view != s_back;
	return APPS_STAY;
}

#define COLS 21
static unsigned long_of(const char *s)
{
	unsigned n = 0;

	while (s[n])
		n++;
	return n;
}

static const uint16_t COLORS[OWN + 1] = { COLOR_INFO, COLOR_WARN, COLOR_RX, RGB565(255, 130, 220), RGB565(255, 140, 40), RGB565(190, 150, 255), COLOR_TEXT, COLOR_DIM };
static void draw_chat(void)
{
	static const char *const MARK[] = { "", "", "", " ~", " -", " +", " ++", " !" };
	char b[COLS + 1], *o;
	int row = 8, skip = s_scroll;

	for (int m = 0; m < s_msgs && row >= 0; m++) {
		const Msg_t *e = &W->msg[m];
		if (s_view == V_PRIV && (!e->kind || !same(e->id, W->with, 8)))
			continue;
		char who[NICK + 2], *q = who;
		if (e->kind)
			*q++ = e->kind > M_NEW ? '>' : '*';
		Put(q, e->who);
		const char *mark = MARK[e->kind];
		unsigned w = long_of(who), t = w + 2u + long_of(e->text), all = t + long_of(mark), lines = (all + COLS - 1u) / COLS;
		for (int l = (int)lines - 1; l >= 0 && row >= 0; l--) {
			unsigned n = 0;
			if (skip) {
				skip--;
				continue;
			}
			for (unsigned i = (unsigned)l * COLS; n < COLS && i < all; i++)
				b[n++] = i < w ? who[i] : i == w ? ':' : i == w + 1u ? ' ' : i < t ? e->text[i - w - 2u] : mark[i - t];
			b[n] = 0;
			Print(row--, b, e->kind == M_FAILED ? COLOR_WARN : COLORS[e->color]);
		}
	}
	while (row >= 0)
		Print(row--, "", COLOR_TEXT);
	if (s_note) {
		Print(9, s_note, COLOR_WARN);
		return;
	}
	if (s_view == V_PRIV) {
		bool on = chat_of(W->with) != 0;
		Print(9, on ? "PRIVATE  2 KEYS" : hs_of(W->with) ? "AGREEING ON KEYS" : "1 WRITE, PRIVATELY", on ? COLOR_RX : COLOR_DIM);
		return;
	}
	int n = 0, ready = 0;
	for (int i = 0; i < LINKS; i++) {
		n += L[i].up;
		ready += L[i].up && L[i].sub;
	}
	if (!n)
		Put(b, s_try ? "CONNECTING..." : "LOOKING FOR OTHERS");
	else if (!ready)
		Put(b, "CONNECTED...");
	else {
		o = Put(PutInt(b, ready), ready > 1 ? " LINKS " : " LINK ");
		o = Put(PutInt(o, s_peers), " HERE");
		if (!s_msgs)
			Put(o, " 1 TALK");
		else if (s_bad)
			PutInt(Put(o, " BAD "), s_bad % 1000);
	}
	Print(9, b, ready ? COLOR_RX : COLOR_DIM);
}

static void draw(void)
{
	char b[COLS + 1], *o;

	if (s_full)
		Clear("BITCHAT", s_view == V_PEERS ? "WHO" : s_view == V_NICK ? "NAME" : s_view == V_WRITE ? "WRITE" : s_view == V_PRIV ? "PRIVATE" : s_view == V_KEYS ? "KEYS" : "");
	s_full = false;
	if (gBtRaw.acl != acl) {                    // nothing to show but why
		UI_PrintString("NO BLUETOOTH IN THIS", 2, 40, COLOR_WARN, COLOR_BG, 1);
		UI_PrintString("SYSTEM", 2, 51, COLOR_WARN, COLOR_BG, 1);
	} else if (s_view == V_CHAT || s_view == V_PRIV)
		draw_chat();
	else if (s_view == V_PEERS) {
		for (int i = 0; i < PEERS; i++)
			if (i < s_peers) {
				b[0] = i == s_sel ? '>' : ' ';
				b[1] = chat_of(W->peer[i].id) ? '*' : ' ';
				Put(b + 2, W->peer[i].nick);
				Print(i, b, i == s_sel ? COLOR_WARN : COLOR_TEXT);
			} else
				Print(i, i ? "" : "NOBODY YET", COLOR_DIM);
	} else if (s_view == V_KEYS) {              // to compare with what the other one shows
		const Chat_t *c = chat_of(W->with);
		uint8_t own[32];
		CRYPT_Sha256(own, W->noise, 32, 0, 0);
		for (int i = 0; i < 2; i++) {
			const uint8_t *h = i ? own : c ? c->print : 0;
			Print(5 * i, i ? "OURS" : c ? "THEIRS" : "NOT AGREED ON YET", COLOR_DIM);
			for (int r = 0; r < 4 && h; r++) {
				for (int k = 0; k < 4; k++) {
					UI_FormatHex(b + 5 * k, (u32)h[8 * r + 2 * k] << 8 | h[8 * r + 2 * k + 1], 4);
					b[5 * k + 4] = k < 3 ? ' ' : 0;
				}
				Print(5 * i + 1 + r, b, COLOR_TEXT);
			}
		}
	} else {
		const char *t = s_te.buf;
		unsigned n = long_of(t);
		for (int i = 0; i < 3; i++) {
			unsigned k = 0;
			for (unsigned j = (unsigned)i * COLS; k < COLS && j <= n; j++)
				b[k++] = j < n ? t[j] : '_';
			b[k] = 0;
			Print(1 + i, b, COLOR_TEXT);
		}
		o = Put(b, "FOR ");
		name_of(o, W->with);
		Print(8, s_view == V_NICK ? "THE RADIO'S NAME" : s_back == V_PRIV ? b : "EVERYONE CAN READ IT", s_back == V_PRIV ? COLOR_RX : COLOR_DIM);
		Print(9, TEXT_ModeName(&s_te), COLOR_WARN);
	}
}

static void work(void)
{
	if (gBtRaw.acl == acl) {
		receive();
		search();
		for (Link_t *l = L; l < L + LINKS; l++) {   // linked: here. A phone doesn't say so again while it is
			Peer_t *e = l->up && l->known ? find(l->id) : 0;
			if (e)
				e->ms = gAppsUptimeMs;
		}
		for (int i = 0; i < s_peers; i++)       // gone without a word
			if (gAppsUptimeMs - W->peer[i].ms > 120000u) {
				for (int k = i; k + 1 < s_peers; k++)
					W->peer[k] = W->peer[k + 1];
				s_peers--;
				s_dirty = true;
				break;
			}
		if ((int32_t)(gAppsUptimeMs - s_ann) >= 0) {
			s_ann = gAppsUptimeMs + 3000u;      // if it can't go now
			announce();
		}
		errands();
		if (s_sel && s_sel >= s_peers)
			s_sel--;
		pump();
	}
}

static void behind(bool run)
{
	if (!run)
		bt_off();
	else if (gBtRaw.acl != acl)
		bt_on();
	else
		work();
}

static AppsResult_t tick(bool full)
{
	if (full)
		s_full = true;
	if (s_runs)                                 // it had to let go of Bluetooth in the background
		behind(true);
	else
		work();
	for (int i = s_msgs - 1; i >= 0 && gBtRaw.acl == acl; i--) {   // on the screen: read
		Msg_t *m = &W->msg[i];
		Chat_t *c;
		if (m->kind == M_NEW && (s_view == V_CHAT || (s_view == V_PRIV && same(m->id, W->with, 8)))) {
			c = chat_of(m->id);
			if (c)
				(void)secret(c, P_READ, m->ref, REF, 0, 0);
			m->kind = M_IN;
		}
	}
	if (s_dirty || s_full) {
		draw();
		s_dirty = false;
	}
	return APPS_STAY;
}

#pragma clang attribute pop
USER_APP("BITCHAT", enter, key, tick, leave, "1 WRITE TO ALL\n2 WHO IS HERE. MENU\n  THERE: A PRIVATE CHAT\n3 YOUR NAME\n9 ON AFTER EXIT OR NOT\n0 CLEAR\n*NAME IS PRIVATE TO YOU\n>NAME FROM YOU. ITS END\n- SENT + CAME ++ READ\n~ WAITS ! NO ANSWER");

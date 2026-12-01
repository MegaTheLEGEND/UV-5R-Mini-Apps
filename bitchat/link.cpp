// BITCHAT: Bluetooth. The controller's packets, L2CAP, our GATT server, the other side of theirs; who is looked for and connected to.
#include "bitchat.hpp"

static uint8_t  s_bar;
static uint32_t s_try_ms;
static uint8_t  s_want[7], s_want_radio;      // its address type and address, least significant first


// connectable advertising: flags, the service's UUID, F47B5E2D-4A9E-4C5A-9B3F-8E1D2C3A4B5C, and that this is a radio (company FFFF: none)
const uint8_t ADV[27] = { 2, 0x01, 0x06, 17, 0x07, 0x5C, 0x4B, 0x3A, 0x2C, 0x1D, 0x8E, 0x3F, 0x9B, 0x5A, 0x4C, 0x9E, 0x4A, 0x2D, 0x5E, 0x7B, 0xF4, 5, 0xFF, 0xFF, 0xFF, 'U', 'V' };
// the characteristic, A1B2C3D4-E5F6-4A5B-8C9D-0E1F2A3B4C5D: anything, to write and to be told about
static const uint8_t CHAR[] = { 0x1C, 6, 0, 0x5D, 0x4C, 0x3B, 0x2A, 0x1F, 0x0E, 0x9D, 0x8C, 0x5B, 0x4A, 0xF6, 0xE5, 0xD4, 0xC3, 0xB2, 0xA1 };
static const uint8_t GAP[] = { 0x00, 0x18 }, NAME_CH[] = { 0x02, 3, 0, 0x00, 0x2A };
static constexpr int H_VALUE = 6, H_CCCD = 7;
static const struct { uint16_t type; uint8_t len; const uint8_t *data; } DB[] = {      // handles 1 and up
	{ 0x2800, 2, GAP }, { 0x2803, 5, NAME_CH }, { 0x2A00, 0, (const uint8_t *)gRadioName },
	{ 0x2800, 16, SERVICE }, { 0x2803, 19, CHAR }, { 0, 0, 0 }, { 0x2902, 0, 0 },
};
static constexpr int ROWS = sizeof DB / sizeof DB[0];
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
	Work *W = static_cast<Work *>(gBtRaw.own);                     // in the background the app's own variables are away
	uint16_t w = W->ring_w;
	uint8_t h[4] = { (uint8_t)n, kind, handle[0], (uint8_t)(handle[1] & 0x0Fu) };

	if ((uint16_t)(w - W->ring_r) + n + 4u + (kind <= K_FIRST ? 64u : 0u) > RING) {
		W->lost = true;
		return;
	}
	for (unsigned i = 0; i < n + 4u; i++)
		W->ring[w++ & (RING - 1u)] = i < 4 ? h[i] : p[i - 4];
	W->ring_w = w;
}

bool acl(const uint8_t *p, uint16_t size)
{
	unsigned n = size < 4 ? 0 : (unsigned)(p[2] | p[3] << 8);

	if (n && n + 4u <= size && n < 256)
		put((p[1] & 0x30u) != 0x10u ? K_FIRST : K_MORE, p, p + 4, n);
	return true;
}

static Link *link_of(unsigned handle)
{
	for (int i = 0; i < LINKS; i++)
		if (L[i].up && L[i].handle == handle)
			return &L[i];
	return 0;
}

bool evt(const uint8_t *p, uint16_t n)
{
	if (p[0] == 0x13)                           // packets that are gone
		for (int i = 0; i < p[2] && 7 + 4 * i <= n; i++) {
			const uint8_t *e = p + 3 + 4 * i;
			for (Link *l = static_cast<Work *>(gBtRaw.own)->links, *z = l + LINKS; l < z; l++)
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

uint8_t *Link::frame(uint16_t cid, unsigned n)
{
	uint8_t *f;

	if (tx_n + n + 4u > TXQ) {                               // what is gone makes room
		for (unsigned i = tx_at; i < tx_n; i++)
			txq[i - tx_at] = txq[i];
		tx_n = (uint16_t)(tx_n - tx_at);
		tx_at = 0;
	}
	if (tx_n + n + 4u > TXQ)
		return 0;
	f = txq + tx_n;
	f[0] = (uint8_t)n;
	f[1] = (uint8_t)(n >> 8);
	f[2] = (uint8_t)cid;
	f[3] = 0;
	tx_n = (uint16_t)(tx_n + n + 4u);
	return f + 4;
}

void pump()                                          // every link; the controller has 8 places
{
	static uint8_t b[31];
	int all = 0;

	for (int i = 0; i < LINKS; i++)
		if (L[i].up)
			all += (uint8_t)(L[i].sent - L[i].done);
	for (Link *l = L; l < L + LINKS; l++)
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

void Link::slower(void)                                        // the side that connected sets the rate: ask it
{
	static const uint8_t ASK[12] = { 0x12, 1, 8, 0, FAST, 0, 40, 0, 0, 0, 0x90, 1 };
	uint8_t *f;

	if (!out && asked < 3 && (f = frame(5, 12)) != 0) {
		memcpy(f, ASK, 12);
		f[1] = ++asked;
	}
}

static void bar(const uint8_t *addr, u32 ms)
{
	Barred *b = &W->bar[s_bar++ % (sizeof W->bar / sizeof W->bar[0])];

	memcpy(b->addr, addr, 6);
	b->until = gAppsUptimeMs + ms;
}

void Link::answer(const uint8_t *p, unsigned n)
{
	uint8_t *f = frame(4, n);

	if (f)
		memcpy(f, p, n);
}

void Link::refuse(uint8_t op, uint16_t h, uint8_t why)
{
	uint8_t e[5] = { 1, op, (uint8_t)h, (uint8_t)(h >> 8), why };
	answer(e, 5);
}

// bytes written to the characteristic: packets, whole or in pieces
void Link::written(const uint8_t *p, unsigned n)
{
	int want;

	if (in_n && gAppsUptimeMs - in_ms > 4000u)
		in_n = 0;
	if (n > (unsigned)(IN - in_n))                       // more than any packet: padding
		n = (unsigned)(IN - in_n);
	memcpy(in + in_n, p, n);
	in_n = (uint16_t)(in_n + n);
	in_ms = gAppsUptimeMs;
	want = whole(in, in_n);
	if (want < 0) {
		in_n = 0;
		s_bad++;
	} else if (want && in_n >= want) {
		memcpy(W->in, in, (unsigned)want);   // what follows is padding
		W->in_n = (uint16_t)want;
		in_n = 0;
		packet();
	}
}

// ---- their server: one question after another until its characteristic is found
enum { S_READY, S_MTU, S_SERVICE, S_CHAR, S_CCCD, S_ON };

void Link::ask(uint8_t stage, uint8_t op, uint16_t a, uint16_t b, const uint8_t *more, unsigned n)
{
	uint8_t o[23] = { op, (uint8_t)a, (uint8_t)(a >> 8), (uint8_t)b, (uint8_t)(b >> 8) };

	this->stage = stage;
	memcpy(o + 5, more, n);
	answer(o, (stage == S_MTU ? 3u : 5u) + n);
}

static const uint8_t CHARS[] = { 0x03, 0x28 };
void Link::found(const uint8_t *p, unsigned n)
{
	uint8_t st = stage;
	uint16_t a = n >= 3 ? (uint16_t)(p[1] | p[2] << 8) : 0, b = n >= 5 ? (uint16_t)(p[3] | p[4] << 8) : 0;

	if (st == S_MTU && (p[0] == 3 || p[0] == 1)) {
		if (p[0] == 3)
			mtu = a < 23 ? 23 : a > MTU ? MTU : a;
		uint8_t q[18] = { 0x00, 0x28 };
		memcpy(q + 2, SERVICE, 16);
		ask(S_SERVICE, 0x06, 1, 0xFFFF, q, 18);
	} else if (st == S_SERVICE && p[0] == 7 && n >= 5) {
		last = b;
		ask(S_CHAR, 0x08, a, b, CHARS, 2);
	} else if (st == S_CHAR && p[0] == 9 && n >= 9 && p[1] >= 7) {
		uint16_t h = 0;
		for (unsigned i = 2; i + p[1] <= n; i += p[1]) {
			h = (uint16_t)(p[i] | p[i + 1] << 8);
			bool is = p[1] == 21;
			for (int k = 0; is && k < 16; k++)
				is = p[i + 5 + k] == CHAR[3 + k];
			if (is) {
				value = (uint16_t)(p[i + 3] | p[i + 4] << 8);
				ask(S_CCCD, 0x04, (uint16_t)(value + 1u), last, p, 0);
				return;
			}
		}
		if (h < last)
			ask(S_CHAR, 0x08, (uint16_t)(h + 1u), last, CHARS, 2);
		else
			since = gAppsUptimeMs - 60000u;  // it hasn't it
	} else if (st == S_CCCD && p[0] == 5 && n >= 6 && p[1] == 1) {
		uint16_t h = 0;
		for (unsigned i = 2; i + 4 <= n; i += 4) {
			h = (uint16_t)(p[i] | p[i + 1] << 8);
			if (p[i + 2] == 0x02 && p[i + 3] == 0x29) {
				ask(S_ON, 0x12, h, 1, p, 0);
				return;
			}
		}
		if (h && h < last)
			ask(S_CCCD, 0x04, (uint16_t)(h + 1u), last, p, 0);
		else
			since = gAppsUptimeMs - 60000u;
	} else if (st == S_ON && p[0] == 0x13) {
		stage = S_READY;
		sub = true;
		s_ann = gAppsUptimeMs;
		s_dirty = true;
	} else if (p[0] == 1)
		since = gAppsUptimeMs - 60000u;
}

void Link::att(const uint8_t *p, unsigned n)
{
	uint8_t o[26], op = p[0];
	uint16_t a = n >= 3 ? (uint16_t)(p[1] | p[2] << 8) : 0, b = n >= 5 ? (uint16_t)(p[3] | p[4] << 8) : 0;
	unsigned k = 0;

	if (op == 0x02 && n >= 3) {                 // MTU
		mtu = a < 23 ? 23 : a > MTU ? MTU : a;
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
			o[1] = sub;
			o[2] = 0;
			if (a != H_CCCD && at < len)
				memcpy(o + 1, DB[a - 1].data + at, len - at);
			answer(o, 1 + (at < len ? len - at : 0));
		}
	} else if ((op == 0x12 || op == 0x52) && n >= 3) {   // write
		if (a == H_CCCD && n >= 4) {
			sub = p[3] & 1;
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
		if (!b && !exec)
			in_n = 0;
		exec = true;
		memcpy(in + b, p + 5, n - 5u);
		if (b + n - 5u > in_n)
			in_n = (uint16_t)(b + n - 5u);
		in_ms = gAppsUptimeMs;
		uint8_t *f = frame(4, n);
		if (f) {
			memcpy(f, p, n);
			f[0] = 0x17;
		}
	} else if (op == 0x18 && n >= 2) {
		o[0] = 0x19;
		answer(o, 1);
		if (exec && p[1] == 1)
			written(in, 0);                // all there: see what it is
		else
			in_n = 0;
		exec = false;
	} else if (op == 0x1B && n > 3) {           // told, by theirs
		if (a == value)
			written(p + 3, n - 3);
	} else if (op == 0x1D && n > 3) {
		o[0] = 0x1E;
		answer(o, 1);
		if (a == value)
			written(p + 3, n - 3);
	} else if (op & 1 || op == 0x1E) {          // an answer
		if (stage)
			found(p, n);
	} else if (!(op & 0x40))
		refuse(op, 0, 0x06);
}

void Link::l2cap(const uint8_t *p, unsigned n)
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

void Link::off(u32 ms)              // the link goes, and isn't made again for a while
{
	if (out)
		bar(addr, ms);
	ll_hci_disconnect(handle, 0x13);
}

static void arrived(unsigned handle, const uint8_t *d)
{
	Link *l = L;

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
		l->ask(S_MTU, 0x02, MTU, 0, d, 0);
	else
		l->slower();
	s_dirty = true;
}

void receive()
{
	uint8_t d[8];

	while (W->ring_r != W->ring_w) {
		uint16_t r = W->ring_r;
		unsigned n = W->ring[r & (RING - 1u)], kind = W->ring[(r + 1u) & (RING - 1u)];
		unsigned handle = W->ring[(r + 2u) & (RING - 1u)] | (unsigned)W->ring[(r + 3u) & (RING - 1u)] << 8;
		Link *l = s_l = link_of(handle);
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
				l->slower();
		} else if (l && kind <= K_FIRST && l->l2_n >= 4) {
			unsigned want = 4u + (unsigned)(l->l2[0] | l->l2[1] << 8);
			if (l->l2_n >= want) {
				l->l2_n = 0;
				l->l2cap(l->l2, want - 4u);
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
void search()
{
	BT_LeReport_t r;
	int n = 0, out = 0;

	for (Link *l = L; l < L + LINKS; l++)
		if (l->up) {
			n++;
			out += l->out;
			// 15 s to find what is wanted, or for the other one to ask to be told
			if (!l->sub && (int32_t)(gAppsUptimeMs - l->since) > 15000) {
				l->off(120000);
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
		for (Link *l = L; l < L + LINKS; l++)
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

// a packet to the other end, in as many pieces as it takes
bool Link::tell(const uint8_t *p, unsigned size)
{
	unsigned piece = mtu - 3u;

	if (!up || !sub || (unsigned)(tx_n - tx_at) + size + 7u * (size / piece + 1u) > TXQ)
		return false;
	for (unsigned i = 0; i < size; i += piece) {
		unsigned k = size - i < piece ? size - i : piece;
		uint16_t h = out ? value : H_VALUE;
		uint8_t *f = frame(4, 3u + k);
		if (!f)
			return false;
		f[0] = out ? 0x52 : 0x1B;            // written, or told
		f[1] = (uint8_t)h;
		f[2] = (uint8_t)(h >> 8);
		memcpy(f + 3, p + i, k);
	}
	return true;
}

#pragma clang attribute pop

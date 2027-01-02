// NXDN trunking for the shared shell: sweep 450-470 MHz for control channels, stay on one and follow its calls to their
// traffic channels. The logic is the apps repository's NXDN app's, on this shell's receiver. Listening only: nothing is
// sent while it runs. SPDX-License-Identifier: GPL-3.0-or-later
#define NHIT      5u
#define NMAP      16u
#define NCAND     24u
#define NLOGT     3u
#define LINE      (-102)                                 // dBm: the sweep decodes channels over this
#define SWEEP_LO  45000000u
#define SWEEP_HI  47000000u
#define CALL_WAIT 1500u                                  // ms on a traffic channel without a good frame before going back,
#define CALL_OVER 1000u                                  // and after its last one

enum { T_OFF, T_SWEEP, T_FOLLOW };
typedef struct { uint32_t f; int16_t dbm; bool inv; } Hit_t;
typedef struct { uint16_t ch; uint32_t f; } Map_t;
typedef struct { uint16_t src, dst, ch; bool sealed; } Grant_t;

static struct {
	Hit_t    hit[NHIT];
	Map_t    map[NMAP];
	uint32_t cand[NCAND];
	Grant_t  log[NLOGT];
	uint8_t  mode, nh, nmap, ncand, nlog;
	bool     oncall, unknown, inv;
	uint8_t  probe;                           // 1 or 2: listening to a carrier, one way up then the other
	int16_t  dbm;
	uint32_t until;
	uint32_t at, cc, cf, call_t, heard, good, last_end, seen, drawn_ms;
	uint16_t last_dst;
	Grant_t  g;
} s_t;

static bool trunk_on(void) { return s_t.mode != T_OFF; }

#pragma clang attribute push (__attribute__((minsize)), apply_to = function)   // nothing here is in a hurry
static void tune(uint32_t f)                             // the receiver to f, the wire running on; the decoder from new
{
	park();
	s_tune = f;
	RADIO_ProbeListen(f);
	const uint16_t af = BK4819_ReadRegister(0x47);
	RADIO_ProbeListen(0);
	BK4819_WriteRegister(0x47, af);
	regs();
	DV_Reset(s_rx);
}

static void trunk_stop(void)
{
	if (!s_t.mode)
		return;
	s_t.mode = T_OFF;
	s_t.oncall = false;
	s_t.probe = 0;
	if (s_tune) {
		s_tune = 0;
		unpark();
		if (s_wire) {
			DV_Reset(s_rx);
			park();
		}
	}
}

static void listen_ms(uint32_t len)                      // decoded for len ms; the screen waits
{
	const uint32_t t0 = ms();

	while (ms() - t0 < len) {
		rx_turn();
		SYSTEM_WatchdogClear();
	}
}

static int16_t level(uint32_t f)                         // dBm on f
{
	tune(f);
	listen_ms(25);
	return (int16_t)((int)(BK4819_ReadRegister(0x67) & 0x1FFu) / 2 - 160);
}

static bool nxdn_seen(void)                              // control channel: LICH says so most frames; traffic: SACCH checks
{
	return gNxdn.sacch_ok >= 2u || (gNxdn.rcch >= 10u && gNxdn.rcch * 2u > gNxdn.syncs);
}

static void keep_hit(uint32_t f, int16_t dbm)
{
	unsigned i;

	for (i = 0; i < s_t.nh && s_t.hit[i].f != f; i++)
		;
	if (i == s_t.nh) {
		if (s_t.nh < NHIT)
			s_t.nh++;
		else
			for (i = 0; i + 1u < NHIT; i++)          // full: forget the oldest
				s_t.hit[i] = s_t.hit[i + 1u];
		i = s_t.nh - 1u;
	}
	s_t.hit[i] = (Hit_t){ f, dbm, gDvInvert };
}

static void add_cand(uint32_t f)                         // a carrier the sweep saw: maybe a traffic channel
{
	for (unsigned i = 0; i < s_t.ncand; i++)
		if (s_t.cand[i] + 625u >= f && f + 625u >= s_t.cand[i])
			return;
	if (s_t.ncand < NCAND)
		s_t.cand[s_t.ncand++] = f;
}

// One channel a turn, and a carrier over the line listened to across turns (2 s each way up): a turn that blocked for
// longer would lose the keys, EXIT among them.
static void sweep_step(void)
{
	if (s_t.probe) {
		if (nxdn_seen()) {
			keep_hit(s_tune, s_t.dbm);
			s_t.probe = 0;
			s_dirty = true;
		} else if ((int32_t)(ms() - s_t.until) >= 0) {
			gDvInvert = s_t.probe == 1u ? !s_t.inv : s_t.inv;
			s_t.probe = s_t.probe == 1u ? 2u : 0u;
			DV_Reset(s_rx);
			s_t.until = ms() + 2000u;
		}
		return;
	}
	const uint32_t f = s_t.at;
	s_t.at = f + 625u > SWEEP_HI ? SWEEP_LO : f + 625u;
	const int16_t dbm = level(f);
	if (dbm < LINE)
		return;
	add_cand(f);
	s_t.dbm = dbm;
	s_t.inv = gDvInvert;
	s_t.probe = 1;
	DV_Reset(s_rx);
	s_t.until = ms() + 2000u;
}

static uint32_t map_get(uint16_t ch)
{
	for (unsigned i = 0; i < s_t.nmap; i++)
		if (s_t.map[i].ch == ch)
			return s_t.map[i].f;
	return 0;
}

static uint32_t learn(uint16_t ch)                       // a grant to a channel not known yet: the carrier that just came up
{
	uint32_t best = 0;
	int16_t top = LINE;

	for (unsigned i = 0; i < s_t.ncand; i++) {
		if (s_t.cand[i] == s_t.cc)
			continue;
		const int16_t d = level(s_t.cand[i]);
		if (d > top) {
			top = d;
			best = s_t.cand[i];
		}
	}
	if (!best)
		return 0;
	tune(best);
	listen_ms(500);
	if (!gNxdn.rtch)                                     // no traffic frames there: not it
		return 0;
	if (s_t.nmap < NMAP)
		s_t.map[s_t.nmap++] = (Map_t){ ch, best };
	return best;
}

static void control_again(void)
{
	s_t.oncall = false;
	s_t.seen = 0;
	tune(s_t.cc);
}

static void follow_turn(void)
{
	const uint32_t now = ms();

	if (!s_t.oncall) {                                   // the control channel: a grant is followed at once
		if (gNxdn.grants == s_t.seen)
			return;
		s_t.seen = gNxdn.grants;
		if (gNxdn.g_type != 0x04u && gNxdn.g_type != 0x05u)
			return;
		if (gNxdn.g_dst == s_t.last_dst && now - s_t.last_end < 2000u)   // just left it: the next one gets a chance
			return;
		s_t.g = (Grant_t){ gNxdn.g_src, gNxdn.g_dst, gNxdn.g_ch, false };
		s_t.cf = map_get(s_t.g.ch);
		if (!s_t.cf)
			s_t.cf = learn(s_t.g.ch);
		s_t.unknown = !s_t.cf;
		s_dirty = true;
		if (!s_t.cf) {
			s_t.last_dst = s_t.g.dst;
			s_t.last_end = ms();
			control_again();
			return;
		}
		tune(s_t.cf);
		s_t.good = 0;
		s_t.call_t = s_t.heard = ms();
		s_t.oncall = true;
		return;
	}
	if (gNxdn.sacch_ok != s_t.good) {                    // its checksum is right: noise does not look like that
		s_t.good = gNxdn.sacch_ok;
		s_t.heard = now;
	}
	if (gNxdn.calls) {
		s_t.g.src = gNxdn.src;
		s_t.g.dst = gNxdn.dst;
		s_t.g.sealed = gNxdn.cipher != 0;
	}
	if (now - s_t.heard < (s_t.good ? CALL_OVER : CALL_WAIT))
		return;
	for (unsigned i = NLOGT - 1u; i; i--)
		s_t.log[i] = s_t.log[i - 1u];
	s_t.log[0] = s_t.g;
	if (s_t.nlog < NLOGT)
		s_t.nlog++;
	s_t.last_dst = s_t.g.dst;
	s_t.last_end = now;
	s_dirty = true;
	control_again();
}

static void trunk_draw(void)                             // between calls: rows 12 to 85
{
	char a[32];

	ST7735S_FillRect(0, 12, 128, 74, COLOR_BG);
	if (s_t.mode == T_SWEEP) {
		fq(a, s_t.at);
		row(18, a, COLOR_TEXT, COLOR_BG, 1);
		for (unsigned i = 0; i < s_t.nh; i++) {
			PutInt(Put(fq(a, s_t.hit[i].f), "  "), s_t.hit[i].dbm);
			row(30 + (int)i * 10, a, COLOR_ACCENT, COLOR_BG, 1);
		}
		return;
	}
	Put(a, "CC ");
	fq(a + 8, s_t.cc);
	row(18, a, COLOR_TEXT, COLOR_BG, 1);
	if (s_t.unknown) {
		PutInt(Put(a, "NO CH "), s_t.g.ch);
		row(40, a, COLOR_WARN, COLOR_BG, 1);
	}
	for (unsigned i = 0; i < s_t.nlog; i++) {
		PutInt(Put(PutInt(Put(a, s_t.log[i].sealed ? "ENC " : ""), s_t.log[i].src), ">"), s_t.log[i].dst);
		row(52 + (int)i * 10, a, COLOR_ACCENT, COLOR_BG, 1);
	}
}

// 1: sweep on / off. 6: follow the strongest control channel found, else the one tuned. EXIT stops either.
static bool trunk_key(KEY_Code_t k)
{
	if (!s_wire)
		return false;
	if (k == KEY_1 || k == KEY_6) {
		const uint8_t want = k == KEY_1 ? T_SWEEP : T_FOLLOW;
		const bool same = s_t.mode == want;

		trunk_stop();
		s_scan = false;
		if (same)
			return true;
		if (want == T_SWEEP) {
			s_t.at = SWEEP_LO;
		} else {
			unsigned b = 0;
			for (unsigned i = 1; i < s_t.nh; i++)
				if (s_t.hit[i].dbm > s_t.hit[b].dbm)
					b = i;
			s_t.cc = s_t.nh ? s_t.hit[b].f : APP_Vfo()->freq;
			if (s_t.nh)
				gDvInvert = s_t.hit[b].inv;
			s_t.nlog = 0;
			s_t.unknown = false;
			s_t.last_dst = 0;
			control_again();
		}
		s_t.mode = want;
		return true;
	}
	if (!s_t.mode)
		return false;
	if (k == KEY_ACT_EXIT) {
		trunk_stop();
		return true;
	}
	if (k == KEY_UP || k == KEY_DOWN || k == KEY_3 || k == KEY_4 || k == KEY_5)
		trunk_stop();                                    // going elsewhere: the key then does what it does
	return false;
}

static void trunk_tick(void)
{
	const uint32_t now = ms();

	if (!s_t.mode || !s_wire)
		return;
	if (s_t.mode == T_SWEEP)
		sweep_step();
	else
		follow_turn();
	if (now - s_t.drawn_ms >= 700u)
		s_t.drawn_ms = ms(), s_dirty = true;
}
#pragma clang attribute pop

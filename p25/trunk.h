// Finding control channels and following their calls, from the apps repository's P25 2.3 (p25.c). Here nothing waits:
// each turn of the app takes one step, with the decoder running on as it does for a call. Included by ui.c.
enum { T_OFF, T_FIND, T_SWEEP, T_FOLLOW };
#define NHIT      4u
#define NSKIP     4u
#define OVER      8                                      // dB over the quietest: worth listening to
#define PROBE_MS  1200u                                  // each way up
#define CALL_WAIT 1500u                                  // on a voice channel without any voice before going back,
#define CALL_OVER 1000u                                  // and after its last voice

static uint8_t  s_tr, s_nhit, s_try, s_no_i;             // s_try: 1, 2 while a frequency is listened to (the way up)
static struct { uint32_t f; uint16_t nac; } s_hit[NHIT];
static uint32_t s_f, s_lo, s_t, s_cc;
static int16_t  s_floor;
static uint16_t s_group, s_call_tg, s_last_tg;           // s_group: follow this talkgroup alone (key 5)
static bool     s_oncall, s_leave;
static uint32_t s_call_f, s_ldus, s_voice_ms, s_seen, s_end_ms;
static struct { uint16_t tg; uint32_t until; } s_no[NSKIP];   // not followed: encrypted, for a minute; or skipped (until 0)

static int16_t dbm(void) { return (int16_t)((int)(BK4819_ReadRegister(0x67) & 0x1FFu) / 2 - 160); }

static bool skipped(uint16_t tg)
{
	for (unsigned i = 0; i < NSKIP; i++)
		if (s_no[i].tg == tg && (!s_no[i].until || (int32_t)(s_no[i].until - ms()) > 0))
			return true;
	return false;
}

static void skip(uint16_t tg, uint32_t until)            // the oldest makes room
{
	unsigned i = 0;

	while (i < NSKIP && s_no[i].tg != tg)
		i++;
	if (!tg)
		return;
	if (i == NSKIP)
		i = s_no_i++ % NSKIP;
	s_no[i].tg = tg;
	s_no[i].until = until;
}

static void goto_f(uint32_t f)                           // another frequency: the decoder starts afresh, no sound left over
{
	s_f = f;
	tune(f);
	C4FM_Reset(s_rx);
	s_feed = false;
	if (s_sound)
		FMRX_PcmStop();
	s_sound = false;
	s_vout = s_vin;
	s_pout = s_pin;
	s_src = 0;
	s_enc = false;
	s_alg = 0;
}

static void keep_hit(void)
{
	unsigned i = 0;

	while (i < s_nhit && s_hit[i].f != s_f)
		i++;
	if (i == NHIT) {                                     // the oldest goes
		for (i = 0; i + 1u < NHIT; i++)
			s_hit[i] = s_hit[i + 1u];
	} else if (i == s_nhit) {
		s_nhit++;
	}
	s_hit[i].f = s_f;
	s_hit[i].nac = gC4fm.nac;
}

static void try_f(uint32_t f)
{
	goto_f(f);
	s_try = 1;
	s_t = ms();
}

static void trunk_stop(void)
{
	if (!s_tr)
		return;
	s_tr = T_OFF;
	s_oncall = s_following = false;
	goto_f(APP_Vfo()->freq);
}

static void sweep_start(void)
{
	s_tr = T_SWEEP;
	s_try = 0;
	s_lo = s_f = APP_Vfo()->freq;
	s_floor = 0;
	for (unsigned i = 0; i < 32u; i++) {                 // the floor: the quietest of the first 32
		tune(s_lo + i * 1250u);
		SYSTEM_DelayMs(25);
		SYSTEM_WatchdogClear();
		if (dbm() < s_floor)
			s_floor = dbm();
	}
}

static void follow_start(void)
{
	s_tr = T_FOLLOW;
	s_cc = s_nhit ? s_hit[s_nhit - 1u].f : APP_Vfo()->freq;
	P25_Reset();
	s_oncall = false;
	s_last_tg = s_group = 0;
	s_seen = ms();
	for (unsigned i = 0; i < NSKIP; i++)
		s_no[i].tg = 0;
	goto_f(s_cc);
}

static void follow_turn(void)
{
	const uint32_t now = ms();

	if (!s_oncall) {                                     // the control channel: the newest call with a frequency, at once
		for (unsigned i = 0; i < P25_CALLS; i++) {
			const P25Call_t *g = &gP25.call[i];

			if (!g->tg || (int32_t)(g->at - s_seen) < 0 || !g->freq || g->freq == s_cc)
				continue;
			if (g->slots > 1u || (s_group && g->tg != s_group) || skipped(g->tg))   // Phase 2 voice is not for this app
				continue;
			if (g->opts & 0x40u) {                       // nothing to hear
				skip(g->tg, (now + 60000u) | 1u);
				continue;
			}
			if (g->tg == s_last_tg && now - s_end_ms < 2000u && !s_group)   // just left it: give another a chance
				continue;
			s_call_tg = g->tg;
			s_call_f = g->freq;
			goto_f(g->freq);
			s_oncall = s_following = true;
			s_leave = false;
			s_ldus = 0;
			s_voice_ms = now;
			s_dirty = true;
			return;
		}
		return;
	}
	if (gC4fm.ldus != s_ldus) {
		s_ldus = gC4fm.ldus;
		s_voice_ms = now;
	}
	if (s_enc) {                                         // encrypted: a grant's update does not say so, the call itself does
		skip(s_call_tg, (now + 60000u) | 1u);
		s_leave = true;
	}
	if (!s_leave && now - s_voice_ms < (s_ldus ? CALL_OVER : CALL_WAIT))
		return;
	s_last_tg = s_call_tg;
	s_end_ms = s_seen = now;
	s_oncall = s_following = false;
	goto_f(s_cc);
	s_dirty = true;
}

static void trunk_turn(void)                             // every turn, after the decoder's
{
	const uint32_t now = ms();

	if (s_tr == T_FOLLOW) {
		follow_turn();
		return;
	}
	if (s_try) {                                         // listening to one: a control channel or a call?
		if (gC4fm.tsbk_ok >= 2u || gC4fm.ldus >= 2u) {
			keep_hit();
			s_try = 0;
			s_dirty = true;
		} else if (now - s_t < PROBE_MS) {
			return;
		} else if (s_try == 1u) {                        // the levels the other way up
			s_try = 2;
			s_inv = !s_inv;
			s_t = now;
			return;
		} else {
			s_inv = !s_inv;
			s_try = 0;
		}
		return;
	}
	if (s_tr == T_FIND) {                                // what was found, round again
		static unsigned at;
		const uint32_t f = at < s_nhit ? s_hit[at].f : 0u;

		if (!f) {
			if (!at) {
				sweep_start();                           // nothing to go round: sweep first
				s_dirty = true;
			}
			at = 0;
			return;
		}
		at++;
		try_f(f);
		s_dirty = true;
		return;
	}
	s_f += 1250u;                                        // 12.5 kHz steps, 5 MHz up from the radio's frequency
	if (s_f > s_lo + 500000u)
		s_f = s_lo;
	tune(s_f);
	SYSTEM_DelayMs(25);
	if (dbm() < s_floor)
		s_floor = dbm();
	if (dbm() >= s_floor + OVER)
		try_f(s_f);
	if ((s_f - s_lo) % 10000u == 0u || s_try)            // the screen every 100 kHz, and on a signal
		s_dirty = true;
}

static bool trunk_key(KEY_Code_t k)                      // true: the key was the scanner's
{
	if (k == KEY_5 && s_tr == T_FOLLOW) {                // hold the call's talkgroup, or the last one's; again: every one
		s_group = s_group ? 0 : s_oncall ? s_call_tg : s_last_tg;
	} else if (k == KEY_6 && s_tr == T_FOLLOW) {
		const uint16_t tg = s_oncall ? s_call_tg : s_last_tg;

		skip(tg, 0);
		if (s_group == tg)
			s_group = 0;
		s_leave = s_oncall;
	} else if (k == KEY_5) {
		s_tr = T_FIND;
		s_try = 0;
	} else if (k == KEY_6) {
		sweep_start();
	} else if (k == KEY_9) {
		follow_start();
	} else if (k == KEY_ACT_EXIT && s_tr) {
		trunk_stop();
	} else {
		return false;
	}
	return true;
}

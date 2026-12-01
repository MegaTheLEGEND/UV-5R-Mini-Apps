// TRUNK: follows a P25 trunked radio system's control channel: who talks on what frequency. Receive only, no P25 voice.
#include "app/userapp.h"
#include "driver/bk4819.h"
#include "p25.h"
#include "systems.h"

// The BK4819's modem (two tones) is set to 4800 baud and its sync word to the end of P25's. From there it gives 2 KB (3.4 s) of bits,
// which p25.c looks through. What the modem needs for that is not known, so ways of setting it are tried in turn until blocks come.
#define R59       0u                           // a 16-bit sync word
#define SYNC      0xCF5Fu
#define FLAGS     BK4819_INT_FSK_RX
#define TRY_MS    900u
#define LOST_MS   6000u
#define GONE_MS   4000u                        // a call not heard of this long is over
#define WORDS     4u
#define SITES     ((uint8_t)(sizeof SITE / sizeof SITE[0]))
#define GROUPS    (sizeof GROUP / sizeof GROUP[0])
static const uint16_t R58[] = { 0x0307, 0x0309, 0x0305, 0x0301 };
#define MODEMS    4u
#define OFFS      15u                          // 0, -300, +300 ... +-2100 Hz
#define TRIES     (MODEMS * 2u * OFFS)

static uint32_t s_cc, s_try_at, s_word_at, s_next, s_weak_at;
static uint8_t  s_site, s_ch, s_try, s_row, s_digits, s_sel;
static uint16_t s_rssi, s_top, s_good, s_r73, s_rounds, s_hits;
static bool     s_open, s_voice, s_follow, s_locked;
static char     s_typed[8];
static uint32_t s_vfreq, s_want;               // s_want: the talkgroup followed, 0: all

static int32_t offset(void)                    // Hz
{
	int32_t n = (int32_t)(s_try / (MODEMS * 2u));
	return n & 1 ? -150 * (n + 1) : 150 * n;
}

static void stream(void)                       // waits for the sync word
{
	BK4819_WriteRegister(BK4819_REG_59, 0x4000u | R59);
	BK4819_WriteRegister(BK4819_REG_59, R59);
	(void)BK4819_TakeFlags(FLAGS);
	BK4819_WriteRegister(BK4819_REG_59, 0x1000u | R59);
	s_open = false;
	P25_Gap();
}

static void modem(void)
{
	uint16_t r58 = R58[s_try % MODEMS];

	BK4819_WriteRegister(0x73, s_try / MODEMS % 2u ? (uint16_t)(s_r73 | 0x10u) : (uint16_t)(s_r73 & ~0x10u));   // bit 4: no AFC
	BK4819_WriteRegister(BK4819_REG_70, 0x00E0);
	BK4819_WriteRegister(BK4819_REG_72, 49557);  // 4800 * 10.32444
	BK4819_WriteRegister(BK4819_REG_58, r58);
	BK4819_WriteRegister(BK4819_REG_5A, SYNC);
	BK4819_WriteRegister(BK4819_REG_5B, SYNC);
	BK4819_WriteRegister(BK4819_REG_5C, 0x5625); // no CRC of its own
	BK4819_WriteRegister(BK4819_REG_5D, 0xFFE0); // 2 KB
	BK4819_WriteRegister(BK4819_REG_5E, 64u << 3 | WORDS);
	BK4819_WriteRegister(BK4819_REG_3F, (uint16_t)(BK4819_ReadRegister(BK4819_REG_3F) | FLAGS));
	stream();
}

static void modem_off(void)
{
	BK4819_WriteRegister(BK4819_REG_59, 0x4000);
	BK4819_WriteRegister(BK4819_REG_58, 0);
	BK4819_WriteRegister(BK4819_REG_70, 0);
	BK4819_WriteRegister(BK4819_REG_3F, (uint16_t)(BK4819_ReadRegister(BK4819_REG_3F) & ~FLAGS));
	BK4819_WriteRegister(0x73, s_r73);
	(void)BK4819_TakeFlags(FLAGS);
}

static void tune(void)                         // the control channel, with what is tried now
{
	if (!s_cc)
		return;
	(void)RADIO_ProbeRssi((uint32_t)((int32_t)s_cc + offset() / 10), 3200);
	modem();
	s_try_at = s_word_at = gAppsUptimeMs;
	s_good = gP25.good;
}

static void control(uint32_t f)                // another control channel
{
	s_cc = f;
	s_try = 0;
	s_locked = s_voice = false;
	s_hits = 0;
	s_rounds = 0;
	P25_Reset();
	RADIO_ProbeListen(f ? f : 85100000u);      // the wide filter, no tone decoding
	RADIO_ProbeListen(0);
	tune();
}

static uint32_t strongest(void)                // of a site's control channels
{
	uint16_t best = 0;
	uint32_t f = 0;

	for (uint8_t i = 0; i < 4; i++)
		if (SITE[s_site].cc[i]) {
			uint16_t r = RADIO_ProbeRssi(SITE[s_site].cc[i], 3200);
			if (!f || r > best) {
				best = r;
				f = SITE[s_site].cc[i];
				s_ch = i;
			}
		}
	return f;
}

static const char *name_of(uint16_t tg)
{
	for (unsigned i = 0; i < GROUPS; i++)
		if (GROUP[i].tg == tg)
			return GROUP[i].name;
	return 0;
}

static void enter(void)
{
	APP_HoldSaves(true);
	APP_OwnSide();
	s_r73 = BK4819_ReadRegister(0x73);
	RADIO_ProbeBegin();
	control(SITE[0].cc[0] ? strongest() : 0);
}

static void leave(void)
{
	modem_off();
	RADIO_ProbeListen(0);
	RADIO_ProbeEnd();
	APP_HoldSaves(false);
}

static void back(void)                         // from a call to the control channel
{
	s_voice = false;
	RADIO_ProbeListen(0);
	gP25.news = false;
	tune();
}

static void hear(uint32_t f)
{
	if (!f)
		return;
	modem_off();
	RADIO_ProbeListen(f);
	s_vfreq = f;
	s_voice = true;
	s_top = 0;
	s_weak_at = gAppsUptimeMs + 1500u;
}

static AppsResult_t key(KEY_Code_t k)
{
	int d = KEY_Digit(k);

	s_next = 0;
	if (d >= 0 && !s_voice) {
		if (s_digits < 7) {
			s_typed[s_digits++] = (char)('0' + d);
			s_typed[s_digits] = 0;
		}
	} else if (k == KEY_ACT_EXIT) {
		if (s_voice)
			back();
		else if (s_digits)
			s_digits = 0;
		else
			return APPS_EXIT;
	} else if (s_digits && k == KEY_ACT_MENU) {
		uint32_t f = 0;
		for (int i = 0; i < 8; i++)
			f = f * 10u + (i < s_digits ? (uint32_t)(s_typed[i] - '0') : 0u);
		s_digits = 0;
		if (FREQ_OK(f))
			control(f);
		else
			RADIO_Beep(400, 100);
	} else if (k == KEY_ACT_MENU) {
		if (s_voice)
			back();
		else
			hear(gP25.call[s_sel].freq);
	} else if (k == KEY_ACT_UP || k == KEY_ACT_DOWN)
		s_sel = (uint8_t)((s_sel + (k == KEY_ACT_DOWN ? 1 : 5)) % 6);
	else if (k == KEY_AB) {
		s_follow = !s_follow;
		s_want = 0;
	} else if (k == KEY_STAR && gP25.call[s_sel].tg) {      // only this one
		s_want = s_want ? 0 : gP25.call[s_sel].tg;
		s_follow = s_want != 0;
	} else if (k == KEY_VM && SITES > 1 && !s_voice) {
		s_site = (uint8_t)((s_site + 1u) % SITES);
		control(strongest());
	} else if (k == KEY_HASH && SITE[0].cc[0] && !s_voice) {
		do
			s_ch = (uint8_t)((s_ch + 1u) % 4u);
		while (!SITE[s_site].cc[s_ch]);
		control(SITE[s_site].cc[s_ch]);
	}
	return APPS_STAY;
}

static void receive(void)
{
	uint16_t f = BK4819_TakeFlags(FLAGS);

	if (f & BK4819_INT_FSK_SYNC) {
		s_open = true;
		s_hits++;
		s_word_at = gAppsUptimeMs;
	}
	if (f & (BK4819_INT_FSK_FULL | BK4819_INT_FSK_RX_DONE)) {
		for (unsigned i = 0; i < WORDS; i++)
			P25_Word(BK4819_ReadRegister(BK4819_REG_5F), gAppsUptimeMs);
		s_word_at = gAppsUptimeMs;
	}
	if (f & BK4819_INT_FSK_RX_DONE || (s_open && gAppsUptimeMs - s_word_at > 150u))
		stream();
	else if (BK4819_ReadRegister(BK4819_REG_58) != R58[s_try % MODEMS])    // the radio set the chip anew
		modem();
}

static void search(void)
{
	if (gP25.good != s_good) {
		s_good = gP25.good;
		s_locked = true;
		s_try_at = gAppsUptimeMs;
	}
	if (gAppsUptimeMs - s_try_at < (s_locked ? LOST_MS : TRY_MS))
		return;
	if (s_locked)                              // lost: the same once more, then on
		s_locked = false;
	else if (++s_try >= TRIES) {
		s_try = 0;
		s_rounds++;
		if (SITE[0].cc[0]) {
			(void)key(KEY_HASH);
			return;
		}
	}
	tune();
}

static char *hex(char *o, uint32_t v)
{
	unsigned n = 1;

	while (n < 8u && v >> 4 * n)
		n++;
	while (n--) {
		unsigned d = v >> 4 * n & 15u;
		*o++ = (char)(d < 10 ? '0' + d : 'A' + d - 10);
	}
	*o = 0;
	return o;
}

static char *mhz(char *o, uint32_t f)          // 851.0125
{
	o = PutInt(o, (int)(f / 100000u));
	*o++ = '.';
	f = f % 100000u / 10u;
	for (uint32_t k = 1000; k; k /= 10)
		*o++ = (char)('0' + f / k % 10u);
	*o = 0;
	return o;
}

static void row(uint8_t r)
{
	char b[40], *o = b;
	uint16_t color = COLOR_DIM;
	const P25Call_t *c;
	const char *n;

	b[0] = 0;
	if (r == 0) {
		color = COLOR_ACCENT;
		if (s_digits) {
			for (int i = 0; i < s_digits; i++) {
				if (i == 3)
					*o++ = '.';
				*o++ = s_typed[i];
			}
			Put(o, "_  MENU");
		} else if (s_cc) {
			o = mhz(o, s_cc);
			Put(PutInt(Put(o, " "), (int)s_rssi / 2 - 160), " DBM");
		} else
			Put(o, "TYPE A CONTROL CHAN.");
	} else if (r == 1) {
		if (s_voice) {
			color = COLOR_WARN;
			Put(mhz(o, s_vfreq), " NO P25 VOICE");
		} else if (s_locked) {
			color = COLOR_RX;
			if (gP25.sys) {
				o = hex(Put(o, "SYS "), gP25.sys);
				o = PutInt(Put(o, " SITE "), gP25.rfss);
				PutInt(Put(o, "-"), gP25.site);
			} else
				Put(o, "CONTROL CHANNEL");
		} else if (s_cc) {
			o = PutInt(Put(o, "TRY "), s_try + 1);
			o = PutInt(Put(o, "/"), (int)TRIES);
			PutInt(Put(o, " SYNC "), s_hits);
		}
	} else if (r == 2) {
		if (s_locked || gP25.good) {
			o = PutInt(Put(o, "OK "), gP25.good + gP25.again + gP25.fixed);
			PutInt(Put(o, " BAD "), gP25.bad);
		} else if (SITE[0].cc[0])
			Put(o, SITE[s_site].name);
	} else if (r < 9) {
		c = &gP25.call[r - 3u];
		if (c->tg) {
			bool now = gAppsUptimeMs - c->at < GONE_MS;
			n = name_of(c->tg);
			*o++ = r - 3u == s_sel ? '>' : ' ';
			if (n)
				o = Put(o, n);
			else
				o = PutInt(o, c->tg);
			while (o < b + 12)
				*o++ = ' ';
			o = b + 12;
			if (c->freq)
				mhz(o, c->freq);
			else
				*o = 0;
			color = !now ? COLOR_FAINT : c->opts & 0x80u ? COLOR_TX : c->opts & 0x40u ? COLOR_DIM : COLOR_RX;
		}
	} else {
		c = &gP25.call[s_sel];
		color = COLOR_INFO;
		if (c->tg && c->known) {
			o = PutInt(Put(o, "BY "), (int)c->src);
			if (c->opts & 0x80u)
				o = Put(o, " EMERG");
			if (c->opts & 0x40u)
				Put(o, " ENC");
		} else if (c->tg)
			PutInt(Put(o, "GROUP "), c->tg);
		else
			Put(o, "0-9 MENU  FLASH: HELP");
	}
	Print(r, b, color);
}

static AppsResult_t tick(bool full)
{
	if (full) {
		Clear("TRUNK", "");
		s_next = 0;
		s_row = 10;
	}
	if (s_voice) {
		uint16_t r = RADIO_ProbeLevel();
		if (r > s_top)
			s_top = r;
		if (r + 16u >= s_top && r > 40u)
			s_weak_at = gAppsUptimeMs + 1500u;
		if ((int32_t)(gAppsUptimeMs - s_weak_at) >= 0)
			back();
	} else if (s_cc) {
		receive();
		search();
		if (gP25.news && s_follow) {
			for (unsigned i = 0; i < P25_CALLS && !s_voice; i++) {
				const P25Call_t *c = &gP25.call[i];
				if (c->tg && gAppsUptimeMs - c->at < 500u && (!s_want || c->tg == s_want) && !(c->opts & 0x40u))
					hear(c->freq);
			}
		}
		gP25.news = false;
	}
	if (s_row < 10) {                          // one line a time: the modem's bits don't wait
		row(s_row++);
		if (s_row == 10)
			UI_TitleRight(s_voice ? "VOICE" : s_locked ? s_want ? "ONE" : s_follow ? "FOLLOW" : "LOCKED" : s_cc ? "SEARCH" : "", s_voice ? COLOR_WARN : s_locked ? COLOR_RX : COLOR_DIM);
	} else if (gAppsUptimeMs >= s_next) {
		s_next = gAppsUptimeMs + 400u;
		s_row = 0;
		s_rssi = s_cc ? BK4819_GetRSSI() : 0;
	}
	return APPS_STAY;
}

USER_APP_RX("TRUNK", enter, key, tick, leave, "0-9   CONTROL CHANNEL\nMENU  TUNE, HEAR CALL\nUP/DN PICK A CALL\nA/B   FOLLOW CALLS\n*     ONLY THIS GROUP\n#     NEXT CHANNEL\nV/M   NEXT SITE\nP25 VOICE IS NOISE");

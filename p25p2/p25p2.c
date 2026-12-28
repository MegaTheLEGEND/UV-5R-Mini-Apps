// P25-P2: P25 Phase 2 from the receive-audio wire (see ../p25 for the wire). It reads a site's control channel, of either kind (Phase 1,
// or Phase 2's own), goes to each call that is sent in Phase 2 and plays it. The scrambling of such a call is made from the site's
// numbers, which the control channel says: so there is no listening to a voice channel alone, and no mode of the main screen.
//
// On the radio:  MENU follows the control channel on the side's frequency (again: stops)      UP/DN tune
//                5 holds the talkgroup, 6 skips it, 7 and 8 the wire's volume, EXIT stops, or leaves
// From a PC (tools/radiomon.py `!app ...`): t F SEC  follow the control channel on F (10 Hz units; up to 600 s)      s  the totals
//                                           d F SEC  the same, but stay on the control channel
#define APP_NEEDS "SYS_Feature"
#include "app/userapp.h"
#include "app/monitor.h"
#include "driver/bk4819.h"
#include "driver/system.h"
#include "c4fm.h"
#include "tsbk.h"
#include "p2.h"
#include "platform/jl_sdk/fmrx.h"
#include "wirevol.h"
#include "wirecheck.h"

void *malloc(size_t n);
void free(void *p);

#define NLOG    5u
#define NSKIP   8u                                       // talkgroups not followed
#define VQ      48u                                      // voice frames waiting
#define PCMN    2048u                                    // samples of sound kept, 256 ms
#define LEAD    1360u                                    // made before the speaker starts: frames come four at a time, and a gap of 60 ms
#define RX_ROOM (DV_ROOM + MODE_ROOM > C4FM_ROOM ? DV_ROOM + MODE_ROOM : C4FM_ROOM)
#define CALL_WAIT 1500u                                  // ms on a voice channel without any voice before going back,
#define CALL_OVER 1000u                                  // and after its last voice (one said to be over: at once)
#define TRY     2500u                                    // ms without a control channel before it is tried another way

typedef struct { uint16_t tg, secs; uint32_t src, f; uint8_t slot; bool enc; } Call_t;

static void    *s_rx, *s_vroom;
static uint8_t  (*s_vq)[DV_VB];
static int16_t  *s_pcm;
static volatile uint32_t s_pin, s_pout;                  // the sound made, and gone on to the DAC (feed(), in the interrupt)
static volatile bool s_feed;
static volatile uint8_t s_to;                            // the receiver the wire's samples go to: 0 none, 1 Phase 1's, 2 Phase 2's
static uint32_t s_vin, s_vout, s_nvoice, s_vus_max, s_vus_sum, s_vlost, s_got_ms;
static bool     s_sound, s_hold, s_on, s_run, s_cont, s_stay, s_oncall, s_leave;
static uint16_t s_keep2b, s_keep43, s_keep48;
static uint32_t s_freq, s_cc, s_miss, s_next;
static int16_t  s_dbm;
static uint8_t  s_way, s_row, s_nlog, s_no_i;            // s_way: how the control channel is read: 1 Phase 1, 2 Phase 2
static uint16_t s_nac, s_group, s_last_tg;               // s_group: follow this talkgroup alone; 0: every one
static uint32_t s_try, s_try_n, s_call_t, s_heard, s_voice, s_last_end, s_seen, s_nenc, s_nold;
static Call_t   s_log[NLOG], s_c;
static struct { uint16_t tg; uint32_t until; } s_no[NSKIP];   // not followed: encrypted, for a minute; or skipped with key 6 (until 0)

static uint32_t ms(void)                                 // the app's clock stands still while it holds the radio: this one runs
{
	static uint32_t last, rest, total;
	uint32_t now = SYSTEM_Raw(), per = SYSTEM_TicksPerSec() / 1000u;

	if (!per)
		return total;
	rest += now - last;
	last = now;
	total += rest / per;
	rest %= per;
	return total;
}

// ---- what the two receivers hand over ----
void C4FM_Tsbk(const uint8_t m[10]) { s_nac = gC4fm.nac; P25_Tsbk(m, ms()); }
void C4FM_Voice(const uint8_t bits[18]) { (void)bits; }  // Phase 1 voice: the P25 app's
void C4FM_Lc(const uint8_t lc[9]) { (void)lc; }
void C4FM_Es(const uint8_t es[12]) { (void)es; }

void P2_Control(const uint8_t *m, unsigned n)            // Phase 2's messages say what Phase 1's do, several in a row
{
	while (n) {
		uint8_t t[10] = { (uint8_t)(m[0] & 0x3Fu), 0 };
		unsigned op = m[0], len;

		if (op >> 6 == 2u)                               // a maker's own: its length is in it
			len = n > 2u ? m[2] & 63u : 0u;
		else
			len = op == 0x7Bu ? 11u : op == 0x43u ? 8u : op == 0x40u || op == 0x42u || op == 0x70u || (op >= 0x73u && op <= 0x74u) ||
			      (op >= 0x78u && op <= 0x7Du) || op == 0xD6u ? 9u : 0u;
		if (!len || len > n)
			return;
		if (op == 0x40u || op == 0x42u || op == 0x73u || op == 0x74u || op == 0x7Au || op == 0x7Bu || op == 0x7Du) {
			for (unsigned i = 1; i < 9u; i++)
				t[i + 1u] = m[i];
			if (op == 0x7Bu)
				s_nac = (uint16_t)((m[9] << 8 | m[10]) & 0xFFFu);
			P25_Tsbk(t, ms());
		} else if (op == 0x43u) {                        // without the spare byte Phase 1 has here
			t[2] = m[1];
			for (unsigned i = 2; i < 8u; i++)
				t[i + 2u] = m[i];
			P25_Tsbk(t, ms());
		}
		m += len;
		n -= len;
	}
}

void DV_Voice(const uint8_t *bits)
{
	if (!s_vq)
		return;
	if (s_vin - s_vout >= VQ) {
		s_vlost++;
		return;
	}
	for (unsigned i = 0; i < DV_VB; i++)
		s_vq[s_vin % VQ][i] = bits[i];
	s_vin++;
	s_got_ms = ms();
}

// ---- the receiver and the wire ----
static char *fq(char *o, uint32_t f)                     // 85101250 -> "851.01250"
{
	uint32_t r = f % 100000u;

	o = PutInt(o, (int)(f / 100000u));
	*o++ = '.';
	for (uint32_t d = 10000u; d; d /= 10u)
		*o++ = (char)('0' + r / d % 10u);
	*o = 0;
	return o;
}

static int16_t dbm(void) { return (int16_t)((int)(BK4819_ReadRegister(0x67) & 0x1FFu) / 2 - 160); }

static void listen(uint32_t f)                           // the squelch open, the speaker's amplifier off, the receive filters off
{
	if (!s_on) {
		RADIO_ProbeBegin();
		s_keep2b = BK4819_ReadRegister(0x2B);
		s_keep43 = BK4819_ReadRegister(0x43);
		s_keep48 = BK4819_ReadRegister(0x48);
	}
	s_on = true;
	s_freq = f;
	RADIO_ProbeListen(f);
	uint16_t af = BK4819_ReadRegister(0x47);
	RADIO_ProbeListen(0);
	BK4819_WriteRegister(0x47, af);
	BK4819_WriteRegister(0x2B, (uint16_t)(s_keep2b | 0x0700u));
	wv_set();
}

static void feed(void)                                   // the sound on to the system's DAC queue, in the wire's interrupt
{
	while (s_pout != s_pin) {
		uint32_t k = s_pin - s_pout, at = s_pout % PCMN, n;
		if (k > PCMN - at)
			k = PCMN - at;
		n = FMRX_PcmPut(s_pcm + at, k);
		s_pout += n;
		if (n < k)
			break;
	}
}

static void tap(const int16_t *x, uint32_t n)            // in the wire's interrupt (driver/wire.h): into the receiver's ring
{
	if (s_to == 2u)                                      // both find out which way up it is
		DV_Push(x, n);
	else if (s_to == 1u)
		C4FM_Feed24(x, n);
	if (s_feed)
		feed();
}

static void sound_off(void)
{
	s_feed = false;
	if (s_sound)
		FMRX_PcmStop();
	s_sound = false;
	s_vout = s_vin;
	s_pout = s_pin;
}

static void play(void)                                   // with a head start, and again whenever it ran dry: no gaps in the voice
{
	uint32_t have = s_pin - s_pout;

	if (!s_sound || (!have && FMRX_PcmQueued() == 0u))
		s_hold = true, s_feed = false;
	if (s_hold) {
		if (!have || (have < LEAD && (s_vout != s_vin || ms() - s_got_ms < 250u)))
			return;                                      // more of the call is still to come
		if (!s_sound)
			s_sound = FMRX_PcmStart();
		if (!s_sound)
			return;
		s_hold = false;
	}
	s_feed = WIRE_On();
	if (!s_feed)                                         // no interrupt to do it
		feed();
}

static void poll(void)
{
	if (s_to == 2u)
		DV_Poll();
	else if (s_to == 1u)
		C4FM_Poll();
}

static void sound(void)
{
	for (unsigned done = 0; done < (s_vin - s_vout > 6u ? 8u : 3u) && s_vout != s_vin && s_vroom && s_pcm && PCMN - (s_pin - s_pout) >= 160u; done++) {
		int16_t out[160];
		uint32_t t = SYSTEM_Raw(), us;

		VOICE_Frame(s_vq[s_vout++ % VQ], out);
		us = (uint32_t)(((uint64_t)(SYSTEM_Raw() - t) * 1000000u) / SYSTEM_TicksPerSec());
		s_vus_sum += us;
		if (us > s_vus_max)
			s_vus_max = us;
		s_nvoice++;
		for (unsigned i = 0; i < 160u; i++)
			s_pcm[(s_pin + i) % PCMN] = out[i];
		s_pin += 160u;
		poll();                                          // the signal read between: a frame takes 9 ms
	}
	play();
	if (s_sound && s_vout == s_vin && s_pout == s_pin && ms() - s_got_ms > 500u && FMRX_PcmQueued() == 0u)
		sound_off();                                     // the call is over
}

static bool tune(uint32_t f, unsigned to)                // reading f from here on with the one receiver or the other
{
	s_to = 0;
	listen(f);
	BK4819_WriteRegister(0x43, to == 2u ? DV_WIDE : 0x4048);
	C4FM_Reset(0);
	DV_Reset(0);
	if (to == 2u)
		DV_Reset(s_rx);
	else
		C4FM_Reset(s_rx);
	s_to = (uint8_t)to;
	if (!s_cont)
		s_cont = WIRE_Start(tap);
	if (!s_cont)
		s_miss = 0xFFFFFFFFu;
	return s_cont;
}

static void quiet(void)
{
	if (s_cont)
		WIRE_Stop();
	s_cont = false;
	s_to = 0;
	s_run = false;
	sound_off();
	if (!s_on)
		return;
	BK4819_WriteRegister(0x2B, s_keep2b);
	BK4819_WriteRegister(0x43, s_keep43);
	BK4819_WriteRegister(0x48, s_keep48);
	RADIO_ProbeEnd();
	s_on = false;
}

// ---- following a control channel ----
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
	if (!tg || (i < NSKIP && skipped(tg) && until))
		return;
	if (i == NSKIP) {
		i = s_no_i;
		s_no_i = (uint8_t)((s_no_i + 1u) % NSKIP);
	}
	s_no[i].tg = tg;
	s_no[i].until = until;
}

static bool control(void)                                // on the control channel, the way it was read last
{
	s_try = ms();
	s_try_n = gP25.msgs;
	s_oncall = false;
	return tune(s_cc, s_way);
}

static void follow_start(uint32_t f)
{
	s_cc = f;
	P25_Reset();
	s_nac = 0;
	s_last_tg = 0;
	s_seen = ms();
	s_group = 0;
	s_leave = false;
	s_nenc = s_nold = 0;
	for (unsigned i = 0; i < NSKIP; i++)
		s_no[i].tg = 0;
	s_run = control();
}

static void say_call(const char *what, const Call_t *c)
{
	char b[100], *o;

	o = PutInt(Put(Put(b, what), " tg "), c->tg);
	o = PutInt(Put(o, " src "), (int)c->src);
	o = fq(Put(o, " f "), c->f);
	o = PutInt(Put(o, " slot "), c->slot);
	o = PutInt(Put(o, " secs "), c->secs);
	Put(o, c->enc ? " encrypted" : "");
	MON_Line(b);
}

static void follow_turn(bool say)
{
	uint32_t now;

	if (!s_run)
		return;
	poll();
	sound();
	s_miss = WIRE_Filled() + gC4fm.lost + gDv.lost;
	now = ms();
	if (!s_oncall) {
		if (gP25.msgs != s_try_n) {
			s_try_n = gP25.msgs;
			s_try = now;
		} else if (now - s_try > TRY) {
			s_way ^= 3u;
			control();
			return;
		}
		if (s_stay || !gP25.wacn)                        // without the site's numbers a call cannot be read
			return;
		for (unsigned i = 0; i < P25_CALLS; i++) {
			const P25Call_t *g = &gP25.call[i];
			if (!g->tg || (int32_t)(g->at - s_seen) < 0 || !g->freq)
				continue;
			if ((s_group && g->tg != s_group) || skipped(g->tg))
				continue;
			if (g->slots != 2u) {                        // Phase 1 voice: not this app's
				skip(g->tg, (now + 5000u) | 1u);
				s_nold++;
				continue;
			}
			if (g->opts & 0x40u) {                       // nothing to hear
				skip(g->tg, (now + 60000u) | 1u);
				s_nenc++;
				continue;
			}
			if (g->tg == s_last_tg && now - s_last_end < 2000u && !s_group)   // just left it: give the next one a chance
				continue;
			s_c = (Call_t){ g->tg, 0, g->src, g->freq, g->slot, false };
			if (say)
				say_call("@g grant", &s_c);
			P2_Tune(gP25.wacn, gP25.sys, s_nac, g->slot, false);
			s_run = tune(g->freq, 2);
			s_voice = 0;
			s_call_t = s_heard = now;
			s_oncall = true;
			return;
		}
		return;
	}
	if (gDv.voice != s_voice) {
		s_voice = gDv.voice;
		s_heard = now;
	}
	if (gP2.tg) {
		s_c.tg = gP2.tg;
		s_c.src = gP2.src ? gP2.src : s_c.src;
	}
	s_c.enc |= gDv.sealed;
	s_c.secs = (uint16_t)((s_heard - s_call_t + 999u) / 1000u);
	if (gDv.sealed || s_leave) {                         // encrypted: an update does not say so, the call itself does
		if (gDv.sealed)
			skip(s_c.tg, (now + 60000u) | 1u), s_nenc++;
		s_leave = false;
		sound_off();
	} else if (now - s_heard < (s_voice ? CALL_OVER : CALL_WAIT))
		return;
	for (unsigned i = NLOG - 1u; i; i--)
		s_log[i] = s_log[i - 1u];
	s_log[0] = s_c;
	if (s_nlog < NLOG)
		s_nlog++;
	if (say)
		say_call("@g end", &s_c);
	s_last_tg = s_c.tg;
	s_last_end = s_seen = now;
	s_run = control();
}

// ---- the PC ----
static void totals(void)
{
	char b[320], *o;

	o = PutInt(Put(b, "@s way "), s_way);
	o = PutInt(Put(o, " syncs "), (int)(s_to == 2u ? gDv.syncs : gC4fm.syncs));
	o = PutInt(Put(o, " msgs "), (int)gP25.msgs);
	o = PutInt(Put(o, " grants "), (int)gP25.grants);
	o = PutInt(Put(o, " nac "), s_nac);
	o = PutInt(Put(o, " wacn "), (int)gP25.wacn);
	o = PutInt(Put(o, " sys "), gP25.sys);
	o = PutInt(Put(o, " bands "), gP25.bands);
	o = PutInt(Put(o, " enc "), (int)s_nenc);
	o = PutInt(Put(o, " phase1 "), (int)s_nold);
	o = PutInt(Put(o, " macs "), (int)gP2.macs);
	o = PutInt(Put(o, " bad "), (int)gP2.badmacs);
	o = PutInt(Put(o, " voice "), (int)s_nvoice);
	o = PutInt(Put(o, " us "), s_nvoice ? (int)(s_vus_sum / s_nvoice) : 0);
	o = PutInt(Put(o, " max "), (int)s_vus_max);
	o = PutInt(Put(o, " vlost "), (int)s_vlost);
	PutInt(Put(o, " missed "), (int)s_miss);
	MON_Line(b);
}

static const char *num(const char *s, uint32_t *v)
{
	while (*s == ' ')
		s++;
	for (*v = 0; *s >= '0' && *s <= '9'; s++)
		*v = *v * 10u + (uint32_t)(*s - '0');
	return s;
}

static bool command(const char *s0)
{
	uint32_t f, secs, t0 = ms(), n = 0;

	if (!s_rx)
		return false;
	if (*s0 == 's') {
		totals();
		return true;
	}
	if (*s0 != 't' && *s0 != 'd')
		return false;
	num(num(s0 + 1, &f), &secs);
	if (f < 1800000u || f > 130000000u || secs < 1u || secs > 600u)
		return false;
	s_stay = *s0 == 'd';
	follow_start(f);
	while (ms() - t0 < secs * 1000u && s_run) {
		follow_turn(true);
		n++;
		SYSTEM_WatchdogClear();
	}
	totals();
	s_stay = false;
	quiet();
	char b[30];
	PutInt(Put(b, "@t done turns "), (int)n);
	MON_Line(b);
	return true;
}

// ---- on the radio ----
static void enter(void)
{
	wv_load("P25-P2");
	APP_HoldSaves(true);
	APP_OwnSide();
	s_rx = malloc(RX_ROOM);
	s_vroom = malloc(VOICE_ROOM);
	s_vq = malloc(VQ * DV_VB);
	s_pcm = malloc(PCMN * 2u);
	VOICE_Reset(s_vroom);
	s_feed = s_sound = s_on = s_run = s_cont = s_stay = false;
	s_vin = s_vout = s_pin = s_pout = 0;
	s_nvoice = s_vus_max = s_vus_sum = s_vlost = 0;
	s_way = 1;
	s_nlog = 0;
	P25_Reset();
	gMonApp = command;
}

static void leave(void)
{
	wv_save();
	gMonApp = 0;
	quiet();
	C4FM_Reset(0);
	DV_Reset(0);
	VOICE_Reset(0);
	free(s_pcm);
	free(s_vq);
	free(s_vroom);
	free(s_rx);
	s_pcm = 0;
	s_vq = 0;
	s_vroom = 0;
	s_rx = 0;
	APP_HoldSaves(false);
}

static AppsResult_t key(KEY_Code_t k)
{
	uint16_t tg = s_oncall ? s_c.tg : s_last_tg;

	if (k != KEY_ACT_EXIT)
		wc_look(!s_on);
	if (wv_key(k, s_on))
		return APPS_STAY;
	if (k == KEY_ACT_EXIT) {
		if (!s_run)
			return APPS_EXIT;
		quiet();
		return APPS_STAY;
	}
	if (!s_rx || !s_vroom || !s_vq || !s_pcm)
		return APPS_STAY;
	if (k == KEY_UP || k == KEY_DOWN) {
		APP_Step(k == KEY_UP ? 1 : -1);
		if (s_run)
			sound_off(), follow_start(gVfo.freq);
	} else if (k == KEY_ACT_MENU) {
		if (s_run)
			quiet();
		else
			follow_start(gVfo.freq);
	} else if (k == KEY_5 && s_run) {                    // hold the call's talkgroup, or the last one's; again: every one
		s_group = s_group ? 0 : tg;
	} else if (k == KEY_6 && s_run) {                    // not this one any more
		skip(tg, 0);
		if (s_group == tg)
			s_group = 0;
		s_leave = s_oncall;
	}
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	char b[48], *o = b;

	if (wc_tick(!s_on))
		full = true;
	if (full) {
		Clear("P25 PHASE 2", wc_title());
		s_row = 0;
	}
	follow_turn(false);
	if (s_row >= 10u) {
		if (gAppsUptimeMs < s_next)
			return APPS_STAY;
		s_next = gAppsUptimeMs + 500u;
		s_row = 0;
		if (s_on)
			s_dbm = dbm();
	}
	b[0] = 0;
	switch (s_row) {
	case 0:
		if (!s_rx || !s_vroom || !s_vq || !s_pcm)
			Put(b, "NO ROOM");
		else if (!s_run)
			Put(b, "MENU: FOLLOW THE SITE");
		else if (s_oncall)
			Put(PutInt(Put(b, "TG "), s_c.tg), gDv.sealed ? " ENC" : "");
		else if (s_group)
			PutInt(Put(b, "HOLD "), s_group);
		else
			Put(b, !gP25.msgs ? "LOOKING FOR A SITE" : !gP25.wacn ? "READING THE SITE" : "WAITING FOR A CALL");
		break;
	case 1:
		o = fq(b, s_on ? s_freq : gVfo.freq);
		if (s_on)
			Put(PutInt(Put(o, " "), s_dbm), " DBM");
		break;
	case 2:
		if (s_run && gP25.msgs)
			PutInt(Put(b, s_way == 2u ? "PHASE 2 SITE " : "SITE "), gP25.site);
		break;
	case 3:
		if (s_run) {
			o = PutInt(Put(b, "CALLS "), (int)gP25.grants);
			o = PutInt(Put(o, " ENC "), (int)s_nenc);
			PutInt(Put(o, " P1 "), (int)s_nold);
		}
		break;
	case 9:
		PutInt(Put(b, "5HOLD 6SKIP 7/8WIRE "), s_wv);
		break;
	default: {
		unsigned i = s_row - 4u;
		if (i < s_nlog) {
			const Call_t *c = &s_log[i];
			o = PutInt(Put(PutInt(b, c->tg), " "), c->secs);
			Put(o, c->enc ? "S ENC" : "S");
		}
	}
	}
	Print(s_row, b, s_row < 4u ? COLOR_TEXT : COLOR_DIM);
	s_row++;
	return APPS_STAY;
}

USER_APP_RX("P25-P2", enter, key, tick, leave,
            "TUNE TO THE CONTROL\nCHANNEL, THEN MENU\nUP/DN  TUNE\n5  HOLD THIS GROUP\n6  SKIP THIS GROUP\n7/8  WIRE VOLUME\nEXIT  STOP/LEAVE\nNEEDS THE RX WIRE");

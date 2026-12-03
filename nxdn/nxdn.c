// NXDN: NXDN48 (2400 symbols a second) and NXDN96 (4800), read from the receive-audio wire (PC6, pin 34; the system's sampler, WIRE_Start) and
// decoded here; the voice (AMBE+2, by mbelib, ISC: MBELIB-COPYRIGHT) on the speaker. The frame layout is from MMDVMHost's and
// DSD-FME's descriptions (both GPL; nothing of their code is here). Receive only; encrypted calls are not decoded.
// On the radio: MENU listens on the side's frequency until MENU again, the counts live on the screen; UP / DOWN tune (the
// next channel or step, as on the main screen); * turns the levels upside down.
// From the PC (radiomon `!app ...`; the radio does nothing else meanwhile):
//   f F       listen on F (10 Hz units), squelch open, receive filters off      x   stop
//   l SEC     decode that long (up to 40)                                        s   the totals
//   i         levels upside down or not                                          v K the voice frame K kept (hex)
//   n         scan the memory channels once (2 s a channel, both levels), a line each
//   w LO HI   sweep LO..HI (10 Hz units, 6.25 kHz steps, at most 2 MHz): channels over the RSSI line get decoded
//   c K       the control message K kept (hex, 19 bytes: 147 bits, type first)
//   t F SEC   trunk: follow the control channel on F for SEC seconds (at most 600); @g lines for each call
//   m CH F    channel number CH is on F (10 Hz units)          p   voice frames to the PC as they come (@a), on / off
//   g         the channel map, the carriers to learn from, the last calls
//   r         NXDN48 or NXDN96 (9600: the same frames, twice as fast, the wide filter)
//   o         the voice on the speaker on / off (on at the start)
// On the radio: 3 follows the strongest control channel the scan found; 9 switches 48 / 96.
// On the radio: 1 scans the memory channels round and round, 2 sweeps 450-470 MHz, EXIT stops a scan.
#define APP_VERSION "1.4"
#define APP_MODES "NXDN48,NXDN96"                        // MODULATION offers both (system 1.0.16): gAppModeIdx says which
#define APP_NEEDS "gAppModeIdx"                          // (and APP_ModeSay, who talks, from 1.0.12)
#include "app/userapp.h"
#include "app/monitor.h"
#include "bsp/ac695n.h"
#include "driver/bk4819.h"
#include "driver/gpio.h"
#include "driver/system.h"
#include "platform/jl_sdk/fmrx.h"
#include "store/channels.h"
#include "nxdn.h"
#include "avoice.h"

void *malloc(size_t n);
void free(void *p);

#define KEEP    24u                                     // voice frames kept for the PC
#define KEEPC   16u                                     // control messages kept for the PC

static void    *s_rx;
static uint8_t (*s_vf)[9];
static uint8_t (*s_cm)[19];
static uint32_t s_nc;
static bool     s_stream;                                // voice frames to the PC as they come
static uint32_t s_nv, s_miss, s_freq, s_secs;
static uint16_t s_keep2b, s_keep48;
static bool     s_on, s_run;

// voice: frames queued as they come, made into sound one at a time between the decoder's turns, the sound handed to the
// system's DAC queue as it empties
#define VQ      24u
#define PCMN    2048u                                    // samples kept, 256 ms
static uint8_t  (*s_vq)[9];
static int16_t  *s_pcm;
static void     *s_vroom;
static uint32_t s_vin, s_vout, s_pin, s_pout, s_nvoice, s_vus_max, s_vus_sum, s_vlost;
static bool     s_play = true, s_sound;

void NXDN_Voice(const uint8_t bits[9])
{
	if (!s_vf)
		return;
	for (unsigned i = 0; i < 9u; i++)
		s_vf[s_nv % KEEP][i] = bits[i];
	s_nv++;
	if (s_play && s_vq) {
		if (s_vin - s_vout < VQ) {
			for (unsigned i = 0; i < 9u; i++)
				s_vq[s_vin % VQ][i] = bits[i];
			s_vin++;
		} else
			s_vlost++;
	}
	if (s_stream) {
		static const char H[] = "0123456789ABCDEF";
		char b[24], *o = b;
		*o++ = '@'; *o++ = 'a'; *o++ = ' ';
		for (unsigned i = 0; i < 9u; i++) {
			*o++ = H[bits[i] >> 4];
			*o++ = H[bits[i] & 15u];
		}
		*o = 0;
		MON_Line(b);
	}
}

void NXDN_Cac(const uint8_t msg[19])
{
	if (!s_cm)
		return;
	for (unsigned i = 0; i < 19u; i++)
		s_cm[s_nc % KEEPC][i] = msg[i];
	s_nc++;
}

static const char *num(const char *s, uint32_t *v)
{
	while (*s == ' ')
		s++;
	for (*v = 0; *s >= '0' && *s <= '9'; s++)
		*v = *v * 10u + (uint32_t)(*s - '0');
	return s;
}

static void listen(uint32_t f)
{
	if (!s_on) {
		RADIO_ProbeBegin();
		s_keep2b = BK4819_ReadRegister(0x2B);
		s_keep48 = BK4819_ReadRegister(0x48);
	}
	s_on = true;
	s_freq = f;
	RADIO_ProbeListen(f);
	BK4819_WriteRegister(0x2B, (uint16_t)(s_keep2b | 0x0700u));
	BK4819_WriteRegister(0x43, gNxdn96 ? 0x3028 : 0x4048);   // narrow for NXDN48 (about 4 kHz), wide for NXDN96 (BK4819_SetFilterBandwidth)
	BK4819_WriteRegister(0x48, 0xB3B0);                  // the chip's own sound down (its DAC gain 0): the raw signal hardly heard,
}                                                        // the decoded voice over it; the wire still decodes

static void quiet(void)
{
	if (!s_on)
		return;
	BK4819_WriteRegister(0x2B, s_keep2b);
	BK4819_WriteRegister(0x48, s_keep48);
	RADIO_ProbeEnd();
	s_on = false;
}

static uint32_t ms(void) { return (uint32_t)((uint64_t)SYSTEM_Raw() * 1000u / SYSTEM_TicksPerSec()); }

// capture for the PC (k, d): the wire's samples, two added into one (12 000 a second), round and round until a signal comes
static uint16_t *s_cap;
static uint32_t s_ncap, s_cin, s_cend;
static volatile bool s_capon;

static void tap(const int16_t *x, uint32_t n)            // in the wire's interrupt
{
	NXDN_Push(x, n);
	if (s_capon)
		for (uint32_t i = 0; i + 1u < n; i += 2u)
			s_cap[s_cin++ % s_ncap] = (uint16_t)(x[i] + x[i + 1u]);
}

static void sound(void)                                  // one voice frame into sound if there is room; the sound on to the DAC
{
	if (s_vout != s_vin && s_vroom && s_pcm && PCMN - (s_pin - s_pout) >= 160u) {
		int16_t out[160];
		uint32_t t = SYSTEM_Raw(), us;

		AVOICE_Frame(s_vq[s_vout++ % VQ], out);
		us = (uint32_t)(((uint64_t)(SYSTEM_Raw() - t) * 1000000u) / SYSTEM_TicksPerSec());
		s_vus_sum += us;
		if (us > s_vus_max)
			s_vus_max = us;
		s_nvoice++;
		if (!s_sound)
			s_sound = FMRX_PcmStart();
		for (unsigned i = 0; i < 160u; i++)
			s_pcm[s_pin++ % PCMN] = out[i];
	}
	while (s_sound && s_pout != s_pin) {
		uint32_t k = s_pin - s_pout, at = s_pout % PCMN, n;
		if (k > PCMN - at)
			k = PCMN - at;
		n = FMRX_PcmPut(s_pcm + at, k);
		s_pout += n;
		if (n < k)
			break;
	}
}

static void sound_end(void)                              // the amplifier off once what was made has played
{
	if (s_sound && s_vout == s_vin && s_pout == s_pin && FMRX_PcmQueued() == 0u) {
		FMRX_PcmStop();
		s_sound = false;
	}
}

static void decode_ms(uint32_t len)                      // the wire's samples through the decoder for len ms; the radio waits meanwhile
{
	uint32_t t0 = ms();

	NXDN_Reset(s_rx);
	s_nv = s_nc = 0;
	if (!WIRE_Start(tap)) {
		s_miss = 0xFFFFFFFFu;
		return;
	}
	while (ms() - t0 < len) {
		NXDN_Poll();
		sound();
		SYSTEM_WatchdogClear();
	}
	WIRE_Stop();
	NXDN_Poll();
	s_miss = WIRE_Filled() + gNxdn.lost;
	while (s_vout != s_vin || (s_sound && s_pout != s_pin)) {   // what came still plays (a few hundred ms at most)
		sound();
		SYSTEM_WatchdogClear();
	}
	sound_end();
}

static int16_t dbm(void);

// k secs: wait up to secs for a frame whose SACCH or CAC passes its CRC (noise never does), the decoder running; keep half
// the capture before it and after it, half each
static void capture(uint32_t secs)
{
	static const uint32_t TRY[4] = { 16384u, 12288u, 8192u, 4096u };
	uint32_t t0 = ms(), trig = 0, tms = 0;

	free(s_cap);
	s_cap = 0;
	for (unsigned i = 0; i < 4u && !s_cap; i++)
		s_cap = malloc(TRY[i] * 2u), s_ncap = TRY[i];
	if (!s_cap)
		return;
	NXDN_Reset(s_rx);
	s_nv = s_nc = 0;
	s_cin = 0;
	s_capon = true;
	if (!WIRE_Start(tap)) {
		s_capon = false;
		return;
	}
	while (ms() - t0 < secs * 1000u) {
		NXDN_Poll();
		sound();
		SYSTEM_WatchdogClear();
		if (!tms) {
			if (gNxdn.sacch_ok + gNxdn.cac_ok) {
				tms = ms();
				trig = s_cin;
			}
		} else if (s_cin - trig >= s_ncap / 2u)           // half before it, half after
			break;
	}
	s_capon = false;
	WIRE_Stop();
	NXDN_Poll();
	s_cend = s_cin;
	sound_end();
}

static void decode(uint32_t secs)
{
	decode_ms(secs * 1000u);
	s_secs = secs;
}

// ---- the scanner ----
// the memory channels in NXDN's bands (VHF, UHF), one after the other from n; 0: none
static uint32_t chan_after(int *n)
{
	Channel_t c;

	for (unsigned k = 0; k < CHANNEL_COUNT; k++) {
		int m = CHANNEL_Next(*n, 1);
		if (m < 0)
			return 0;
		*n = m;
		if (CHANNEL_Load((uint16_t)m, &c) && ((c.rx >= 13600000u && c.rx <= 17400000u) || (c.rx >= 40000000u && c.rx <= 48000000u)))
			return c.rx;
	}
	return 0;
}
#define NHIT    6u
#define LINE    (-102)                                   // dBm: the sweep decodes channels over this

typedef struct { uint32_t f; int16_t dbm; uint8_t syncs, rcch, sacch, inv; } Hit_t;
static Hit_t    s_hit[NHIT];
static uint8_t  s_nh, s_mode;                            // 0 still, 1 list, 2 sweep
static uint32_t s_at, s_now;
static int16_t  s_dbm;

static void wait_ms(uint32_t ms)
{
	uint32_t t0 = SYSTEM_Raw(), n = (uint32_t)(((uint64_t)SYSTEM_TicksPerSec() * ms) / 1000u);
	while (SYSTEM_Raw() - t0 < n)
		;
}

static int16_t dbm(void)
{
	return (int16_t)((int)(BK4819_ReadRegister(0x67) & 0x1FFu) / 2 - 160);
}

static bool nxdn_seen(void)                              // control channel: LICH says RCCH most frames; traffic: SACCH checksums
{
	return gNxdn.sacch_ok >= 2u || (gNxdn.rcch >= 10u && gNxdn.rcch * 2u > gNxdn.syncs);
}

static char *fq(char *o, uint32_t f)                     // 45012500 -> "450.12500"
{
	uint32_t r = f % 100000u, d = 10000u;
	o = PutInt(o, (int)(f / 100000u));
	*o++ = '.';
	for (; d; d /= 10u)
		*o++ = (char)('0' + r / d % 10u);
	*o = 0;
	return o;
}

static void keep_hit(uint32_t f)
{
	unsigned i;
	for (i = 0; i < s_nh && s_hit[i].f != f; i++)
		;
	if (i == s_nh) {
		if (s_nh < NHIT)
			s_nh++;
		else
			for (i = 0; i + 1u < NHIT; i++)          // full: forget the oldest
				s_hit[i] = s_hit[i + 1u];
		i = s_nh - 1u;
	}
	s_hit[i].f = f;
	s_hit[i].dbm = s_dbm;
	s_hit[i].syncs = (uint8_t)(gNxdn.syncs > 255u ? 255u : gNxdn.syncs);
	s_hit[i].rcch = (uint8_t)(gNxdn.rcch > 255u ? 255u : gNxdn.rcch);
	s_hit[i].sacch = (uint8_t)(gNxdn.sacch_ok > 255u ? 255u : gNxdn.sacch_ok);
	s_hit[i].inv = gNxdnInvert;
}

static bool probe(uint32_t f, bool say)                  // 2 s each way up; true when NXDN was heard
{
	char b[110], *o;
	bool inv0 = gNxdnInvert, got = false;

	listen(f);
	s_now = f;
	wait_ms(60);
	s_dbm = dbm();
	for (unsigned t = 0; t < 2u && !got; t++) {
		gNxdnInvert = t ? !inv0 : inv0;
		decode_ms(2000);
		got = nxdn_seen();
		if (say) {
			o = fq(Put(b, "@n "), f);
			o = PutInt(Put(o, " dbm "), s_dbm);
			o = PutInt(Put(o, " syncs "), (int)gNxdn.syncs);
			o = PutInt(Put(o, " lich "), (int)gNxdn.lich_ok);
			o = PutInt(Put(o, " rcch "), (int)gNxdn.rcch);
			o = PutInt(Put(o, " sacch "), (int)gNxdn.sacch_ok);
			o = PutInt(Put(o, " inv "), gNxdnInvert);
			Put(o, got ? " NXDN" : "");
			MON_Line(b);
		}
	}
	if (got)
		keep_hit(f);
	else
		gNxdnInvert = inv0;
	return got;
}


// ---- trunking: sit on a control channel, follow its call grants to the traffic channel ----
#define NMAP    16u
#define NCAND   24u
#define NLOG    5u

typedef struct { uint16_t ch; uint32_t f; } Map_t;
typedef struct { uint16_t src, dst, ch; uint8_t secs, cipher; } Call_t;
static Map_t    s_map[NMAP];
static uint32_t s_cand[NCAND];
static Call_t   s_log[NLOG];
static uint8_t  s_nmap, s_ncand, s_nlog;
static uint32_t s_cc;                                    // the control channel being followed

static void add_cand(uint32_t f)                         // a carrier the sweep saw: maybe a traffic channel
{
	for (unsigned i = 0; i < s_ncand; i++)
		if (s_cand[i] + 625u >= f && f + 625u >= s_cand[i])
			return;
	if (s_ncand < NCAND)
		s_cand[s_ncand++] = f;
}

static uint32_t map_get(uint16_t ch)
{
	for (unsigned i = 0; i < s_nmap; i++)
		if (s_map[i].ch == ch)
			return s_map[i].f;
	return 0;
}

static void map_put(uint16_t ch, uint32_t f)
{
	unsigned i;
	for (i = 0; i < s_nmap && s_map[i].ch != ch; i++)
		;
	if (i == s_nmap) {
		if (s_nmap == NMAP)
			return;
		s_nmap++;
	}
	s_map[i].ch = ch;
	s_map[i].f = f;
}

static void say_call(const char *what, const Call_t *c, uint32_t f)
{
	char b[90], *o;

	o = Put(b, what);
	o = PutInt(Put(o, " from "), c->src);
	o = PutInt(Put(o, " to "), c->dst);
	o = PutInt(Put(o, " ch "), c->ch);
	o = fq(Put(o, " f "), f);
	o = PutInt(Put(o, " secs "), c->secs);
	PutInt(Put(o, " cipher "), c->cipher);
	MON_Line(b);
}

static uint32_t learn(uint16_t ch)                       // a grant to a channel not known yet: the carrier that just came up
{
	char b[60], *o;
	uint32_t best = 0;
	int16_t top = LINE;

	for (unsigned i = 0; i < s_ncand; i++) {
		if (s_cand[i] == s_cc)
			continue;
		listen(s_cand[i]);
		wait_ms(25);
		int16_t d = dbm();
		if (d > top) {
			top = d;
			best = s_cand[i];
		}
	}
	if (!best)
		return 0;
	listen(best);
	decode_ms(500);
	if (!gNxdn.rtch)                                     // no traffic frames there: not it
		return 0;
	map_put(ch, best);
	o = PutInt(Put(b, "@m learnt ch "), ch);
	fq(Put(o, " f "), best);
	MON_Line(b);
	return best;
}

static void follow(uint16_t src, uint16_t dst, uint16_t ch, bool say)   // on the traffic channel until it goes quiet (60 s at most)
{
	Call_t c = { src, dst, ch, 0, 0 };
	uint32_t f = map_get(ch);

	if (!f)
		f = learn(ch);
	if (!f) {
		if (say)
			say_call("@g unknown", &c, 0);
		return;
	}
	if (say)
		say_call("@g grant", &c, f);
	listen(f);
	s_now = f;
	for (unsigned k = 0; k < 60u; k++) {                // a second at a time
		decode_ms(1000);
		if (gNxdn.rtch == 0)
			break;
		if (gNxdn.calls) {
			c.src = gNxdn.src;
			c.dst = gNxdn.dst;
			c.cipher = gNxdn.cipher;
		}
		c.secs = (uint8_t)(k + 1u);
	}
	for (unsigned i = NLOG - 1u; i; i--)
		s_log[i] = s_log[i - 1u];
	s_log[0] = c;
	if (s_nlog < NLOG)
		s_nlog++;
	if (say)
		say_call("@g end", &c, f);
	listen(s_cc);
	s_now = s_cc;
}

static void trunk_step(bool say)                         // a second on the control channel; a grant is followed at once
{
	listen(s_cc);
	s_now = s_cc;
	s_dbm = dbm();
	decode_ms(1000);
	if (gNxdn.grants && (gNxdn.g_type == 0x04u || gNxdn.g_type == 0x05u))
		follow(gNxdn.g_src, gNxdn.g_dst, gNxdn.g_ch, say);
}

static uint32_t sweep(uint32_t lo, uint32_t hi, uint32_t most, bool say)   // RSSI from lo; returns where it stopped
{
	char b[60], *o;
	uint32_t f = lo, n = 0;

	for (; f <= hi && n < most; f += 625u, n++) {
		listen(f);
		s_now = f;
		wait_ms(25);
		s_dbm = dbm();
		SYSTEM_WatchdogClear();
		if (s_dbm < LINE)
			continue;
		add_cand(f);
		if (say) {
			o = fq(Put(b, "@w "), f);
			PutInt(Put(o, " dbm "), s_dbm);
			MON_Line(b);
		}
		probe(f, say);
	}
	return f;
}


static void totals(void)
{
	char b[130], *o;

	o = PutInt(Put(b, "@n syncs "), (int)gNxdn.syncs);
	o = PutInt(Put(o, " lich "), (int)gNxdn.lich_ok);
	o = PutInt(Put(o, " bad "), (int)gNxdn.lich_bad);
	o = PutInt(Put(o, " sacch "), (int)gNxdn.sacch_ok);
	o = PutInt(Put(o, " bad "), (int)gNxdn.sacch_bad);
	o = PutInt(Put(o, " rcch "), (int)gNxdn.rcch);
	o = PutInt(Put(o, " rtch "), (int)gNxdn.rtch);
	o = PutInt(Put(o, " voice "), (int)gNxdn.voice);
	o = PutInt(Put(o, " ran "), gNxdn.ran);
	o = PutInt(Put(o, " calls "), (int)gNxdn.calls);
	o = PutInt(Put(o, " src "), gNxdn.src);
	o = PutInt(Put(o, " dst "), gNxdn.dst);
	o = PutInt(Put(o, " missed "), (int)s_miss);
	PutInt(Put(o, " inv "), gNxdnInvert);
	MON_Line(b);
	o = PutInt(Put(b, "@c cac "), (int)gNxdn.cac_ok);
	o = PutInt(Put(o, " bad "), (int)gNxdn.cac_bad);
	o = PutInt(Put(o, " kept "), (int)s_nc);
	o = PutInt(Put(o, " type "), gNxdn.cmsg);
	o = PutInt(Put(o, " loc "), (int)gNxdn.loc);
	o = PutInt(Put(o, " cc "), gNxdn.cc1);
	o = PutInt(Put(o, " grants "), (int)gNxdn.grants);
	o = PutInt(Put(o, " gtype "), gNxdn.g_type);
	o = PutInt(Put(o, " from "), gNxdn.g_src);
	o = PutInt(Put(o, " to "), gNxdn.g_dst);
	PutInt(Put(o, " ch "), gNxdn.g_ch);
	MON_Line(b);
	o = PutInt(Put(b, "@o voice "), (int)s_nvoice);
	o = PutInt(Put(o, " us "), s_nvoice ? (int)(s_vus_sum / s_nvoice) : 0);
	o = PutInt(Put(o, " max "), (int)s_vus_max);
	o = PutInt(Put(o, " vlost "), (int)s_vlost);
	PutInt(Put(o, " on "), s_play);
	MON_Line(b);
}

static void live(bool on);

static bool command(const char *s0)
{
	char b[80], *o;
	uint32_t v;

	if (!s_rx || !s_vf || !s_cm)
		return false;
	if (*s0 == 'f' || *s0 == 'x' || *s0 == 'l' || *s0 == 'k' || *s0 == 't' || *s0 == 'n' || *s0 == 'w')
		live(false);                                     // these tune or take the wire themselves
	switch (*s0) {
	case 'c': {
		static const char H[] = "0123456789ABCDEF";
		num(s0 + 1, &v);
		if (v >= KEEPC || v >= s_nc)
			return false;
		const uint8_t *m = s_cm[(s_nc > KEEPC ? s_nc - KEEPC + v : v) % KEEPC];
		o = PutInt(Put(b, "@k "), (int)v);
		*o++ = ' ';
		for (unsigned i = 0; i < 19u; i++) {
			*o++ = H[m[i] >> 4];
			*o++ = H[m[i] & 15u];
		}
		*o = 0;
		MON_Line(b);
		return true;
	}
	case 'f':
		num(s0 + 1, &v);
		if (v < 1800000u || v > 130000000u)
			return false;
		listen(v);
		PutInt(Put(b, "@f "), (int)v);
		MON_Line(b);
		return true;
	case 'x':
		quiet();
		MON_Line("@x");
		return true;
	case 'i':
		gNxdnInvert = !gNxdnInvert;
		totals();
		return true;
	case 'l':
		num(s0 + 1, &v);
		if (v < 1u || v > 40u)
			return false;
		decode(v);
		totals();
		return true;
	case 's':
		totals();
		return true;
	case 'k':
		num(s0 + 1, &v);
		if (v < 1u || v > 300u)
			return false;
		capture(v);
		o = PutInt(Put(b, "@k n "), (int)(s_cap ? (s_cend < s_ncap ? s_cend : s_ncap) : 0));
		PutInt(Put(o, " dbm "), dbm());
		MON_Line(b);
		totals();
		return true;
	case 'd': {                                           // d i: the capture's line i, 16 samples in hex, oldest first
		static const char H[] = "0123456789ABCDEF";
		uint32_t have = s_cend < s_ncap ? s_cend : s_ncap, first = s_cend - have;
		num(s0 + 1, &v);
		if (!s_cap || v * 16u >= have)
			return false;
		o = PutInt(Put(b, "@d "), (int)v);
		*o++ = ' ';
		for (uint32_t i = v * 16u; i < v * 16u + 16u && i < have; i++) {
			uint16_t w = s_cap[(first + i) % s_ncap];
			*o++ = H[w >> 12 & 15u]; *o++ = H[w >> 8 & 15u]; *o++ = H[w >> 4 & 15u]; *o++ = H[w & 15u];
		}
		*o = 0;
		MON_Line(b);
		return true;
	}
	case 't': {
		uint32_t secs, t0;
		num(num(s0 + 1, &v), &secs);
		if (v < 40000000u || v > 48000000u || secs < 1u || secs > 600u)
			return false;
		s_cc = v;
		t0 = gAppsUptimeMs;
		for (uint32_t k = 0; k < secs && gAppsUptimeMs - t0 < secs * 1000u; k++)
			trunk_step(true);
		quiet();
		MON_Line("@t done");
		return true;
	}
	case 'm': {
		uint32_t f;
		num(num(s0 + 1, &v), &f);
		if (v > 1023u || f < 40000000u || f > 48000000u)
			return false;
		map_put((uint16_t)v, f);
		MON_Line("@m ok");
		return true;
	}
	case 'r':
		gNxdn96 = !gNxdn96;
		if (s_on)
			listen(s_freq);
		MON_Line(gNxdn96 ? "@r 96" : "@r 48");
		return true;
	case 'o':
		s_play = !s_play;
		MON_Line(s_play ? "@o voice on" : "@o voice off");
		return true;
	case 'p':
		s_stream = !s_stream;
		MON_Line(s_stream ? "@p on" : "@p off");
		return true;
	case 'g':
		for (unsigned i = 0; i < s_nmap; i++) {
			o = PutInt(Put(b, "@m ch "), s_map[i].ch);
			fq(Put(o, " f "), s_map[i].f);
			MON_Line(b);
		}
		for (unsigned i = 0; i < s_ncand; i++) {
			fq(Put(b, "@q "), s_cand[i]);
			MON_Line(b);
		}
		for (unsigned i = 0; i < s_nlog; i++)
			say_call("@l", &s_log[i], map_get(s_log[i].ch));
		MON_Line("@g done");
		return true;
	case 'n':
		{
			int n = -1, first = -1;
			uint32_t f;
			while ((f = chan_after(&n)) != 0 && n != first) {
				if (first < 0)
					first = n;
				probe(f, true);
			}
		}
		quiet();
		MON_Line("@n done");
		return true;
	case 'w': {
		uint32_t hi;
		num(num(s0 + 1, &v), &hi);
		if (v < 40000000u || hi > 48000000u || hi < v || hi - v > 200000u)
			return false;
		sweep(v, hi, 0xFFFFFFFFu, true);
		quiet();
		MON_Line("@w done");
		return true;
	}
	case 'v': {
		static const char H[] = "0123456789ABCDEF";
		num(s0 + 1, &v);
		if (v >= KEEP || v >= s_nv)
			return false;
		o = PutInt(Put(b, "@v "), (int)v);
		*o++ = ' ';
		for (unsigned i = 0; i < 9u; i++) {
			*o++ = H[s_vf[(s_nv > KEEP ? s_nv - KEEP + v : v) % KEEP][i] >> 4];
			*o++ = H[s_vf[(s_nv > KEEP ? s_nv - KEEP + v : v) % KEEP][i] & 15u];
		}
		*o = 0;
		MON_Line(b);
		return true;
	}
	}
	return false;
}

// ---- as a mode of the main screen (MODULATION: this app's name) ----
// The system enters the app with gAppMode set (the main screen's frequency, already tuned) and leaves it at once; it then goes on
// here in the background: the wire's samples through the decoder, the voice on the speaker. Ended (tick(false)) when another app
// opens or the side, its mode or frequency changes; the radio's own settings back with RADIO_Apply.
static bool     s_vmode;
static uint32_t s_vm_ms, s_vm_flip, s_vm_syncs, s_vm_calls, s_vm_said;

static void vm_who(void)                                 // who talks, on the main screen once a call (as other radios show it)
{
	uint32_t now = (uint32_t)gNxdn.dst << 16 ^ gNxdn.src ^ (gNxdn.cipher ? 0x80000000u : 0u);
	char b[24], *o;

	if (gNxdn.calls == s_vm_calls || now == s_vm_said)
		return;
	s_vm_calls = gNxdn.calls;
	s_vm_said = now;
	o = PutInt(Put(b, "GRP "), gNxdn.dst);
	if (gNxdn.cipher)
		Put(o, " ENCRYPTED");
	else
		PutInt(Put(o, " FROM "), gNxdn.src);
	APP_ModeSay(b, gNxdn.cipher ? COLOR_WARN : COLOR_INFO);
}

static void vm_regs(void)                                // the receive filters off, 12.5 kHz, the chip's own sound down; again after the radio
{
	uint16_t r = BK4819_ReadRegister(0x2B);

	if ((r & 0x0700u) != 0x0700u)
		BK4819_WriteRegister(0x2B, (uint16_t)(r | 0x0700u));
	if (BK4819_ReadRegister(0x43) != (gNxdn96 ? 0x3028u : 0x4048u))
		BK4819_WriteRegister(0x43, gNxdn96 ? 0x3028 : 0x4048);
	r = BK4819_ReadRegister(0x48);
	if (r & 0xFu)
		BK4819_WriteRegister(0x48, (uint16_t)(r & ~0xFu));
}

static void vm_free(void)
{
	WIRE_Stop();
	NXDN_Reset(0);
	if (s_sound)
		FMRX_PcmStop();
	s_sound = false;
	AVOICE_Reset(0);
	free(s_pcm);
	free(s_vq);
	free(s_vroom);
	free(s_rx);
	s_pcm = 0;
	s_vq = 0;
	s_vroom = 0;
	s_rx = 0;
}

static void vm_end(void)
{
	if (!s_vmode)
		return;
	vm_free();
	RADIO_Apply();
	s_vmode = false;
}

static void vm_tick(bool run)
{
	uint32_t now;

	if (!run) {
		vm_end();
		return;
	}
	NXDN_Poll();
	sound();
	vm_who();
	now = ms();
	if (now - s_vm_ms >= 250u) {
		s_vm_ms = now;
		vm_regs();
		if (s_vout == s_vin && s_pout == s_pin)
			sound_end();
	}
	if (now - s_vm_flip >= 2000u) {                      // no frame sync in 2 s: the levels the other way up
		s_vm_flip = now;
		if (gNxdn.syncs == s_vm_syncs && s_vout == s_vin) {
			gNxdnInvert = !gNxdnInvert;
			s_vm_said = 0;                               // the call is over: the next one is said again
		}
		s_vm_syncs = gNxdn.syncs;
	}
}

static void vm_start(void)
{
	gNxdn96 = gAppModeIdx == 1u;                         // NXDN96, the second of APP_MODES
	s_rx = malloc(NXDN_ROOM);
	s_vroom = malloc(AVOICE_ROOM);
	s_vq = malloc(VQ * 9u);
	s_pcm = malloc(PCMN * 2u);
	s_vin = s_vout = s_pin = s_pout = 0;
	s_sound = false;
	s_play = true;
	if (!s_rx || !s_vroom || !s_vq || !s_pcm) {
		vm_free();
		return;
	}
	NXDN_Reset(s_rx);
	AVOICE_Reset(s_vroom);
	vm_regs();
	if (!WIRE_Start(tap)) {
		vm_free();
		RADIO_Apply();
		return;
	}
	s_vm_ms = s_vm_flip = ms();
	s_vm_syncs = 0;
	s_vmode = true;
}

static void enter(void)
{
	if (gAppMode) {                                       // as the main screen's mode
		vm_start();
		return;
	}
	APP_HoldSaves(true);
	APP_OwnSide();
	s_rx = malloc(NXDN_ROOM);
	s_vf = malloc(KEEP * 9u);
	s_cm = malloc(KEEPC * 19u);
	s_vroom = malloc(AVOICE_ROOM);
	s_vq = malloc(VQ * 9u);
	s_pcm = malloc(PCMN * 2u);
	AVOICE_Reset(s_vroom);
	s_vin = s_vout = s_pin = s_pout = 0;
	s_nvoice = s_vus_max = s_vus_sum = s_vlost = 0;
	s_sound = false;
	s_nc = 0;
	NXDN_Reset(s_rx);
	s_on = s_run = false;
	s_secs = 0;
	gMonApp = command;
}

static void live(bool on);

static void leave(void)
{
	if (s_vmode) {
		if (!APP_Background(vm_tick))
			vm_end();
		return;
	}
	live(false);
	gMonApp = 0;
	quiet();
	NXDN_Reset(0);
	if (s_sound)
		FMRX_PcmStop();
	s_sound = false;
	AVOICE_Reset(0);
	free(s_pcm);
	free(s_vq);
	free(s_vroom);
	s_pcm = 0;
	s_vq = 0;
	s_vroom = 0;
	free(s_cm);
	s_cm = 0;
	free(s_cap);
	s_cap = 0;
	free(s_vf);
	free(s_rx);
	s_vf = 0;
	s_rx = 0;
	APP_HoldSaves(false);
}

static void live(bool on)                               // MENU: listening on the side's frequency, decoded between the screen's turns
{
	if (s_run) {
		WIRE_Stop();
		quiet();
		sound_end();
		s_run = false;
	}
	if (!on || !s_rx || !s_vf)
		return;
	listen(gVfo.freq);
	NXDN_Reset(s_rx);
	s_nv = s_nc = 0;
	s_miss = 0;
	s_secs = 1;
	if (WIRE_Start(tap))
		s_run = true;
	else
		quiet();
}

static AppsResult_t key(KEY_Code_t k)
{
	if (k == KEY_ACT_EXIT && s_run) {
		live(false);
		return APPS_STAY;
	}
	if (k == KEY_ACT_EXIT) {
		if (!s_mode)
			return APPS_EXIT;
		s_mode = 0;                                      // stop the scan
		quiet();
		return APPS_STAY;
	}
	if ((k == KEY_1 || k == KEY_2) && s_rx && s_vf) {
		live(false);
		s_mode = k == KEY_1 ? 1u : 2u;
		s_at = 0;
		return APPS_STAY;
	}
	if (k == KEY_3 && s_rx && s_vf && s_nh) {
		unsigned b = 0;
		for (unsigned i = 1; i < s_nh; i++)
			if (s_hit[i].dbm > s_hit[b].dbm)
				b = i;
		live(false);
		s_cc = s_hit[b].f;
		gNxdnInvert = s_hit[b].inv;
		s_mode = 3;
		return APPS_STAY;
	}
	if ((k == KEY_UP || k == KEY_DOWN) && !s_mode) {    // tune: the next channel or frequency step, as on the main screen
		APP_Step(k == KEY_UP ? 1 : -1);
		if (s_run)
			live(true);
		return APPS_STAY;
	}
	if (k == KEY_ACT_MENU && s_rx && s_vf && !s_mode)
		live(!s_run);
	else if (k == KEY_STAR)
		gNxdnInvert = !gNxdnInvert;
	else if (k == KEY_9 && !s_mode)
		gNxdn96 = !gNxdn96;
	return APPS_STAY;
}

static uint8_t  s_row;
static uint32_t s_next;

static AppsResult_t tick(bool full)
{
	char b[40];

	if (full) {
		Clear(gNxdn96 ? "NXDN96" : "NXDN48", "RX ONLY");
		s_row = 0;
	}
	if (s_run) {                                         // listening: what came since the last tick, the voice made
		NXDN_Poll();
		sound();
		sound_end();
		s_miss = gNxdn.lost;
	}
	if (s_mode && s_row >= 10u) {                        // one step of the scan a tick, then the screen
		if (s_mode == 3u) {
			trunk_step(false);
		} else if (s_mode == 1u) {
			int n = (int)s_at - 1;                       // s_at: the channel last scanned, plus 1
			uint32_t f = chan_after(&n);
			if (f)
				probe(f, false);
			s_at = (uint32_t)n + 1u;
		} else {
			if (s_at < 45000000u || s_at > 47000000u)
				s_at = 45000000u;
			s_at = sweep(s_at, 47000000u, 24u, false);
		}
		s_row = 0;
		return APPS_STAY;
	}
	if (s_row >= 10u) {
		if (gAppsUptimeMs < s_next)
			return APPS_STAY;
		s_next = gAppsUptimeMs + 500u;
		s_row = 0;
	}
	b[0] = 0;
	if (s_mode) {
		switch (s_row) {
		case 0: Put(b, s_mode == 3u ? "TRUNK" : s_mode == 1u ? "SCAN: CHANNELS" : "SWEEP 450-470"); break;
		case 1: Put(PutInt(Put(fq(b, s_now), " "), s_dbm), " DBM"); break;
		case 2: PutInt(Put(b, "NXDN HEARD ON "), s_nh); break;
		case 9: Put(b, "EXIT STOPS"); break;
		default:
			if (s_mode == 3u) {
				if (s_row == 2u + 1u) {
					PutInt(Put(PutInt(Put(b, "CAC "), (int)gNxdn.cac_ok), " MAP "), s_nmap);
				} else if (s_row - 4u < s_nlog) {
					const Call_t *c = &s_log[s_row - 4u];
					char *o;
					o = PutInt(Put(PutInt(b, c->src), ">"), c->dst);
					o = PutInt(Put(o, " "), c->secs);
					Put(o, c->cipher ? "S ENC" : "S");
				}
			} else if (s_row - 3u < s_nh) {
				const Hit_t *h = &s_hit[s_row - 3u];
				PutInt(Put(PutInt(Put(fq(b, h->f), " "), h->dbm), h->sacch ? " T" : " C"), h->sacch ? h->sacch : h->rcch);
			}
		}
		Print(s_row, b, s_row == 2u && s_nh ? COLOR_TEXT : s_row < 3u ? COLOR_TEXT : COLOR_DIM);
		s_row++;
		return APPS_STAY;
	}
	switch (s_row) {
	case 0: if (!s_rx || !s_vf) Put(b, "NO ROOM"); else Put(fq(b, gVfo.freq), s_run ? " LISTENING" : " MENU: LISTEN"); break;
	case 1: PutInt(Put(b, "FRAMES "), (int)gNxdn.syncs); break;
	case 2: PutInt(Put(PutInt(Put(b, "LICH "), (int)gNxdn.lich_ok), " SACCH "), (int)gNxdn.sacch_ok); break;
	case 3: PutInt(Put(PutInt(Put(b, "VOICE "), (int)gNxdn.voice), " RAN "), gNxdn.ran); break;
	case 4: PutInt(Put(PutInt(Put(b, "CALLS "), (int)gNxdn.calls), " CAC "), (int)gNxdn.cac_ok); break;
	case 5: PutInt(Put(b, "FROM "), gNxdn.src); break;
	case 6: PutInt(Put(b, "TO "), gNxdn.dst); break;
	case 7: PutInt(Put(PutInt(Put(b, "DBM "), dbm()), " MISSED "), (int)s_miss); break;
	case 8: Put(b, gNxdnInvert ? "* LEVELS: FLIPPED" : "* LEVELS: NORMAL"); break;
	case 9: Put(b, gNxdn96 ? "9:96 1SCAN 2SWP 3TRK" : "9:48 1SCAN 2SWP 3TRK"); break;
	}
	Print(s_row, b, s_row < 7u ? COLOR_TEXT : COLOR_DIM);
	s_row++;
	return APPS_STAY;
}

USER_APP_RX("NXDN", enter, key, tick, leave, "MENU  LISTEN / STOP\nUP DN TUNE\n1     SCAN CHANNELS\n2     SWEEP 450-470\n3     FOLLOW CALLS\n*     FLIP LEVELS\nEXIT  STOP / LEAVE");

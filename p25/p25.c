// P25: P25 Phase 1 voice as a radio of its own. Listens on the radio's channel or frequency (the same memories
// and zones as the main screen), talks from the built-in microphone, and keeps its own talkgroups, ID and NAC.
// MODULATION offers it: on such a channel the main screen hears P25, and PTT opens this.
#define APP_VERSION "3.1"
#define APP_MODE 1
#define APP_NEEDS "SYS_Feature"
#include "app/userapp.h"
#include "app/monitor.h"
#include "driver/bk4819.h"
#include "driver/system.h"
#include "driver/extflash.h"
#include "driver/gpio.h"
#include "board.h"
#include "ui/textentry.h"
#include "c4fm.h"
#include "tsbk.h"
#include "voice.h"
#include "platform/jl_sdk/fmrx.h"

// A module is built with the default colors (ui/theme.h): the ones set on this radio are read as the app opens.
static uint16_t s_col[THEME_COUNT];
static void theme_read(void)
{
	const ThemeFeature_t *t = (const ThemeFeature_t *)SYS_Feature(SYS_FEATURE_THEME, 1);

	for (unsigned i = 0; i < THEME_COUNT; i++)
		s_col[i] = t ? t->get(i) : i >= THEME_TEXT ? 0xFFFFu : 0u;   // without themes: white on black
}
#undef COLOR_BG
#undef COLOR_BAR
#undef COLOR_TEXT
#undef COLOR_DIM
#undef COLOR_FAINT
#undef COLOR_ACCENT
#undef COLOR_INFO
#undef COLOR_RX
#undef COLOR_TX
#undef COLOR_WARN
#define COLOR_BG     s_col[THEME_BG]
#define COLOR_BAR    s_col[THEME_BAR]
#define COLOR_TEXT   s_col[THEME_TEXT]
#define COLOR_DIM    s_col[THEME_DIM]
#define COLOR_FAINT  s_col[THEME_FAINT]
#define COLOR_ACCENT s_col[THEME_ACCENT]
#define COLOR_INFO   s_col[THEME_INFO]
#define COLOR_RX     s_col[THEME_RX]
#define COLOR_TX     s_col[THEME_TX]
#define COLOR_WARN   s_col[THEME_WARN]

#include "wirevol.h"
#ifndef SYS_FEATURE_RX_AUDIO                              // old headers would build an app that always listens to the wire
#error "P25: build with a checkout that has RX AUDIO (module/feature.h)"
#endif
#include "radio25.h"
#include "radio/radio.h"

void *malloc(size_t n);
void free(void *p);

#define KEPT_KEY  0x35325031u                            // "1P25"
#define NTG       6u
#define NLOG      6u
#define HOLD_MS   3000u                                  // a call stays up this long without a frame

enum { SQ_NAC, SQ_ANY, SQ_TG };
enum { CALL_GROUP, CALL_PRIVATE, CALL_ALL };

typedef struct { uint16_t id; char name[12]; } Group_t;
typedef struct {
	uint16_t tg, nac;
	uint32_t id, unit;                   // my radio's ID, and the one a private call goes to
	uint8_t  sq, call, low, vol;
	Group_t  g[NTG];
} Kept_t;
typedef struct { uint32_t src, at, dst; uint8_t flags; } Log_t;   // flags: 1 private, 2 encrypted, 4 emergency

static Kept_t s_k, s_saved;
static Log_t  s_log[NLOG];
static uint8_t s_nlog;
static const InputFeature_t *s_in;

// ---- what is on the screen ----
enum { V_HOME, V_SET, V_GROUPS, V_CALLS };
static uint8_t  s_view, s_row, s_edit;   // edit: 0 none, 1 digits, 2 a name
static uint32_t s_num;
static TextEntry_t s_te;
static char     s_name[12];
static bool     s_dirty, s_first;   // s_first: opened with PTT still down
static uint32_t s_open_ms;
static uint32_t s_note_ms;
static uint8_t  s_drawn = 0xFF;              // the view on the screen: another clears it first
static const LightFeature_t *s_led;
static const char *s_note;

// ---- the call being heard ----
static uint32_t s_src, s_dst, s_heard_ms;
static uint8_t  s_flags, s_alg;
static bool     s_rx_on, s_enc, s_private;

static void    *s_rx;
static bool     s_inv;

// voice: frames queued as they come, made into sound between the decoder's turns, handed to the system's DAC queue
#define VQ      48u
#define PCMN    2048u
#define LEAD    1360u
static uint8_t  (*s_vq)[18];
static int16_t  *s_pcm;
static void     *s_vroom;
static volatile uint32_t s_pin, s_pout;
static volatile bool s_feed;
static uint32_t s_vin, s_vout;
static bool     s_sound, s_hold;
static uint32_t s_got_ms;

// Made small, all of this file: the app is near its 48 KB, and its work is in the decoder and the encoder.
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)
static uint32_t ms(void)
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

// ---- what the decoder hands over ----
static bool    s_following;                              // on a call from a grant: every voice frame is wanted
static bool for_me(void)
{
	if (s_following)
		return true;
	if (s_k.sq == SQ_NAC && gC4fm.nac != s_k.nac)
		return false;
	if (s_private)
		return s_dst == s_k.id;
	return s_k.sq != SQ_TG || !s_dst || s_dst == s_k.tg || s_dst == 0xFFFFu;
}

void C4FM_Tsbk(const uint8_t m[10]) { P25_Tsbk(m, ms()); }
void C4FM_Lc(const uint8_t lc[9])
{
	static uint8_t last[9];
	const unsigned lco = lc[0] & 0x3Fu;
	bool same = true;

	if (lco != 0u && lco != 3u)
		return;
	for (unsigned i = 0; i < 9u; i++) {
		same &= i == 1u || i == 2u || i == 3u && lco == 0u || last[i] == lc[i];
		last[i] = lc[i];
	}
	if (!same)
		return;
	s_private = lco == 3u;
	s_dst = s_private ? (uint32_t)lc[3] << 16 | (uint32_t)lc[4] << 8 | lc[5] : (uint32_t)(lc[4] << 8 | lc[5]);
	s_src = (uint32_t)lc[6] << 16 | (uint32_t)lc[7] << 8 | lc[8];
	s_flags = (uint8_t)((s_private ? 1u : 0u) | (lc[2] & 0x40u ? 2u : 0u) | (!s_private && lc[2] & 0x80u ? 4u : 0u));
	if (lc[2] & 0x40u)
		s_enc = true;
}

// Read without Reed-Solomon correction, so one wrong bit looks like an algorithm: the same one twice in a row mutes.
void C4FM_Es(const uint8_t es[12])
{
	const uint8_t a = es[9];

	if (a == 0x80u || a == 0)
		s_enc = false;
	else if (a == s_alg && (a == 0x81u || a == 0x83u || a == 0x84u || a == 0x85u || a == 0x9Fu || a == 0xAAu))
		s_enc = true;
	s_alg = a;
}

void C4FM_Voice(const uint8_t bits[18])
{
	if (!for_me())
		return;
	s_heard_ms = ms();
	if (!wv_mute() && !s_enc && s_vq && s_vin - s_vout < VQ) {
		for (unsigned i = 0; i < 18u; i++)
			s_vq[s_vin % VQ][i] = bits[i];
		s_vin++;
		s_got_ms = s_heard_ms;
	}
}

// ---- sound ----
static void feed(void)                                   // in the wire's interrupt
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

static void play(void)                                   // with a head start: frames come nine every 180 ms
{
	const uint32_t have = s_pin - s_pout;

	if (!s_sound || (!have && FMRX_PcmQueued() == 0u))
		s_hold = true, s_feed = false;
	if (s_hold) {
		if (!have || (have < LEAD && (s_vout != s_vin || ms() - s_got_ms < 250u)))
			return;
		if (!s_sound)
			s_sound = FMRX_PcmStart();
		if (!s_sound)
			return;
		s_hold = false;
	}
	s_feed = WIRE_On();
	if (!s_feed)
		feed();
}

static void sound(void)
{
	for (unsigned done = 0; done < (s_vin - s_vout > 6u ? 8u : 3u) && s_vout != s_vin && s_vroom && s_pcm && PCMN - (s_pin - s_pout) >= 160u; done++) {
		int16_t out[160];

		VOICE_Frame(s_vq[s_vout++ % VQ], out);
		for (unsigned i = 0; i < 160u; i++)
			s_pcm[(s_pin + i) % PCMN] = out[i];
		s_pin += 160u;
		C4FM_Poll();
	}
	play();
}

static void tap(const int16_t *x, uint32_t n)            // in the wire's interrupt: into the decoder
{
	int16_t b[WIRE_BLOCK];

	if (!s_inv) {
		C4FM_Feed24(x, n);
	} else {
		for (uint32_t i = 0; i < n && i < WIRE_BLOCK; i++)
			b[i] = (int16_t)-x[i];
		C4FM_Feed24(b, n);
	}
	if (s_feed)
		feed();
}

// ---- the receiver: the radio stays tuned by the system (channel, zone, tones), the app opens its filters and listens ----
static bool     s_wire, s_parked;
static bool     s_known;                                 // the input is known: its icon is shown
static bool     s_waiting;                               // opened by PTT: the receiver not started yet

static void regs(void)
{
	const uint16_t r = BK4819_ReadRegister(0x2B), af = BK4819_ReadRegister(0x47);

	if ((r & 0x0700u) != 0x0700u)
		BK4819_WriteRegister(0x2B, (uint16_t)(r | 0x0700u));
	if (BK4819_ReadRegister(0x43) != 0x4048u)
		BK4819_WriteRegister(0x43, 0x4048);
	if ((af & 0x0F00u) != 0x0100u)                       // the output stays open: the squelch would cut a digital signal
		BK4819_WriteRegister(0x47, (uint16_t)((af & ~0x0F00u) | 0x0100u));
	wv_set();
}

// On the screen the app takes the radio from the squelch, which would mute a digital signal in the middle of a call and
// blink the green light. As the main screen's mode the radio stays the system's, and the output is opened every turn.
static void af_open(void)
{
	const uint16_t af = BK4819_ReadRegister(0x47);

	if ((af & 0x0F00u) != 0x0100u)
		BK4819_WriteRegister(0x47, (uint16_t)((af & ~0x0F00u) | 0x0100u));
}

static void tune(uint32_t f)
{
	if (!s_parked)
		RADIO_ProbeBegin();
	s_parked = true;
	RADIO_ProbeListen(f);                                // tunes; then the speaker's amplifier off again
	const uint16_t af = BK4819_ReadRegister(0x47);
	RADIO_ProbeListen(0);
	BK4819_WriteRegister(0x47, af);
	regs();
}

static void park(void)
{
	if (!s_parked && !gAppMode)
		tune(APP_Vfo()->freq);
}

static void unpark(void)
{
	if (s_parked)
		RADIO_ProbeEnd();
	s_parked = false;
}

static void rx_stop(void)
{
	// the audio filters back on (regs turned them off): the radio itself leaves REG_2B at 0
	BK4819_WriteRegister(0x2B, 0);
	if (s_wire)
		WIRE_Stop();
	s_wire = false;
	unpark();
	C4FM_Reset(0);
	s_feed = false;
	if (s_sound)
		FMRX_PcmStop();
	s_sound = false;
	VOICE_Reset(0);
	free(s_pcm);
	free(s_vq);
	free(s_vroom);
	free(s_rx);
	s_pcm = 0;
	s_vq = 0;
	s_vroom = 0;
	s_rx = 0;
}

static bool rx_start(void)
{
	s_rx = malloc(C4FM_ROOM);
	s_vroom = malloc(VOICE_ROOM);
	s_vq = malloc(VQ * 18u);
	s_pcm = malloc(PCMN * 2u);
	s_feed = false;
	s_vin = s_vout = s_pin = s_pout = 0;
	s_sound = false;
	s_src = s_dst = 0;
	s_enc = false;
	if (!s_rx || !s_vroom || !s_vq || !s_pcm) {
		rx_stop();
		return false;
	}
	C4FM_Reset(s_rx);
	VOICE_Reset(s_vroom);
	regs();
	s_wire = wv_start(tap);
	if (!s_wire) {
		rx_stop();
	} else {
		s_known = true;
		park();
	}
	return s_wire;
}

// every turn: decode, play, and turn the levels over when no frame is found
static void rx_turn(void)
{
	static uint32_t reg_ms, flip_ms, syncs;
	const uint32_t now = ms();

	if (!s_wire)
		return;
	af_open();
	C4FM_Poll();
	sound();
	if (now - reg_ms >= 250u) {
		reg_ms = now;
		regs();
		if (s_sound && s_vout == s_vin && s_pout == s_pin && now - s_got_ms > 500u && FMRX_PcmQueued() == 0u) {
			s_feed = false;
			FMRX_PcmStop();
			s_sound = false;
		}
	}
	if (now - flip_ms >= 2000u) {
		flip_ms = now;
		if (gC4fm.syncs == syncs && s_vout == s_vin && !s_rx_on) {
			s_inv = !s_inv;
			s_enc = false;
		}
		syncs = gC4fm.syncs;
	}
}

#include "trunk.h"

// ---- words ----
static const char *group_name(uint32_t id)
{
	for (unsigned i = 0; i < NTG; i++)
		if (s_k.g[i].id == id && id && s_k.g[i].name[0])
			return s_k.g[i].name;
	return id == 0xFFFFu ? "ALL CALL" : 0;
}

static char *who(char *o, uint32_t dst, bool priv)       // what a call is to
{
	const char *n = priv ? "PRIVATE" : group_name(dst);

	return n ? Put(o, n) : PutInt(Put(o, "TG "), (int)dst);
}

static char *fq(char *o, uint32_t f)                     // 46258750 -> "462.58750"
{
	uint32_t r = f % 100000u;

	o = PutInt(o, (int)(f / 100000u));
	*o++ = '.';
	for (uint32_t d = 10000u; d; d /= 10u)
		*o++ = (char)('0' + r / d % 10u);
	*o = 0;
	return o;
}

static char *hex3(char *o, uint16_t v)
{
	for (int s = 8; s >= 0; s -= 4)
		*o++ = "0123456789ABCDEF"[v >> s & 15u];
	*o = 0;
	return o;
}

static char *zone(char *o)                               // the selected side's zone, as the main screen has it
{
	const ZoneFeature_t *z = (const ZoneFeature_t *)SYS_Feature(SYS_FEATURE_ZONE, ZONE_FEATURE_REV);
	const unsigned n = z ? z->get(APP_Side() == 'B') : 0u;
	char name[13];

	o[0] = 0;
	if (!n)
		return o;
	EXTFLASH_Read(0xC200u + (n - 1u) * 16u, (uint8_t *)name, 12);
	name[12] = 0;
	return Put(o, name);
}

static void zone_next(void)
{
	const ZoneFeature_t *z = (const ZoneFeature_t *)SYS_Feature(SYS_FEATURE_ZONE, ZONE_FEATURE_REV);

	if (!z)
		return;
	const unsigned at = z->get(APP_Side() == 'B');
	for (unsigned i = 1; i <= 25u; i++)
		if (z->set((at + i) % 25u))
			return;
}

// ---- drawing: flat rows and a bar ----
static void row(int y, const char *s, uint16_t fg, uint16_t bg, unsigned scale)   // centered, the whole width
{
	unsigned n = 0;

	while (s[n])
		n++;
	if (n > 128u / (6u * scale))
		n = 128u / (6u * scale);
	const unsigned w = n * 6u * scale, x = (128u - w) / 2u, h = 8u * scale;

	if (x)
		ST7735S_FillRect(0, (uint8_t)y, (uint8_t)x, (uint8_t)h, bg);
	UI_PrintString(s, (uint8_t)x, (uint8_t)y, fg, bg, (uint8_t)scale);
	if (x + w < 128u)
		ST7735S_FillRect((uint8_t)(x + w), (uint8_t)y, (uint8_t)(128u - x - w), (uint8_t)h, bg);
}

static void pair(int y, const char *l, const char *r, uint16_t fg, uint16_t bg, uint16_t rfg)
{
	unsigned n = 0;

	while (r[n])
		n++;
	ST7735S_FillRect(0, (uint8_t)(y - 2), 128, 12, bg);
	UI_PrintString(l, 3, (uint8_t)y, fg, bg, 1);
	UI_PrintString(r, (uint8_t)(125u - n * 6u), (uint8_t)y, rfg, bg, 1);
}

static uint8_t s_batt;                                   // percent, as last drawn

static void battery(uint16_t fg, uint16_t bg)
{
	s_batt = BATTERY_Percent();
	const uint16_t c = s_batt <= 15u ? COLOR_TX : fg;
	const unsigned full = (s_batt * 14u + 50u) / 100u;

	ST7735S_FillRect(108, 2, 17, 8, c);
	ST7735S_FillRect(109, 3, 15, 6, bg);
	ST7735S_FillRect(125, 4, 2, 4, c);
	if (full)
		ST7735S_FillRect(110, 4, (uint8_t)(full > 13u ? 13u : full), 4, c);
}

// which input is decoding: a wire, or an arrow turning back on itself (the radio chip's own loop to the processor)
static void bar(const char *l, const char *r, uint16_t fg, uint16_t bg, uint16_t rfg)
{
	static const uint16_t ICON[2][8] = {
		{ 0x140, 0x140, 0x3E0, 0x3E0, 0x1C0, 0x080, 0x083, 0x0FE },
		{ 0x0F8, 0x104, 0x20E, 0x204, 0x200, 0x208, 0x110, 0x0E0 },
	};
	unsigned n = 0;

	while (r[n])
		n++;
	pair(2, l, "", fg, bg, rfg);
	if (n)
		UI_PrintString(r, (uint8_t)(89u - n * 6u), 2, rfg, bg, 1);
	for (unsigned y = 0; y < 8u; y++)
		for (unsigned x = 0; x < 11u; x++)
			if (s_known && ICON[s_wv_internal][y] >> (10u - x) & 1u)
				ST7735S_FillRect((uint8_t)(93u + x), (uint8_t)(2u + y), 1, 1, fg);
	battery(fg, bg);
}

static void keys_line(const char *l, const char *r)
{
	ST7735S_FillRect(0, 114, 128, 1, COLOR_BAR);
	pair(118, l, r, COLOR_DIM, COLOR_BG, COLOR_DIM);
}

static void draw_home(void)
{
	char a[40], b[24];
	const bool rx = s_rx_on, warn = (s_flags & 6u) != 0;
	const uint16_t head = rx ? (warn ? COLOR_WARN : COLOR_RX) : COLOR_BAR;

	Put(a, rx ? (s_flags & 4u ? "EMERGENCY" : s_enc ? "ENCRYPTED" : s_private ? "PRIVATE CALL" : "RECEIVING") : "P25");
	zone(b);
	b[10] = 0;                                           // room for the icons
	ST7735S_FillRect(0, 0, 128, 2, head);
	bar(a, rx ? "" : b, rx ? COLOR_BG : COLOR_ACCENT, head, COLOR_DIM);
	ST7735S_FillRect(0, 12, 128, 5, COLOR_BG);
	if (rx) {
		who(a, s_dst, s_private);
		row(17, a, COLOR_TEXT, COLOR_BG, 1);
		ST7735S_FillRect(0, 25, 128, 16, COLOR_BG);
		PutInt(a, (int)s_src);
		row(41, a, warn ? COLOR_WARN : COLOR_RX, COLOR_BG, 2);
		ST7735S_FillRect(0, 57, 128, 5, COLOR_BG);
		row(62, "FROM UNIT", COLOR_DIM, COLOR_BG, 1);
	} else {
		const char *name = APP_ChannelName();

		fq(a, APP_Vfo()->freq);
		a[9] = 0;                                        // 462.58750 fills the width at double size
		row(17, a, COLOR_TEXT, COLOR_BG, 2);
		ST7735S_FillRect(0, 33, 128, 8, COLOR_BG);
		if (APP_ChannelMode() && name[0])
			row(41, name, COLOR_ACCENT, COLOR_BG, 1);
		else
			row(41, APP_ChannelMode() ? "CHANNEL" : "VFO", COLOR_DIM, COLOR_BG, 1);
		ST7735S_FillRect(0, 49, 128, 8, COLOR_BG);
		if (s_k.call == CALL_PRIVATE)
			PutInt(Put(a, "CALL UNIT "), (int)s_k.unit);
		else
			who(a, s_k.call == CALL_ALL ? 0xFFFFu : s_k.tg, false);
		row(57, a, COLOR_TEXT, COLOR_BG, 1);
		ST7735S_FillRect(0, 65, 128, 5, COLOR_BG);
	}
	ST7735S_FillRect(0, 70, 128, 8, COLOR_BG);
	hex3(Put(a, "NAC "), rx ? gC4fm.nac : s_k.nac);
	PutInt(Put(b, "ID "), (int)s_k.id);
	pair(80, a, b, COLOR_DIM, COLOR_BG, COLOR_DIM);
	ST7735S_FillRect(0, 88, 128, 26, COLOR_BG);
	if (s_note) {
		row(90, s_note, COLOR_WARN, COLOR_BG, 1);
	} else if (s_wv_busy) {
		row(90, "RX AUDIO BUSY", COLOR_WARN, COLOR_BG, 1);
	} else if (rx && !s_wv_internal) {
		row(90, "WIRE MOD FOUND", COLOR_DIM, COLOR_BG, 1);
	} else if (rx && (AUDIO_On() || wv_speaker())) {
		row(90, AUDIO_On() ? "VOICE TO THE PHONE" : "VOICE TO BLUETOOTH", COLOR_DIM, COLOR_BG, 1);
	} else if (rx) {
		row(88, "NO WIRE MOD", COLOR_WARN, COLOR_BG, 1);
		row(97, "DO THE WIRE MOD", COLOR_TEXT, COLOR_BG, 1);
		row(105, "TO HEAR THE VOICE", COLOR_TEXT, COLOR_BG, 1);
	}
	keys_line("MENU", "PTT TALK");
}

// ---- the settings rows ----
static const char *const SET[] = { "TALKGROUP", "MY ID", "NAC (HEX)", "CALL TYPE", "CALL UNIT", "SQUELCH", "POWER" };
#define NSET (sizeof SET / sizeof SET[0])

static void set_value(unsigned i, char *o)
{
	switch (i) {
	case 0: PutInt(o, s_k.tg); break;
	case 1: PutInt(o, (int)s_k.id); break;
	case 2: hex3(o, s_k.nac); break;
	case 3: Put(o, s_k.call == CALL_GROUP ? "GROUP" : s_k.call == CALL_PRIVATE ? "PRIVATE" : "ALL"); break;
	case 4: PutInt(o, (int)s_k.unit); break;
	case 5: Put(o, s_k.sq == SQ_NAC ? "NAC" : s_k.sq == SQ_ANY ? "ANY" : "TALKGROUP"); break;
	default: Put(o, s_k.low ? "LOW" : "HIGH"); break;
	}
}

static void list_row(unsigned i, const char *l, const char *r)
{
	const bool on = i == s_row;

	pair(18 + (int)i * 13, l, r, on ? COLOR_BG : COLOR_TEXT, on ? COLOR_ACCENT : COLOR_BG, on ? COLOR_BG : COLOR_DIM);
}

static void draw_list(void)
{
	char a[24], b[16];

	if (s_view == V_SET) {
		bar("SETTINGS", "", COLOR_DIM, COLOR_BAR, COLOR_DIM);
		for (unsigned i = 0; i < NSET; i++) {
			set_value(i, b);
			if (s_edit && i == s_row) {
				if (i == 2u)
					hex3(b, (uint16_t)s_num);
				else
					PutInt(b, (int)s_num);
			}
			list_row(i, SET[i], b);
		}
		keys_line(s_edit ? "MENU OK" : "MENU EDIT", "EXIT");
	} else if (s_view == V_GROUPS) {
		bar("TALKGROUPS", "", COLOR_DIM, COLOR_BAR, COLOR_DIM);
		for (unsigned i = 0; i < NTG; i++) {
			const Group_t *g = &s_k.g[i];

			if (s_edit == 2u && i == s_row)
				TEXT_Line(&s_te, a, 12);
			else
				Put(a, g->name[0] ? g->name : g->id ? "NO NAME" : "-");
			PutInt(b, s_edit == 1u && i == s_row ? (int)s_num : g->id);
			list_row(i, a, b);
		}
		if (s_edit == 2u)
			keys_line("MENU OK", TEXT_ModeName(&s_te));
		else
			keys_line(s_edit ? "MENU OK" : "MENU USE", "1 ID 2 NAME");
	} else {
		bar("RECENT CALLS", "", COLOR_DIM, COLOR_BAR, COLOR_DIM);
		for (unsigned i = 0; i < NLOG; i++) {
			const Log_t *c = &s_log[i];

			if (i < s_nlog) {
				char *o = PutInt(a, (int)c->src);
				o = Put(o, " ");
				if (c->flags & 2u)
					Put(o, "ENC");
				else if (c->flags & 4u)
					Put(o, "EMERG");
				else if (!(c->flags & 1u))
					PutInt(o, (int)c->dst);
				const uint32_t s = (ms() - c->at) / 1000u;
				Put(PutInt(b, (int)(s < 60u ? s : s / 60u)), s < 60u ? "S" : "M");
			} else {
				Put(a, i ? "" : "NONE YET");
				b[0] = 0;
			}
			list_row(i, a, b);
		}
		keys_line("MENU REPLY", "1 SAVE");
	}
}

static void draw_trunk(void)
{
	char a[24], b[12];
	const bool on = s_tr == T_FOLLOW && s_oncall;

	bar(s_tr == T_FIND ? "SCAN" : s_tr == T_SWEEP ? "SWEEP" : on ? "ON A CALL" : "FOLLOW", "", COLOR_BG,
	    on ? COLOR_RX : COLOR_ACCENT, COLOR_BG);
	fq(a, s_f);
	a[9] = 0;
	ST7735S_FillRect(0, 12, 128, 5, COLOR_BG);
	row(17, a, COLOR_TEXT, COLOR_BG, 2);
	ST7735S_FillRect(0, 33, 128, 81, COLOR_BG);
	if (s_tr == T_FOLLOW) {
		if (s_oncall) {
			who(a, s_call_tg, false);
			row(37, a, COLOR_TEXT, COLOR_BG, 1);
			if (s_rx_on) {
				PutInt(a, (int)s_src);
				row(50, a, COLOR_RX, COLOR_BG, 2);
			}
		} else {
			row(37, "CONTROL CHANNEL", COLOR_DIM, COLOR_BG, 1);
		}
		PutInt(Put(PutInt(Put(a, "SITE "), gP25.site), "  CALLS "), (int)gP25.grants);
		row(74, a, COLOR_DIM, COLOR_BG, 1);
		if (s_group)
			PutInt(Put(a, "HOLDING "), s_group);
		row(86, s_group ? a : "5 HOLD  6 SKIP", s_group ? COLOR_WARN : COLOR_DIM, COLOR_BG, 1);
		row(100, s_wv_internal && !AUDIO_On() && !wv_speaker() ? "VOICE NEEDS WIRE MOD" : "", COLOR_WARN, COLOR_BG, 1);
	} else {
		row(37, s_try ? "LISTENING" : "P25 FOUND:", COLOR_DIM, COLOR_BG, 1);
		for (unsigned i = 0; i < s_nhit; i++) {
			hex3(b, s_hit[i].nac);
			fq(a, s_hit[i].f);
			a[9] = 0;
			pair(52 + (int)i * 13, a, b, COLOR_TEXT, COLOR_BG, COLOR_DIM);
		}
		if (!s_nhit)
			row(52, "NONE YET", COLOR_DIM, COLOR_BG, 1);
		row(104, "9 FOLLOW", COLOR_DIM, COLOR_BG, 1);
	}
	keys_line("5 SCAN 6 SWEEP", "EXIT");
}

static void draw_all(void)
{
	if (s_drawn != s_view)                           // each row paints its own ground: clear only for another view
		ST7735S_FillRect(0, 0, 128, 128, COLOR_BG);
	s_drawn = s_view;
	if (s_view == V_HOME && s_tr)
		draw_trunk();
	else if (s_view == V_HOME)
		draw_home();
	else
		draw_list();
	s_dirty = false;
}

static void led(bool red, bool green)
{
	if (s_led)
		s_led->led(red, green);
}

static void note(const char *s)
{
	s_note = s;
	s_note_ms = ms();
	s_dirty = true;
}

// ---- the calls heard ----
static void log_call(void)
{
	if (s_nlog && s_log[0].src == s_src && s_log[0].dst == s_dst && ms() - s_log[0].at < 5000u) {
		s_log[0].at = ms();
		s_log[0].flags |= s_flags;
		return;
	}
	for (unsigned i = NLOG - 1u; i; i--)
		s_log[i] = s_log[i - 1u];
	s_log[0].src = s_src;
	s_log[0].dst = s_dst;
	s_log[0].at = ms();
	s_log[0].flags = s_flags;
	if (s_nlog < NLOG)
		s_nlog++;
}

// ---- transmit ----
static bool ptt_down(void) { return !GPIO_CheckBit(PIN_PTT) || !GPIO_CheckBit(PIN_PTT2); }

static void tx_screen(void)
{
	char a[24], b[12];

	ST7735S_FillRect(0, 0, 128, 128, COLOR_BG);
	ST7735S_FillRect(0, 0, 128, 2, COLOR_TX);
	bar("TRANSMIT", "", COLOR_BG, COLOR_TX, COLOR_BG);
	if (s_k.call == CALL_PRIVATE)
		PutInt(Put(a, "UNIT "), (int)s_k.unit);
	else
		who(a, s_k.call == CALL_ALL ? 0xFFFFu : s_k.tg, false);
	row(35, a, COLOR_TEXT, COLOR_BG, 1);
	row(64, "TALK ON RED", COLOR_DIM, COLOR_BG, 1);
	fq(a, APP_Vfo()->freq);
	Put(b, s_k.low ? "LOW" : "HIGH");
	keys_line(a, b);
}

// called by the sender once the microphone is being taken: talk now
void TX_Show(void) { led(true, false); }

static void hush(const int16_t *x, uint32_t n) { (void)x; (void)n; }

static void talk(void)
{
	TxCall_t c;
	const char *said;

	c.nac = s_k.nac;
	c.src = s_k.id;
	c.dst = s_k.call == CALL_PRIVATE ? s_k.unit : s_k.call == CALL_ALL ? 0xFFFFu : s_k.tg;
	c.priv = s_k.call == CALL_PRIVATE;
	c.emerg = false;
	c.low = s_k.low != 0;
	rx_stop();
	tx_screen();
	led(false, false);
	// Encoding the voice is more than 48 MHz can do, the clock with Bluetooth off. The system gives an app the fast
	// clock only while the wire's sampler is open, so it is opened for the send; the sender takes its timer over.
	const bool fast = WIRE_Start(hush);
	said = TX_Send(&c);
	if (fast)
		WIRE_Stop();
	led(false, false);
	s_waiting = false;
	s_tr = T_OFF;
	s_oncall = s_following = false;
	rx_start();
	s_rx_on = false;
	s_view = V_HOME;
	s_edit = 0;
	TEXT_End();
	note(said);
	s_drawn = 0xFF;
	draw_all();
}

// ---- keys ----
static int digit(KEY_Code_t k)
{
	static const uint8_t D[10] = { KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9 };

	for (int i = 0; i < 10; i++)
		if (k == D[i])
			return i;
	return -1;
}

static void number_done(void)
{
	if (s_view == V_GROUPS) {
		s_k.g[s_row].id = (uint16_t)(s_num > 65535u ? 65535u : s_num);
	} else if (s_row == 0u) {
		s_k.tg = (uint16_t)(s_num > 65535u ? 65535u : s_num);
	} else if (s_row == 1u) {
		s_k.id = s_num;
	} else if (s_row == 2u) {
		s_k.nac = (uint16_t)(s_num & 0xFFFu);
	} else {
		s_k.unit = s_num;
	}
}

static void save(void)
{
	const StorageFeature_t *st = wv_store();
	const uint8_t *a = (const uint8_t *)&s_k, *b = (const uint8_t *)&s_saved;

	for (unsigned i = 0; i < sizeof s_k; i++)
		if (a[i] != b[i]) {
			if (st && st->save(KEPT_KEY, &s_k, sizeof s_k) == sizeof s_k)
				memcpy(&s_saved, &s_k, sizeof s_k);
			return;
		}
}

static void list_key(KEY_Code_t k)
{
	const unsigned n = s_view == V_SET ? NSET : NTG;
	const int d = digit(k);

	if (s_edit == 2u) {
		const TextResult_t r = TEXT_Key(&s_te, k, ms());

		if (r == TEXT_DONE)
			memcpy(s_k.g[s_row].name, s_name, sizeof s_name);
		if (r != TEXT_EDITING)
			s_edit = 0;
		return;
	}
	if (s_edit == 1u) {
		const bool hex = s_view == V_SET && s_row == 2u;

		if (d >= 0)
			s_num = (hex ? s_num * 16u + (uint32_t)d : s_num * 10u + (uint32_t)d) % (hex ? 0x1000u : 10000000u);
		else if (hex && (k == KEY_UP || k == KEY_DOWN))          // A to F: up and down turn the last digit
			s_num = (s_num & ~15u) | ((s_num + (k == KEY_UP ? 1u : 15u)) & 15u);
		else if (k == KEY_ACT_MENU)
			number_done(), s_edit = 0;
		else if (k == KEY_ACT_EXIT)
			s_edit = 0;
		return;
	}
	if (k == KEY_ACT_EXIT) {
		s_view = V_HOME;
	} else if (k == KEY_UP) {
		s_row = (uint8_t)((s_row + n - 1u) % n);
	} else if (k == KEY_DOWN) {
		s_row = (uint8_t)((s_row + 1u) % n);
	} else if (s_view == V_SET && k == KEY_ACT_MENU) {
		if (s_row == 3u)
			s_k.call = (uint8_t)((s_k.call + 1u) % 3u);
		else if (s_row == 5u)
			s_k.sq = (uint8_t)((s_k.sq + 1u) % 3u);
		else if (s_row == 6u)
			s_k.low = !s_k.low;
		else
			s_num = 0, s_edit = 1;
	} else if (s_view == V_GROUPS) {
		if (k == KEY_ACT_MENU && s_k.g[s_row].id) {
			s_k.tg = s_k.g[s_row].id;
			s_k.call = CALL_GROUP;
			s_view = V_HOME;
		} else if (k == KEY_1) {
			s_num = 0, s_edit = 1;
		} else if (k == KEY_2) {
			memcpy(s_name, s_k.g[s_row].name, sizeof s_name);
			TEXT_Start(&s_te, s_name, 11, TEXT_NAME);
			s_edit = 2;
		}
	} else if (s_view == V_CALLS && k == KEY_ACT_MENU && s_row < s_nlog) {
		const Log_t *c = &s_log[s_row];

		if (c->flags & 1u)
			s_k.unit = c->src, s_k.call = CALL_PRIVATE;
		else
			s_k.tg = (uint16_t)c->dst, s_k.call = c->dst == 0xFFFFu ? CALL_ALL : CALL_GROUP;
		s_view = V_HOME;
	} else if (s_view == V_CALLS && k == KEY_1 && s_row < s_nlog) {
		const Log_t *c = &s_log[s_row];                  // 1: its talkgroup into the list, or to where it is
		const uint16_t tg = (uint16_t)c->dst;
		unsigned at = 0;

		if ((c->flags & 1u) || !tg || tg == 0xFFFFu)
			return;
		while (at < NTG && s_k.g[at].id && s_k.g[at].id != tg)   // where it is, or the first empty place
			at++;
		if (at < NTG)
			s_k.g[at].id = tg;
		s_view = V_GROUPS, s_row = (uint8_t)(at % NTG);   // a full list: shown, nothing changed
	}
}

static AppsResult_t key(KEY_Code_t k)
{
	s_dirty = true;
	s_note = 0;
	if (s_view != V_HOME) {
		list_key(k);
		return APPS_STAY;
	}
	if (s_wire && trunk_key(k)) {
		s_drawn = 0xFF;
		return APPS_STAY;
	}
	if (s_tr && (k == KEY_UP || k == KEY_DOWN || k == KEY_3 || k == KEY_4))
		trunk_stop();                                    // tuning by hand ends it
	if (k == KEY_ACT_EXIT)
		return APPS_EXIT;
	if (wv_key(k, s_wire)) {
		s_k.vol = s_wv;
		note(s_wv_internal ? "NO WIRE LEVEL HERE" : "WIRE LEVEL SET");
	} else if (k == KEY_UP || k == KEY_DOWN) {
		unpark();
		APP_Step(k == KEY_UP ? 1 : -1);
		park();
		s_src = 0;
	} else if (k == KEY_ACT_MENU) {
		s_view = V_SET, s_row = 0;
	} else if (k == KEY_1) {
		s_view = V_GROUPS, s_row = 0;
	} else if (k == KEY_2) {
		s_view = V_CALLS, s_row = 0;
	} else if (k == KEY_3) {
		unpark();
		zone_next();
		park();
	} else if (k == KEY_4) {
		unpark();
		APP_SetChannelMode(!APP_ChannelMode());
		park();
	}
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	const uint32_t now = ms();

	if (s_in) {
		InputEdge_t e[8];
		bool go = false;

		for (uint8_t i = 0, n = s_in->edges(e, 8); i < n; i++)
			go |= e[i].down && (e[i].contact == INPUT_PTT_A || e[i].contact == INPUT_PTT_B);
		if (s_first) {                                   // opened by PTT: held on, it talks; let go soon, it only opens
			go = false;
			if (!ptt_down())
				s_first = false;
			else if (gAppsUptimeMs - s_open_ms >= 400u)
				go = true, s_first = false;
		}
		if (go && ptt_down()) {
			talk();
			(void)s_in->edges(e, 8);
			return APPS_STAY;
		}
	}
	if (s_waiting && !s_first && !ptt_down() && gAppsUptimeMs - s_open_ms >= 1500u) {
		s_waiting = false;
		if (!rx_start() && !s_wv_busy)
			note("NO ROOM TO LISTEN");
		s_dirty = true;
	}
	rx_turn();
	if (s_wire && s_tr)
		trunk_turn();

	// a call comes and goes
	static uint32_t nids;

	if (gC4fm.nids != nids) {
		nids = gC4fm.nids;
		if (s_rx_on && for_me())
			s_heard_ms = gC4fm.duid == P25_TDU || gC4fm.duid == P25_TDULC ? now - (HOLD_MS - 500u) : now;
	}
	const bool on = s_src && s_wire && now - s_heard_ms < HOLD_MS;
	static uint32_t shown;

	if (on) {
		const uint32_t mark = s_src ^ s_dst << 24 ^ (uint32_t)s_flags << 16;

		if (!s_rx_on || mark != shown) {
			shown = mark;
			s_rx_on = true;
			led(false, true);
			log_call();
			s_dirty = true;
		}
	} else if (s_rx_on) {
		log_call();
		s_rx_on = false;
		led(false, false);
		s_src = 0;
		s_enc = false;
		s_dirty = true;
	}
	static uint32_t batt_ms;

	if (now - batt_ms >= 10000u) {                       // drawn again only when it moved enough to see
		batt_ms = now;
		const uint8_t p = BATTERY_Percent();
		if (p / 7u != s_batt / 7u)
			s_dirty = true;
	}
	if (s_note && now - s_note_ms > 2500u)
		s_note = 0, s_dirty = true;
	if (full)
		s_drawn = 0xFF;
	if (full || s_dirty)
		draw_all();
	return APPS_STAY;
}

// ---- as a mode of the main screen (MODULATION) ----
static bool     s_vmode;
static uint32_t s_vm_said;

static void vm_tick(bool run)
{
	char b[24];

	if (!run) {
		if (s_vmode) {
			rx_stop();
			RADIO_Apply();
			s_vmode = false;
		}
		return;
	}
	rx_turn();
	if (s_src && s_src != s_vm_said) {                   // who talks, once a call
		char *o = who(b, s_dst, s_private);

		if (s_enc)
			Put(o, " ENC");
		else
			PutInt(Put(o, " "), (int)s_src);
		APP_ModeSay(b, s_enc ? COLOR_WARN : COLOR_INFO);
		s_vm_said = s_src;
	}
	if (ms() - s_heard_ms > 2000u)
		s_src = s_vm_said = 0;
}

static void kept_load(void)
{
	const StorageFeature_t *st = wv_store();

	memset(&s_k, 0, sizeof s_k);
	if (!st || st->load(KEPT_KEY, &s_k, sizeof s_k) != sizeof s_k) {
		s_k.tg = 1;
		s_k.nac = 0x293;
		s_k.id = 1;
		s_k.unit = 2;
		s_k.sq = SQ_ANY;
		s_k.vol = 5;
		s_k.g[0].id = 1;
	}
	memcpy(&s_saved, &s_k, sizeof s_k);
}

static void enter(void)
{
	s_wv_busy = false;
	s_wv_internal = APP_RxInternal();
	theme_read();
	kept_load();
	s_wv = s_k.vol - 1u < 9u ? s_k.vol : 5u;
	s_inv = false;
	s_wire = false;
	s_tr = T_OFF;
	s_oncall = s_following = false;
	s_nhit = 0;
	P25_Reset();
	s_src = s_vm_said = 0;
	s_heard_ms = ms() - 5000u;
	if (gAppMode) {                                      // as the main screen's mode
		s_in = 0;
		s_vmode = rx_start();
		return;
	}
	const InputFeature_t *f = (const InputFeature_t *)SYS_Feature(SYS_FEATURE_INPUT, INPUT_FEATURE_REV);

	s_in = f && f->size >= sizeof *f && f->claim(INPUT_PTT) ? f : 0;
	s_view = V_HOME;
	s_edit = 0;
	s_note = 0;
	s_rx_on = false;
	s_first = ptt_down();
	s_drawn = 0xFF;
	s_led = (const LightFeature_t *)SYS_Feature(SYS_FEATURE_LIGHT, LIGHT_FEATURE_REV);
	s_open_ms = gAppsUptimeMs;
	s_dirty = true;
	APP_OwnSide();
	s_waiting = s_first;
	if (!s_waiting && !rx_start() && !s_wv_busy)
		note("NO ROOM TO LISTEN");
}

static void leave(void)
{
	TEXT_End();
	led(false, false);
	s_led = 0;
	if (s_in)
		s_in->release(INPUT_PTT);
	s_in = 0;
	if (s_vmode) {
		if (!APP_Background(vm_tick))
			vm_tick(false);
		return;
	}
	save();
	rx_stop();
	RADIO_Apply();
}

static bool own_rx(void) { return true; }
USER_APP_FULL("P25", enter, key, tick, leave, false, true,
            "PTT  TALK\nUP/DN  CHANNEL\nMENU  SETTINGS\n1  TALKGROUPS\n2  RECENT\n3  ZONE\n4  VFO\n5  SCAN\n6  SWEEP\n9  FOLLOW\n7/8  WIRE LEVEL\nEXIT  LEAVE", own_rx);
#pragma clang attribute pop

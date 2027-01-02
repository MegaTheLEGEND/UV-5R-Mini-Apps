// A two-way digital voice radio app: the part every mode shares (M17, YSF, D-STAR, dPMR). The mode's own file has
// userapp.h's settings before it, then gives, before including this:
//   MODE_TITLE "M17"   MODE_KEY (its kept settings' key)   FIELDS[] (the settings, Field_t)   mode_defaults(Call_t *)
//   mode_reply(const char *who, Call_t *)   (a recent call answered)
// The receiver comes through dv.h (dvrx.c, dvfec.c, the mode's <mode>rx.c), its voice through VOICE_Frame, the
// transmitter through txmode.h (shtx.c, <mode>tx.c). SPDX-License-Identifier: GPL-3.0-or-later
#include "app/monitor.h"
#include "driver/bk4819.h"
#include "driver/system.h"
#include "driver/extflash.h"
#include "driver/gpio.h"
#include "driver/st7735s.h"
#include "ui/font.h"
#include "board.h"
#include "ui/textentry.h"
#include "platform/jl_sdk/fmrx.h"
#include "radio/radio.h"
#include "dv.h"

#ifndef SYS_FEATURE_RX_AUDIO
#error "build with the newest system's headers: without them a radio without the wire is taken for one with it"
#endif

// the system's theme: its colors in place of the fixed ones
static uint16_t s_col[THEME_COUNT];
static void theme_read(void)
{
	const ThemeFeature_t *t = (const ThemeFeature_t *)SYS_Feature(SYS_FEATURE_THEME, THEME_FEATURE_REV);

	for (unsigned i = 0; i < THEME_COUNT; i++)
		s_col[i] = t ? t->get(i) : i >= THEME_TEXT ? 0xFFFFu : 0u;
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

void *malloc(size_t n);
void free(void *p);
const char *TX_Send(const Call_t *c);                    // shtx.c
extern bool tx_ptt;

#define NLOG      6u
#define HOLD_MS   1500u                                  // a call stays up this long without a frame
#define NFIELD    (sizeof FIELDS / sizeof FIELDS[0])
#define NSET      (NFIELD + 1u)                          // and the power

#ifdef MODE_GROUPS                                       // saved talkgroups (NXDN, dPMR)
#define NTG 6u                                           // as many rows as the recent calls
typedef struct { Call_t c; uint8_t vol; uint32_t g[NTG]; } Kept_t;
#else
typedef struct { Call_t c; uint8_t vol; } Kept_t;
#endif
typedef struct { char who[24]; uint32_t at; } Log_t;

static Kept_t s_k, s_saved;
static Log_t  s_log[NLOG];
static uint8_t s_nlog;
static const InputFeature_t *s_in;
static const LightFeature_t *s_led;

enum { V_HOME, V_SET, V_CALLS, V_GROUPS };
static uint8_t  s_view, s_row, s_edit;   // edit: 0 none, 1 digits, 2 a name
static uint32_t s_num;
static TextEntry_t s_te;
static char     s_name[21];
static bool     s_dirty, s_first;        // s_first: opened with PTT still down
static uint32_t s_open_ms, s_note_ms;
static uint8_t  s_drawn = 0xFF;
static const char *s_note;
static bool     s_rx_on, s_scan;
static uint32_t s_scan_ms;
static uint8_t  s_batt;

// ---- voice: frames queued as they come, made into sound between the decoder's turns, handed to the DAC's queue
#define VQ      48u
#define PCMN    2048u
#define LEAD    1360u
static void     *s_rx, *s_vroom;
static uint8_t  (*s_vq)[DV_VB];
static int16_t  *s_pcm;
static volatile uint32_t s_pin, s_pout;
static volatile bool s_feed;
static uint32_t s_vin, s_vout, s_got_ms;
static bool     s_sound, s_hold, s_got;

// Made small, all of this file: the app is near its 48 KB, and its work is in the decoder and the encoder.
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)
static uint32_t ms(void)                                 // the app's clock stands still while it holds the radio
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

void DV_Voice(const uint8_t *bits)
{
	s_got_ms = ms();
	s_got = true;
	if (!wv_mute() && !gDv.sealed && s_vq && s_vin - s_vout < VQ) {
		for (unsigned i = 0; i < DV_VB; i++)
			s_vq[s_vin % VQ][i] = bits[i];
		s_vin++;
	}
}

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

static void play(void)                                   // with a head start: frames come in bunches
{
	const uint32_t have = s_pin - s_pout;

	if (!s_sound || (!have && FMRX_PcmQueued() == 0u))
		s_hold = true, s_feed = false;
	if (s_hold) {
		if (!have || (have < LEAD && (s_vout != s_vin || ms() - s_got_ms < 200u)))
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
		DV_Poll();
	}
	play();
}

static void tap(const int16_t *x, uint32_t n)            // in the wire's interrupt: into the decoder
{
	DV_Push(x, n);
	if (s_feed)
		feed();
}

// ---- the receiver: the radio stays tuned by the system (channel, zone, tones), the app opens its filters and listens ----
static bool     s_wire, s_parked;
static bool     s_known;                                 // the input is known: its icon is shown
static bool     s_waiting;                               // opened by PTT: the receiver not started yet

static void af_open(void)                                // the output stays open: the squelch would cut a digital signal
{
	const uint16_t af = BK4819_ReadRegister(0x47);

	if ((af & 0x0F00u) != 0x0100u)
		BK4819_WriteRegister(0x47, (uint16_t)((af & ~0x0F00u) | 0x0100u));
}

static void regs(void)
{
	const uint16_t r = BK4819_ReadRegister(0x2B);

	if ((r & 0x0700u) != 0x0700u)
		BK4819_WriteRegister(0x2B, (uint16_t)(r | 0x0700u));
	if (BK4819_ReadRegister(0x43) != DV_WIDE)
		BK4819_WriteRegister(0x43, DV_WIDE);
	af_open();
	wv_set();
}

#ifdef MODE_TRUNK                                          // trunking (the mode's trunk.h): the receiver may be elsewhere
static uint32_t s_tune;
#define RX_FREQ (s_tune ? s_tune : APP_Vfo()->freq)
static bool trunk_on(void);
static void trunk_stop(void);
static void trunk_draw(void);
static bool trunk_key(KEY_Code_t k);
static void trunk_tick(void);
#else
#define RX_FREQ (APP_Vfo()->freq)
#endif

static void park(void)                                   // the radio taken from the squelch (not as the main screen's mode)
{
	if (s_parked || gAppMode)
		return;
	RADIO_ProbeBegin();
	s_parked = true;
	RADIO_ProbeListen(RX_FREQ);
	const uint16_t af = BK4819_ReadRegister(0x47);
	RADIO_ProbeListen(0);
	BK4819_WriteRegister(0x47, af);
	regs();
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
	s_feed = false;
	if (s_sound)
		FMRX_PcmStop();
	s_sound = false;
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
}

static bool rx_start(void)
{
	s_rx = malloc(DV_ROOM + MODE_ROOM);
	s_vroom = malloc(VOICE_ROOM);
	s_vq = malloc(VQ * DV_VB);
	s_pcm = malloc(PCMN * 2u);
	s_feed = s_sound = s_got = false;
	s_vin = s_vout = s_pin = s_pout = 0;
	if (!s_rx || !s_vroom || !s_vq || !s_pcm) {
		rx_stop();
		return false;
	}
	DV_Reset(s_rx);
	VOICE_Reset(s_vroom);
	regs();
	s_wire = wv_start(tap);
	if (!s_wire) {
		rx_stop();
	} else {
		s_known = true;
		park();
		regs();
	}
	return s_wire;
}

static void rx_turn(void)
{
	static uint32_t reg_ms;
	const uint32_t now = ms();

	if (!s_wire)
		return;
	af_open();
	DV_Poll();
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
}

// ---- drawing: flat rows and a bar ----
static void row(int y, const char *s, uint16_t fg, uint16_t bg, unsigned scale)   // centered, the whole width
{
	unsigned n = 0;

	while (s[n])
		n++;
	if (n > 128u / (6u * scale))
		n = 128u / (6u * scale);
	const int w = (int)(n * 6u * scale), x = (128 - w) / 2, h = (int)(8u * scale);

	ST7735S_FillRect(0, y, x, h, bg);
	UI_PrintString(s, x, y, fg, bg, scale);
	ST7735S_FillRect(x + w, y, 128 - x - w, h, bg);
}

static void pair(int y, const char *l, const char *r, uint16_t fg, uint16_t bg, uint16_t rfg)
{
	unsigned n = 0;

	while (r[n])
		n++;
	ST7735S_FillRect(0, y - 2, 128, 13, bg);
	UI_PrintString(l, 4, y, fg, bg, 1);
	UI_PrintString(r, 124 - (int)n * 6, y, rfg, bg, 1);
}

// the battery as the system has it
static void battery(uint16_t fg, uint16_t bg)
{
	const uint8_t p = BATTERY_Percent();
	const uint16_t col = p < 15u ? COLOR_WARN : fg;

	s_batt = p;
	ST7735S_FillRect(108, 2, 17, 9, col);
	ST7735S_FillRect(109, 3, 15, 7, bg);
	ST7735S_FillRect(125, 4, 2, 5, col);
	ST7735S_FillRect(110, 4, (int)(p > 100u ? 13u : p * 13u / 100u), 5, col);
}

// a plug: heard over the wire. An arrow turned back: the radio's own audio (no wire)
static void bar(const char *l, const char *r, uint16_t fg, uint16_t bg, uint16_t rfg)
{
	static const uint16_t ICON[2][8] = {
		{ 0x050, 0x050, 0x1FC, 0x0F8, 0x070, 0x020, 0x020, 0x03F },
		{ 0x070, 0x088, 0x104, 0x107, 0x102, 0x080, 0x050, 0x030 } };
	unsigned n = 0;

	while (r[n])
		n++;
	ST7735S_FillRect(0, 2, 128, 10, bg);
	UI_PrintString(l, 4, 3, fg, bg, 1);
	UI_PrintString(r, 89 - (int)n * 6, 3, rfg, bg, 1);
	if (s_known)
		for (unsigned y = 0; y < 8u; y++)
			for (unsigned x = 0; x < 9u; x++)
				if (ICON[s_wv_internal][y] >> (8u - x) & 1u)
					ST7735S_FillRect(93 + (int)x, 3 + (int)y, 1, 1, fg);
	battery(fg, bg);
}

static void keys_line(const char *l, const char *r)
{
	ST7735S_FillRect(0, 114, 128, 2, COLOR_BAR);
	pair(118, l, r, COLOR_DIM, COLOR_BG, COLOR_DIM);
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

// ---- the settings ----
static void set_value(unsigned i, char *o)
{
	if (i == NFIELD) {
		Put(o, s_k.c.low ? "LOW" : "HIGH");
		return;
	}
	const Field_t *f = &FIELDS[i];
	const uint8_t *p = (const uint8_t *)&s_k.c + f->at;

	if (f->type == F_TEXT)
		Put(o, p[0] ? (const char *)p : "-");
	else
		PutInt(o, f->type == F_CODE ? (int)*(const uint16_t *)p : (int)*(const uint32_t *)p);
}

static void draw_home(void)
{
	char a[40], b[24];
	const bool rx = s_rx_on;
	const uint16_t head = rx ? (gDv.sealed ? COLOR_WARN : COLOR_RX) : COLOR_BAR;

	Put(a, rx ? (gDv.sealed ? "ENCRYPTED" : "RECEIVING") : s_scan ? "SCAN" : MODE_TITLE);
#ifdef MODE_TRUNK
	if (!rx && trunk_on())
		Put(a, "TRUNK");
#endif
	zone(b);
	b[10] = 0;
	ST7735S_FillRect(0, 0, 128, 2, head);
	bar(a, rx ? "" : b, rx ? COLOR_BG : COLOR_ACCENT, head, COLOR_DIM);
	ST7735S_FillRect(0, 12, 128, 5, COLOR_BG);
	if (rx) {
		ST7735S_FillRect(0, 17, 128, 69, COLOR_BG);
		for (unsigned i = 0; i < 5u; i++) {
			a[0] = 0;
			MODE_Line(i + 1u, a);
			row(18 + (int)i * 13, a, i ? COLOR_TEXT : COLOR_RX, COLOR_BG, 1);
		}
#ifdef MODE_TRUNK
	} else if (trunk_on()) {
		trunk_draw();
#endif
	} else {
		const char *name = APP_ChannelName();

		fq(a, APP_Vfo()->freq);
		a[9] = 0;
		row(17, a, COLOR_TEXT, COLOR_BG, 2);
		ST7735S_FillRect(0, 33, 128, 8, COLOR_BG);
		if (APP_ChannelMode() && name[0])
			row(41, name, COLOR_ACCENT, COLOR_BG, 1);
		else
			row(41, APP_ChannelMode() ? "CHANNEL" : "VFO", COLOR_DIM, COLOR_BG, 1);
		ST7735S_FillRect(0, 49, 128, 37, COLOR_BG);
#ifndef MODE_RXONLY
		for (unsigned i = 0; i < NFIELD && i < 2u; i++) {
#else
		for (unsigned i = 0; i < 0u; i++) {
#endif
			set_value(i, b);
			pair(60 + (int)i * 13, FIELDS[i].label, b, COLOR_DIM, COLOR_BG, COLOR_TEXT);
		}
	}
	ST7735S_FillRect(0, 86, 128, 28, COLOR_BG);
	if (s_note) {
		row(90, s_note, COLOR_WARN, COLOR_BG, 1);
	} else if (s_wv_busy) {
		row(90, "BUSY", COLOR_WARN, COLOR_BG, 1);
	} else if (rx && !s_wv_internal) {
		row(90, "WIRED", COLOR_DIM, COLOR_BG, 1);
	} else if (rx && (AUDIO_On() || wv_speaker())) {
		row(90, AUDIO_On() ? "VOICE TO THE PHONE" : "VOICE TO BLUETOOTH", COLOR_DIM, COLOR_BG, 1);
	} else if (rx) {
		row(88, "NO WIRE MOD", COLOR_WARN, COLOR_BG, 1);
		row(97, "DO THE WIRE MOD", COLOR_TEXT, COLOR_BG, 1);
		row(105, "TO HEAR THE VOICE", COLOR_TEXT, COLOR_BG, 1);
	}
#ifdef MODE_TRUNK
	keys_line(trunk_on() ? "EXIT" : "1 SWEEP", trunk_on() ? "" : "6 FOLLOW");
#else
	keys_line("MENU", "PTT TALK");
#endif
}

static void list_row(unsigned i, const char *l, const char *r)
{
	const bool on = i == s_row;

	pair(18 + (int)i * 13, l, r, on ? COLOR_BG : COLOR_TEXT, on ? COLOR_ACCENT : COLOR_BG, on ? COLOR_BG : COLOR_DIM);
}

static void draw_list(void)
{
	char a[24], b[24];

	if (s_view == V_SET) {
		bar("SETTINGS", "", COLOR_DIM, COLOR_BAR, COLOR_DIM);
		for (unsigned i = 0; i < NSET; i++) {
			set_value(i, b);
			if (s_edit && i == s_row) {
				if (s_edit == 2u)
					TEXT_Line(&s_te, b, 21);
				else
					PutInt(b, (int)s_num);
			}
			b[12] = 0;                                   // a long text: its start
			list_row(i, i < NFIELD ? FIELDS[i].label : "POWER", b);
		}
		keys_line(s_edit == 2u ? "MENU OK" : s_edit ? "MENU OK" : "MENU EDIT", s_edit == 2u ? TEXT_ModeName(&s_te) : "EXIT");
#ifdef MODE_GROUPS
	} else if (s_view == V_GROUPS) {
		bar("TALKGROUPS", "", COLOR_DIM, COLOR_BAR, COLOR_DIM);
		for (unsigned i = 0; i < NTG; i++) {
			if (s_k.g[i])
				PutInt(a, (int)s_k.g[i]);
			else
				Put(a, "-");
			Put(b, s_k.g[i] && s_k.g[i] == s_k.c.dst ? "IN USE" : "");
			list_row(i, a, b);
		}
		keys_line("MENU USE", "1 SET");
#endif
	} else {
		bar("RECENT", "", COLOR_DIM, COLOR_BAR, COLOR_DIM);
		for (unsigned i = 0; i < NLOG; i++) {
			if (i < s_nlog) {
				const uint32_t s = (ms() - s_log[i].at) / 1000u;

				Put(a, s_log[i].who);
				a[15] = 0;
				Put(PutInt(b, (int)(s < 60u ? s : s / 60u)), s < 60u ? "S" : "M");
			} else {
				Put(a, i ? "" : "NONE YET");
				b[0] = 0;
			}
			list_row(i, a, b);
		}
#ifdef MODE_GROUPS
		keys_line("MENU REPLY", "1 SAVE");
#else
		keys_line("MENU REPLY", "EXIT");
#endif
	}
}

static void draw_all(void)
{
	if (s_drawn != s_view)
		ST7735S_FillRect(0, 0, 128, 128, COLOR_BG);
	s_drawn = s_view;
	if (s_view == V_HOME)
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
	char w[24];

	w[0] = 0;
	if (!MODE_Who(w) || !w[0])
		return;
	bool same = s_nlog != 0;
	for (unsigned i = 0; same && i < sizeof w; i++) {
		same = s_log[0].who[i] == w[i];
		if (!w[i])
			break;
	}
	if (!same) {
		for (unsigned i = NLOG - 1u; i; i--)
			s_log[i] = s_log[i - 1u];
		memcpy(s_log[0].who, w, sizeof w);
		if (s_nlog < NLOG)
			s_nlog++;
		s_dirty = true;
	}
	s_log[0].at = ms();
}

// ---- transmit ----
static bool ptt_down(void) { return !GPIO_CheckBit(PIN_PTT) || !GPIO_CheckBit(PIN_PTT2); }

#ifndef MODE_RXONLY
static void tx_screen(void)
{
	char a[24], b[24];

	ST7735S_FillRect(0, 0, 128, 128, COLOR_BG);
	ST7735S_FillRect(0, 0, 128, 2, COLOR_TX);
	bar("TRANSMIT", "", COLOR_BG, COLOR_TX, COLOR_BG);
	for (unsigned i = 0; i < NFIELD && i < 2u; i++) {
		set_value(i, b);
		pair(30 + (int)i * 13, FIELDS[i].label, b, COLOR_DIM, COLOR_BG, COLOR_TEXT);
	}
	row(64, "TALK ON RED", COLOR_DIM, COLOR_BG, 1);
	fq(a, APP_Vfo()->freq);
	keys_line(a, s_k.c.low ? "LOW" : "HIGH");
}

// called by the sender once the microphone is being taken: talk now
void TX_Show(void) { led(true, false); }

static void hush(const int16_t *x, uint32_t n) { (void)x; (void)n; }

static void talk(void)
{
	const char *said;

	rx_stop();
	tx_screen();
	led(false, false);
	// Encoding the voice is more than 48 MHz can do, the clock with Bluetooth off. The system gives an app the fast
	// clock only while the wire's sampler is open, so it is opened for the send; the sender takes its timer over.
	const bool fast = WIRE_Start(hush);
	said = TX_Send(&s_k.c);
	if (fast)
		WIRE_Stop();
	led(false, false);
	s_waiting = false;
	rx_start();
	s_rx_on = false;
	s_scan = false;
	s_view = V_HOME;
	s_edit = 0;
	TEXT_End();
	note(said);
	s_drawn = 0xFF;
	draw_all();
}
#endif

// ---- keys ----
static int digit(KEY_Code_t k)
{
	static const uint8_t D[10] = { KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9 };

	for (int i = 0; i < 10; i++)
		if (k == D[i])
			return i;
	return -1;
}

static void save(void)
{
	const StorageFeature_t *st = wv_store();
	const uint8_t *a = (const uint8_t *)&s_k, *b = (const uint8_t *)&s_saved;

	for (unsigned i = 0; i < sizeof s_k; i++)
		if (a[i] != b[i]) {
			if (st && st->save(MODE_KEY, &s_k, sizeof s_k) == sizeof s_k)
				memcpy(&s_saved, &s_k, sizeof s_k);
			return;
		}
}

static void list_key(KEY_Code_t k)
{
	const unsigned n = s_view == V_SET ? NSET : NLOG;
	const int d = digit(k);

	if (s_edit == 2u) {
		const TextResult_t r = TEXT_Key(&s_te, k, ms());

		if (r == TEXT_DONE)
			memcpy((uint8_t *)&s_k.c + FIELDS[s_row].at, s_name, FIELDS[s_row].max + 1u);
		if (r != TEXT_EDITING)
			s_edit = 0;
		return;
	}
	if (s_edit == 1u) {
		if (d >= 0) {
			const uint32_t v = s_num * 10u + (uint32_t)d;
			s_num = v > FIELDS[s_row].max ? (uint32_t)d : v;
		} else if (k == KEY_ACT_MENU) {
			if (FIELDS[s_row].type == F_CODE)
				*(uint16_t *)((uint8_t *)&s_k.c + FIELDS[s_row].at) = (uint16_t)s_num;
			else
				*(uint32_t *)((uint8_t *)&s_k.c + FIELDS[s_row].at) = s_num;
			s_edit = 0;
		} else if (k == KEY_ACT_EXIT) {
			s_edit = 0;
		}
		return;
	}
	if (k == KEY_ACT_EXIT) {
		s_view = V_HOME;
	} else if (k == KEY_UP) {
		s_row = (uint8_t)((s_row + n - 1u) % n);
	} else if (k == KEY_DOWN) {
		s_row = (uint8_t)((s_row + 1u) % n);
	} else if (s_view == V_SET && k == KEY_ACT_MENU) {
		if (s_row == NFIELD) {
			s_k.c.low = !s_k.c.low;
		} else if (FIELDS[s_row].type == F_TEXT) {
			memcpy(s_name, (const uint8_t *)&s_k.c + FIELDS[s_row].at, FIELDS[s_row].max + 1u);
			TEXT_Start(&s_te, s_name, FIELDS[s_row].max, TEXT_NAME);
			s_edit = 2;
		} else {
			s_num = 0, s_edit = 1;
		}
	} else if (s_view == V_CALLS && k == KEY_ACT_MENU && s_row < s_nlog) {
		mode_reply(s_log[s_row].who, &s_k.c);
		s_view = V_HOME;
#ifdef MODE_GROUPS
	} else if (s_view == V_GROUPS && k == KEY_1) {
		s_k.g[s_row] = s_k.c.dst;                        // 1: the group in use, into this place
	} else if (s_view == V_GROUPS && k == KEY_ACT_MENU && s_k.g[s_row]) {
		s_k.c.dst = s_k.g[s_row];
		s_view = V_HOME;
	} else if (s_view == V_CALLS && k == KEY_1 && s_row < s_nlog) {
		const char *w = s_log[s_row].who;                // "source > group": that group into the list
		uint32_t tg = 0;
		unsigned at = 0;

		while (*w && *w != '>')
			w++;
		while (*w == '>' || *w == ' ')
			w++;
		while (*w >= '0' && *w <= '9')
			tg = tg * 10u + (uint32_t)(*w++ - '0');
		if (!tg)
			return;
		while (at < NTG && s_k.g[at] && s_k.g[at] != tg)    // where it is, or the first empty place
			at++;
		if (at < NTG)
			s_k.g[at] = tg;
		s_view = V_GROUPS, s_row = (uint8_t)(at % NTG);
#endif
	}
}

static void retune(void)                                 // after the channel or frequency moved
{
	if (s_wire)
		DV_Reset(s_rx);
	park();
}

#ifdef MODE_TRUNK
#include "trunk.h"
#endif

static AppsResult_t key(KEY_Code_t k)
{
	s_dirty = true;
	s_note = 0;
	if (s_view != V_HOME) {
		list_key(k);
		return APPS_STAY;
	}
#ifdef MODE_TRUNK
	if (trunk_key(k))
		return APPS_STAY;
#endif
	if (k == KEY_ACT_EXIT) {
		if (!s_scan)
			return APPS_EXIT;
		s_scan = false;
		return APPS_STAY;
	}
	if (wv_key(k, s_wire)) {
		s_k.vol = s_wv;
		note(s_wv_internal ? "NO WIRE LEVEL HERE" : "WIRE LEVEL SET");
	} else if (k == KEY_UP || k == KEY_DOWN) {
		s_scan = false;
		unpark();
		APP_Step(k == KEY_UP ? 1 : -1);
		retune();
#ifndef MODE_RXONLY
	} else if (k == KEY_ACT_MENU) {
		s_view = V_SET, s_row = 0;
#endif
	} else if (k == KEY_2) {
		s_view = V_CALLS, s_row = 0;
#ifdef MODE_GROUPS
	} else if (k == KEY_9) {
		s_view = V_GROUPS, s_row = 0;
#endif
	} else if (k == KEY_3) {
		unpark();
		zone_next();
		retune();
	} else if (k == KEY_4) {
		unpark();
		APP_SetChannelMode(!APP_ChannelMode());
		retune();
	} else if (k == KEY_5) {                             // scan the memory channels (of the zone, if one is chosen)
		s_scan = !s_scan;
		if (s_scan && !APP_ChannelMode()) {
			unpark();
			APP_SetChannelMode(true);
			retune();
		}
		s_scan_ms = ms();
	} else if (k == KEY_STAR) {
		gDvInvert = !gDvInvert;
		note("LEVELS TURNED");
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
#ifdef MODE_RXONLY
			note("LISTEN ONLY");
#else
#ifdef MODE_TRUNK
			if (trunk_on()) {
				note("EXIT");
				return APPS_STAY;
			}
#endif
			talk();
#endif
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
#ifdef MODE_TRUNK
	trunk_tick();
#endif

	const bool on = s_wire && (MODE_Call() || (s_got && now - s_got_ms < HOLD_MS));
	static uint32_t shown_ms;

	if (on != s_rx_on) {
		s_rx_on = on;
		led(false, on);
		s_dirty = true;
		shown_ms = now;
	}
	if (on) {
		log_call();
		if (now - shown_ms >= 500u)                      // what is known of the call grows as it goes
			shown_ms = now, s_dirty = true;
	}
	if (s_scan && s_wire) {
		if (on || (s_got && now - s_got_ms < 4000u))
			s_scan_ms = now;
		else if (now - s_scan_ms >= 1500u) {
			unpark();
			APP_Step(1);
			retune();
			s_scan_ms = now;
			s_got = false;
			s_dirty = true;
		}
	}
	static uint32_t batt_ms;

	if (now - batt_ms >= 10000u) {
		batt_ms = now;
		if (BATTERY_Percent() / 7u != s_batt / 7u)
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
static uint32_t s_vm_calls;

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
	if (!MODE_Call())
		s_vm_calls = 0;
	else if (s_vm_calls != gDv.calls + 1u) {             // who talks, once a call
		b[0] = 0;
		if (MODE_Who(b)) {
			APP_ModeSay(b, gDv.sealed ? COLOR_WARN : COLOR_INFO);
			s_vm_calls = gDv.calls + 1u;
		}
	}
}

static void kept_load(void)
{
	const StorageFeature_t *st = wv_store();

	memset(&s_k, 0, sizeof s_k);
#ifdef MODE_GROUPS
	const int n = st ? (int)st->load(MODE_KEY, &s_k, sizeof s_k) : 0;
	if (n != (int)sizeof s_k && n != (int)offsetof(Kept_t, g)) {    // the shorter one: settings from before the groups
#else
	if (!st || st->load(MODE_KEY, &s_k, sizeof s_k) != sizeof s_k) {
#endif
		memset(&s_k, 0, sizeof s_k);                  // another version's settings may have been read in part
		mode_defaults(&s_k.c);
		s_k.vol = 5;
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
	s_wire = s_scan = false;
#ifdef MODE_INIT
	MODE_INIT();
#endif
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
#ifdef MODE_TRUNK
	trunk_stop();
#endif
	rx_stop();
	RADIO_Apply();
}

static bool own_rx(void) { return true; }
#ifdef MODE_GROUPS
#define KEY_GROUPS "\n9  GROUPS"
#else
#define KEY_GROUPS ""
#endif
#ifdef MODE_RXONLY
#define KEY_HELP "UP/DN  CHANNEL\n1  SWEEP 450-470\n6  FOLLOW\n2  RECENT\n3  ZONE\n4  VFO\n5  SCAN\n*  FLIP\n7/8  WIRE LEVEL\nEXIT  STOP/LEAVE"
#elif defined(MODE_TRUNK)
#define KEY_HELP "1 SWEEP\n6 FOLLOW\n2 RECENT\n3 ZONE\n4 VFO\n5 SCAN" KEY_GROUPS
#else
#define KEY_HELP "PTT  TALK\nUP/DN  CHANNEL\nMENU  SETTINGS\n2  RECENT\n3  ZONE\n4  VFO\n5  SCAN\n*  FLIP\n7/8  WIRE LEVEL" KEY_GROUPS "\nEXIT  LEAVE"
#endif
#pragma clang attribute pop

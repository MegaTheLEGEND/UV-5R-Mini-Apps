// SONDRE RX: weather balloons. Tunes 400 to 406 MHz, finds a radiosonde by itself if asked to, reads what it sends down and shows it:
// where it is and how high, climb or fall, wind, temperature, humidity. Vaisala RS41 and GRAW DFM-06, -09, -17. Receive only.
// This file is the app: the receiver, the keys, the screen. sonde_rx.c makes bits of the sound, sonde_rs41.c and sonde_dfm.c read them.
#define APP_VERSION "1.0"
#define APP_NEEDS "SYS_Feature"
#include "app/userapp.h"
#include "driver/bk4819.h"
#include "sonde.h"
#include "qr.h"

#ifdef __clang__
#pragma clang attribute push (__attribute__((target("arch=r3"))), apply_to = function)
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)   // the app has to fit in 16 KB
#endif

void *malloc(size_t n);
void free(void *p);

#define F_LO   40000000u                         // 10 Hz units
#define F_HI   40600000u
#define F_STEP 1000u                             // 10 kHz
#define F_SCAN 40015000u                         // the weather sondes' band starts here
#define NSCAN  ((F_HI - F_SCAN) / F_STEP + 1u)
#define NHIT   8u
#define STEPS  12u                               // the screen: this many pieces, one a tick

// kept in the app's own bytes: the settings, and where the last sonde was heard, for the walk to it
typedef struct {
	uint32_t f;
	int32_t  lat, lon, alt;
	char     id[12], model[12];
	uint8_t  feet, there, h, m;
} Keep_t;
#define KEY_KEEP 0x31444E53u                     // "SND1"

enum { LISTEN, SWEEP, TRY };
enum { NOTHING, ABOUT, HELP };                     // over the other pages
static Keep_t   s_keep;
static void    *s_room;
static uint8_t *s_level;                         // the sweep's, NSCAN of them
static uint32_t s_f, s_hit[NHIT], s_try_ms, s_news, s_fixes, s_news_ms, s_next_ms, s_save_ms;
static uint16_t s_keep2b, s_keep48, s_at;
static uint8_t  s_state, s_nhit, s_ihit, s_page, s_row, s_ntyped;
static char     s_typed[8], s_who[12];
static bool     s_on, s_rx, s_internal, s_unsaved, s_wrong;
static float    s_top;
static const InputFeature_t *s_in;
static const LightFeature_t *s_light;
static uint32_t s_claimed, s_lamp_ms;
static uint8_t  s_over, s_taps;
static bool     s_lit, s_lamp_down, s_lamp_held;

static uint32_t ms(void)                         // the app's own clock stands still while something holds the main loop; this one does not
{
	static uint32_t last, rest, total;
	uint32_t now = SYSTEM_Raw(), per = SYSTEM_TicksPerSec() / 1000u;

	if (!per)
		return gAppsUptimeMs;
	rest += now - last;
	last = now;
	total += rest / per;
	rest %= per;
	return total;
}

// ---- the receiver ----
static void tap(const int16_t *x, uint32_t n) { SONDE_Push(x, n); }   // in the sampler's interrupt

static void listen(uint32_t f)                   // the chip's sound to the decoder, all its filters off, the speaker silent
{
	uint16_t af;

	s_f = f;
	if (!s_on) {
		RADIO_ProbeBegin();
		s_keep2b = BK4819_ReadRegister(0x2B);
		s_keep48 = BK4819_ReadRegister(0x48);
		s_on = true;
	}
	RADIO_ProbeListen(f);
	af = BK4819_ReadRegister(0x47);
	RADIO_ProbeListen(0);                        // puts the amplifier off, and the output too: that one on again
	BK4819_WriteRegister(0x47, af);
	BK4819_WriteRegister(0x2B, (uint16_t)(s_keep2b | 0x0700u));
	BK4819_WriteRegister(0x43, 0x3028);
	BK4819_WriteRegister(0x48, s_internal ? 0xB3BFu : 0xB3B0u);
	SONDE_Retune();
	s_news = s_fixes = 0;
	s_top = -1000.0f;
}

static void quiet(void)
{
	if (!s_on)
		return;
	BK4819_WriteRegister(0x2B, s_keep2b);
	BK4819_WriteRegister(0x48, s_keep48);
	RADIO_ProbeEnd();
	s_on = false;
}

static int dbm(void) { return (int)(BK4819_ReadRegister(0x67) & 0x1FFu) / 2 - 160; }

// ---- what is kept ----
static const StorageFeature_t *store(void) { return (const StorageFeature_t *)SYS_Feature(SYS_FEATURE_STORE, 1); }

static void save(void)                           // a write holds the radio up: only when nothing is being heard
{
	const StorageFeature_t *st = store();

	if (!s_unsaved)
		return;
	if (!st || st->save(KEY_KEEP, &s_keep, sizeof s_keep) == sizeof s_keep)
		s_unsaved = false;
}

static void heard(void)                          // what the decoders found since the last look
{
	if (gStat.news != s_news) {
		s_news = gStat.news;
		s_news_ms = ms();
		for (unsigned i = 0; i < sizeof s_who; i++)
			if (s_who[i] != gTlm.id[i]) {        // another one
				s_who[i] = gTlm.id[i];
				s_top = -1000.0f;
			}
		if (gTlm.has & HAS_ALT && gTlm.alt > s_top)
			s_top = gTlm.alt;
	}
	if (gStat.fixes != s_fixes) {
		s_fixes = gStat.fixes;
		if (!gTlm.id[0] || !(gTlm.has & HAS_ALT))
			return;
		s_keep.lat = gTlm.lat;
		s_keep.lon = gTlm.lon;
		s_keep.alt = (int32_t)gTlm.alt;
		memcpy(s_keep.id, gTlm.id, sizeof s_keep.id);
		memcpy(s_keep.model, gTlm.model, sizeof s_keep.model);
		s_keep.h = gTlm.has & HAS_TIME ? gTlm.h : 255u;
		s_keep.m = gTlm.m;
		s_keep.f = s_f;
		s_keep.there = 1;
		s_unsaved = true;
	}
	if (s_unsaved && s_state == LISTEN && ms() - s_news_ms > 15000u && ms() - s_save_ms > 6000u) {
		s_save_ms = ms();
		save();
	}
}

// ---- the search ----
static void look(void)                           // the sweep is done: its strongest signals
{
	unsigned mid = 0, n;

	for (; mid < 255u; mid++) {                  // half of the band is at or under this: the noise
		n = 0;
		for (unsigned i = 0; i < NSCAN; i++)
			n += s_level[i] <= mid;
		if (n * 2u >= NSCAN)
			break;
	}
	for (s_nhit = 0; s_nhit < NHIT; s_nhit++) {
		unsigned top = 0, a, b, v;
		for (unsigned i = 1; i < NSCAN; i++)
			if (s_level[i] > s_level[top])
				top = i;
		v = s_level[top];
		if (v < mid + 12u)                       // 6 dB over the noise
			break;
		for (a = top; a && s_level[a - 1u] + 4u >= v; a--)
			;
		for (b = top; b + 1u < NSCAN && s_level[b + 1u] + 4u >= v; b++)
			;
		s_hit[s_nhit] = F_SCAN + (a + b) / 2u * F_STEP;   // the middle of it
		for (unsigned i = a > 2u ? a - 2u : 0; i <= b + 2u && i < NSCAN; i++)
			s_level[i] = 0;
	}
}

static void scan(bool on)
{
	if (on && s_level && s_rx) {
		s_state = SWEEP;
		s_at = 0;
	} else if (s_state != LISTEN) {
		if (s_state == SWEEP)
			listen(s_f);
		s_state = LISTEN;
	}
}

static void scan_turn(void)
{
	if (s_state == SWEEP) {
		for (unsigned i = 0; i < 3u && s_at < NSCAN; i++, s_at++) {
			uint16_t v = RADIO_ProbeRssi(F_SCAN + s_at * F_STEP, 3200);
			s_level[s_at] = (uint8_t)(v > 255u ? 255u : v);
		}
		if (s_at < NSCAN)
			return;
		s_at = 0;
		look();
		if (!s_nhit)
			return;                              // nothing: again
		s_ihit = 0;
	} else if (gStat.good >= 2u) {
		s_state = LISTEN;                        // found
		return;
	} else if (ms() - s_try_ms < (gStat.syncs ? 5000u : 2600u))   // an RS41 speaks once a second
		return;
	else if (++s_ihit >= s_nhit) {
		s_state = SWEEP;
		s_at = 0;
		return;
	}
	s_state = TRY;
	listen(s_hit[s_ihit]);
	s_try_ms = ms();
}

// ---- the screen ----
static char *uns(char *o, uint32_t v, unsigned least)   // at least so many digits
{
	char t[12];
	unsigned n = 0;

	do
		t[n++] = (char)('0' + v % 10u), v /= 10u;
	while ((v || n < least) && n < 11u);
	while (n)
		*o++ = t[--n];
	*o = 0;
	return o;
}

static char *dec(char *o, float v, unsigned places)
{
	uint32_t u, k = 1;

	for (unsigned i = 0; i < places; i++)
		k *= 10u;
	u = (uint32_t)((v < 0 ? -v : v) * (float)k + 0.5f);
	if (v < 0 && u)
		*o++ = '-';
	o = uns(o, u / k, 1);
	if (places) {
		*o++ = '.';
		o = uns(o, u % k, places);
	}
	return o;
}

static char *deg(char *o, int32_t v, char plus, char minus)   // 45.66836 N
{
	uint32_t u = ((uint32_t)(v < 0 ? -(int64_t)v : v) + 50u) / 100u;

	o = uns(o, u / 100000u, 1);
	*o++ = '.';
	o = uns(o, u % 100000u, 5);
	*o++ = ' ';
	*o++ = v < 0 ? minus : plus;
	*o = 0;
	return o;
}

static char *mhz(char *o, uint32_t f)
{
	o = uns(o, f / 100000u, 1);
	*o++ = '.';
	return uns(o, f % 100000u / 100u, 3);
}

static char *height(char *o, float m)
{
	o = dec(o, s_keep.feet ? m * 3.28084f : m, 0);
	return Put(o, s_keep.feet ? " FT" : " M");
}

static char *right(char *b, const char *t)       // t at the right end of a row of 21
{
	unsigned n = 0, k = 0;

	while (b[n])
		n++;
	while (t[k])
		k++;
	while (n + k < 21u)
		b[n++] = ' ';
	return Put(b + n, t);
}

static uint16_t idle_row(unsigned r, char *b)    // nothing heard yet on this frequency
{
	char *o;

	switch (r) {
	case 2:
		if (!s_rx)
			Put(b, s_room ? "NO RX AUDIO" : "NO ROOM IN MEMORY");
		else if (s_state == SWEEP)
			Put(PutInt(Put(b, "LOOKING "), (int)(s_at * 100u / NSCAN)), "%");
		else if (s_state == TRY) {
			o = PutInt(Put(b, "TRYING "), s_ihit + 1);
			PutInt(Put(o, " OF "), s_nhit);
		} else
			Put(b, gStat.syncs ? "SOMETHING IS THERE" : "LISTENING");
		return s_rx ? COLOR_ACCENT : COLOR_WARN;
	case 3: Put(b, s_rx ? "" : s_room ? "SYSTEM 1.0.29 OR WIRE" : ""); return COLOR_WARN;
	case 4: Put(b, "*  FIND A SONDE"); return COLOR_DIM;
	case 5: Put(b, "UP/DN  0-9  TUNE"); return COLOR_DIM;
	case 6:
		if (s_keep.there) {
			o = Put(Put(b, "LAST "), s_keep.id);
			if (s_keep.h < 24u) {
				char t[8];
				o = uns(t, s_keep.h, 2);
				*o++ = ':';
				Put(uns(o, s_keep.m, 2), "Z");
				right(b, t);
			}
		}
		return COLOR_INFO;
	case 7: if (s_keep.there) deg(Put(b, "LAT "), s_keep.lat, 'N', 'S'); return COLOR_INFO;
	case 8: if (s_keep.there) deg(Put(b, "LON "), s_keep.lon, 'E', 'W'); return COLOR_INFO;
	case 9: if (s_keep.there) height(Put(b, "ALT "), (float)s_keep.alt); return COLOR_INFO;
	}
	return COLOR_TEXT;
}

static uint16_t main_row(unsigned r, char *b, bool old)
{
	char t[22], *o;
	uint32_t ago = (ms() - s_news_ms) / 1000u;
	bool ft = s_keep.feet;
	float v = gTlm.climb < 0 ? -gTlm.climb : gTlm.climb;

	switch (r) {
	case 1:
		Put(b, gTlm.id[0] ? gTlm.id : "WHO IS IT?");
		right(b, gTlm.model);
		return COLOR_INFO;
	case 4:
		if (!(gTlm.has & HAS_CLIMB))
			return COLOR_TEXT;
		o = Put(b, v <= 0.5f ? "LEVEL " : gTlm.climb < 0 ? "FALLS " : "CLIMBS ");
		if (ft)
			Put(dec(o, v * 196.85f, 0), " FT/MIN");
		else
			Put(dec(o, v, 1), " M/S");
		return old ? COLOR_DIM : gTlm.climb < -0.5f ? COLOR_WARN : COLOR_RX;
	case 5: gTlm.has & HAS_POS ? deg(Put(b, "LAT "), gTlm.lat, 'N', 'S') : Put(b, "LAT --"); break;
	case 6: gTlm.has & HAS_POS ? deg(Put(b, "LON "), gTlm.lon, 'E', 'W') : Put(b, "LON --"); break;
	case 7:
		if (!(gTlm.has & HAS_WIND))
			break;
		o = dec(Put(b, "MOVES "), ft ? gTlm.speed * 2.23694f : gTlm.speed, 0);
		uns(Put(o, ft ? " MPH TO " : " M/S TO "), (uint32_t)(gTlm.course + 0.5f) % 360u, 3);
		break;
	case 8:
		if (gTlm.has & HAS_T)
			o = Put(dec(Put(b, "TEMP "), ft ? gTlm.t * 1.8f + 32.0f : gTlm.t, 1), ft ? "F" : "C");
		else if (gTlm.kind == SONDE_RS41)        // its calibration comes in 51 parts, one a second
			Put(PutInt(Put(b, "TEMP WAIT "), gStat.cal), "/51");
		else
			Put(b, "TEMP --");
		if (gTlm.has & HAS_RH) {
			Put(dec(Put(t, "RH "), gTlm.rh, 0), "%");
			right(b, t);
		}
		break;
	case 9:
		if (gTlm.has & HAS_TIME) {
			o = uns(b, gTlm.h, 2);
			*o++ = ':';
			o = uns(o, gTlm.m, 2);
			*o++ = ':';
			Put(uns(o, gTlm.s, 2), "Z");
		}
		if (old)
			ago < 600u ? Put(PutInt(Put(t, "LOST "), (int)ago), "S") : Put(PutInt(Put(t, "LOST "), (int)(ago / 60u)), "MIN");
		else
			uns(Put(t, "#"), gTlm.frame, 1);
		right(b, t);
		return old ? COLOR_WARN : COLOR_DIM;
	}
	return old ? COLOR_DIM : COLOR_TEXT;
}

static uint16_t more_row(unsigned r, char *b)
{
	char *o;

	switch (r) {
	case 1:
		Put(b, gTlm.id);
		right(b, gTlm.model);
		return COLOR_INFO;
	case 2: if (s_top > -999.0f) height(Put(b, "HIGHEST "), s_top); break;
	case 3: gTlm.has & HAS_P ? Put(dec(Put(b, "PRESSURE "), gTlm.p, 1), " HPA") : Put(b, "PRESSURE --"); break;
	case 4: gTlm.has & HAS_BATT ? Put(dec(Put(b, "BATTERY "), gTlm.batt, 1), " V") : Put(b, "BATTERY --"); break;
	case 5: gTlm.has & HAS_SATS ? PutInt(Put(b, "GPS SATS "), gTlm.sats) : Put(b, "GPS SATS --"); break;
	case 6: gTlm.has & HAS_FREQ ? mhz(Put(b, "SENDS ON "), gTlm.khz * 100u) : Put(b, "SENDS ON --"); break;
	case 7:
		o = uns(Put(b, "GOOD "), gStat.good, 1);
		uns(Put(o, " BAD "), gStat.bad, 1);
		break;
	case 8: uns(Put(b, "REPAIRED "), gStat.fixed, 1); return COLOR_DIM;
	case 9: uns(Put(b, s_internal ? "INTERNAL MISSED " : "WIRE MISSED "), gStat.lost, 1); return COLOR_DIM;
	}
	return COLOR_TEXT;
}

static void piece(unsigned k)                    // rows 0 to 9, and the height in large letters over rows 2 and 3
{
	char b[48], t[12];
	uint16_t c = COLOR_TEXT;
	bool data = gTlm.kind != SONDE_NONE, big = data && !s_page, old = ms() - s_news_ms > 5000u;

	b[0] = 0;
	if (k == 10u || k == 11u) {
		if (!big || k == 11u)
			return;
		if (gTlm.has & HAS_ALT)
			height(b, gTlm.alt);
		else
			Put(b, "NO GPS");
		for (unsigned n = 0, end = 0; n < 10u; n++) {   // over what was there
			end = end || !b[n];
			if (end)
				b[n] = ' ';
		}
		b[10] = 0;
		PrintBig(40, b, old ? COLOR_DIM : COLOR_ACCENT);
		return;
	}
	if (k == 0u) {
		if (s_ntyped) {
			char *o = Put(b, s_typed);
			for (unsigned i = s_ntyped; i < 6u; i++)
				*o++ = '-';
			*o = 0;
			Put(o, " MHZ");
			for (unsigned i = 15; i > 3u; i--)   // 403--- to 403.---
				b[i] = b[i - 1u];
			b[3] = '.';
			c = COLOR_ACCENT;
		} else if (s_wrong) {
			Put(b, "400 TO 406 MHZ ONLY");
			c = COLOR_WARN;
		} else {
			Put(mhz(b, s_state == SWEEP ? F_SCAN + s_at * F_STEP : s_f), " MHZ");
			if (s_on && s_state != SWEEP) {
				Put(PutInt(t, dbm()), "DBM");
				right(b, t);
			}
		}
	} else if (!data)
		c = idle_row(k, b);
	else if (s_page)
		c = more_row(k, b);
	else if (k == 2u || k == 3u)
		return;
	else
		c = main_row(k, b, old);
	b[21] = 0;
	Print((int)k, b, c);
}

// ---- the pages over it ----
#define QR_PX 3u                                 // pixels a square: 99 of 128, the white around it has to stay
static void about_piece(unsigned y)               // a row of squares a tick
{
	if (y >= QR_N)
		return;
	ST7735S_SetWindow((LCD_WIDTH - QR_N * QR_PX) / 2u, (uint8_t)(20u + y * QR_PX), QR_N * QR_PX, QR_PX);
	for (unsigned i = 0; i < QR_PX; i++)
		for (unsigned x = 0; x < QR_N * QR_PX; x++) {
			unsigned m = x / QR_PX;
			ST7735S_PushPixel(QR[y][m / 8u] << (m & 7u) & 0x80u ? RGB565(0, 0, 0) : RGB565(255, 255, 255));
		}
	ST7735S_End();
}

static const char HELP_TEXT[] =                  // the radio's own help page has it too
	"*  FIND A SONDE\n"
	"UP/DN  10 KHZ\n"
	"0-9  TYPE MHZ\n"
	"MENU  MORE DATA\n"
	"V/M  METERS/FEET\n"
	"LAMP  LIGHT\n"
	"LAMP X2  ABOUT\n"
	"EXIT  STOP/LEAVE\n"
	"TEMP TAKES UP TO 51 S\n"
	"MOVES TO: DEGREES\n";

static void help_piece(unsigned r)
{
	const char *p = HELP_TEXT;
	char b[24];
	unsigned n = 0;

	if (r > 9u)
		return;
	for (unsigned i = r; i; p++)
		i -= *p == '\n';
	for (; p[n] != '\n'; n++)
		b[n] = p[n];
	b[n] = 0;
	Print((int)r, b, r < 8u ? COLOR_TEXT : COLOR_DIM);
}

static void over(uint8_t what)                   // NOTHING: back to the page under it
{
	s_over = what;
	s_row = 0;
	if (what == NOTHING)
		return;                                  // tick() draws it all again
	if (what == ABOUT)
		Clear("ABOUT", "V" APP_VERSION);
	else
		Clear("SONDRE RX", "HELP");
	if (what == ABOUT)
		ST7735S_FillRect(0, 11, LCD_WIDTH, LCD_HEIGHT - 11, RGB565(255, 255, 255));
}

// The lamp key is the app's while it is open: a tap the light, two quick ones ABOUT, held the help, as the radio does it itself.
static void lamp(void)
{
	InputEdge_t e[4];
	uint8_t n;

	if (!(s_claimed & INPUT_BIT(KEY_LAMP)))
		return;
	n = s_in->edges(e, 4);
	for (unsigned i = 0; i < n; i++) {
		if (e[i].contact != KEY_LAMP)
			continue;
		if (e[i].down)
			s_lamp_held = false;
		else if (s_lamp_down && !s_lamp_held && ++s_taps == 2u) {
			s_taps = 0;
			over(s_over == ABOUT ? NOTHING : ABOUT);
		}
		s_lamp_down = e[i].down;
		s_lamp_ms = ms();
	}
	if (s_lamp_down && !s_lamp_held && ms() - s_lamp_ms >= KEY_LONG_MS) {
		s_lamp_held = true;
		s_taps = 0;
		over(HELP);
	} else if (s_taps && !s_lamp_down && ms() - s_lamp_ms >= 400u) {   // no second one came
		s_taps = 0;
		s_lit = !s_lit;
		s_light->flashlight(s_lit);
	}
}

// ---- the app ----
static void tune(uint32_t f)
{
	scan(false);
	if (f < F_LO)
		f = F_HI;
	if (f > F_HI)
		f = F_LO;
	s_keep.f = f;
	s_unsaved = true;
	listen(f);
}

static void enter(void)
{
	const StorageFeature_t *st = store();
	bool old;

	ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);   // the next one writes its lines over the menu, which stays between them
	old = !APP_RxOpen("SONDRE RX", false);
	s_state = LISTEN;
	s_on = s_rx = s_unsaved = s_wrong = false;
	s_page = s_row = s_ntyped = 0;
	memset(&s_keep, 0, sizeof s_keep);
	if (!st || st->load(KEY_KEEP, &s_keep, sizeof s_keep) != sizeof s_keep || s_keep.f < F_LO || s_keep.f > F_HI) {
		memset(&s_keep, 0, sizeof s_keep);
		s_keep.f = 40300000u;
	}
	s_keep.id[sizeof s_keep.id - 1u] = s_keep.model[sizeof s_keep.model - 1u] = 0;
	APP_HoldSaves(true);
	s_in = (const InputFeature_t *)SYS_Feature(SYS_FEATURE_INPUT, INPUT_FEATURE_REV);
	s_light = (const LightFeature_t *)SYS_Feature(SYS_FEATURE_LIGHT, 1);
	s_over = s_taps = 0;
	s_claimed = 0;
	s_lit = s_lamp_down = s_lamp_held = false;
	if (s_in && s_in->claim(INPUT_PTT))          // PTT does nothing here
		s_claimed = INPUT_PTT;
	if (s_in && s_light && s_in->claim(INPUT_BIT(KEY_LAMP)))
		s_claimed |= INPUT_BIT(KEY_LAMP);
	s_room = malloc(SONDE_Room());
	s_level = malloc(NSCAN);
	SONDE_Reset(s_room);
	if (s_room)
		s_rx = APP_RxStart(tap);
	s_internal = !old && s_rx && APP_RxInternal();
	s_news_ms = s_save_ms = ms();
	listen(s_keep.f);
}

static void leave(void)
{
	if (s_rx)
		WIRE_Stop();
	SONDE_Reset(0);
	quiet();
	save();
	free(s_level);
	free(s_room);
	s_level = 0;
	s_room = 0;
	if (s_lit)
		s_light->flashlight(false);
	if (s_claimed)
		s_in->release(s_claimed);
	s_claimed = 0;
	s_in = 0;
	APP_HoldSaves(false);
}

static AppsResult_t key(KEY_Code_t k0)
{
	KEY_Code_t k = (KEY_Code_t)KEY_BASE(k0);
	int d = KEY_Digit(k);

	if (s_over) {                                // any key: back
		over(NOTHING);
		return APPS_STAY;
	}
	s_wrong = false;
	s_row = 0;
	if (d >= 0) {
		if (s_state != LISTEN)
			scan(false);
		s_typed[s_ntyped++] = (char)('0' + d);
		s_typed[s_ntyped] = 0;
		if (s_ntyped == 6u) {
			uint32_t f = 0;
			for (unsigned i = 0; i < 6u; i++)
				f = f * 10u + (uint32_t)(s_typed[i] - '0');
			s_ntyped = 0;
			f *= 100u;
			if (f < F_LO || f > F_HI)
				s_wrong = true;
			else
				tune(f);
		}
		return APPS_STAY;
	}
	if (k == KEY_ACT_EXIT) {
		if (s_ntyped)
			s_ntyped = 0;
		else if (s_state != LISTEN)
			scan(false);
		else
			return APPS_EXIT;
		return APPS_STAY;
	}
	s_ntyped = 0;
	if (k == KEY_ACT_UP)
		tune(s_f + F_STEP);
	else if (k == KEY_ACT_DOWN)
		tune(s_f - F_STEP);
	else if (k == KEY_STAR)
		scan(s_state == LISTEN);
	else if (k == KEY_ACT_MENU)
		s_page ^= 1u;
	else if (k == KEY_VM) {
		s_keep.feet ^= 1u;
		s_unsaved = true;
	}
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	static uint8_t shown;                        // which of the three pictures is on the screen
	uint8_t now = (uint8_t)(gTlm.kind == SONDE_NONE ? 0u : 1u + s_page);

	if (s_state != SWEEP)
		SONDE_Poll();
	heard();
	if (s_state != LISTEN)
		scan_turn();
	lamp();
	if (s_over) {
		shown = 255;                             // the page under it: whole again
		if (full)
			over(s_over);
		if (s_row < 255u)
			s_over == ABOUT ? about_piece(s_row) : help_piece(s_row), s_row++;
		return APPS_STAY;
	}
	if (full || now != shown) {
		shown = now;
		Clear("SONDRE RX", !s_rx ? "" : s_internal ? "INT" : "WIRE");   // six letters fit
		s_row = 0;
	}
	if (s_row >= STEPS) {
		if (ms() - s_next_ms < 300u)
			return APPS_STAY;
		s_row = 0;
	}
	if (!s_row)
		s_next_ms = ms();
	piece(s_row++);
	return APPS_STAY;
}

#ifdef __clang__
#pragma clang attribute pop
#pragma clang attribute pop
#endif
USER_APP_RX("SONDRE RX", enter, key, tick, leave,
            HELP_TEXT);

/* Open-UV5R-Mini: AIRPORT: the air traffic control channels of the world's large airports, AM, receive only.
 * Made after RAILROAD (by TrimbleSoftware, railroad/railroad.c): the scan, the squelch, the monitor and the skip marks are
 * that app's, for AM and for a list of an airport's own.
 *
 * Three screens: the countries, a country's airports (IATA code and city), an airport's frequencies. The last one opens
 * scanning. The table is airports.h, made by mkairports.py from OurAirports' open data.
 *
 * ATIS, weather and VOLMET talk without a stop, so the scan would never leave them: they are skipped until MENU puts them in
 * (unless an airport has nothing else). They can be tuned by hand.
 *
 * 8.33 kHz channels: the table has the channel's name, as pilots and charts say it (121.935); what is tuned is the carrier
 * (121.93333). See carrier().
 *
 * Squelch: the radio's own setting, 0 to 9. RADIO_Apply() is run once at FREQ_SQ so the system works out its thresholds and
 * the filter; the chip's squelch result (REG_0C bit 1) then decides, and the app only mutes the chip's audio (REG_47). FREQ_SQ
 * is 130 MHz and not the middle of the band: under 130 the system (as stock) has one level for 1 to 9, and the setting would
 * do nothing.
 *
 * Strong signals: the chip's AM demodulator distorts above about -89 dBm, and RADIO_ProbeListen does not look after that. So
 * the gain is set here every tick, as AM FIX does in the system (src/radio/radio.c); the registers go back in leave().
 *
 * Keys, lists: UP / DOWN, 2-9 the first one with that key's letter, again its next letter, * a page on, MENU open, EXIT back.
 * Keys, frequencies: UP / DOWN the one above or below, or which way the scan goes (and on from a signal it holds), * scan, stop,
 * or on from a signal, = held 1 s the monitor, MENU skip, MENU held all, EXIT back to the airports. PTT leaves and transmits on
 * the selected side as ever: the radio has no transmit path in this band.
 *
 * LAMP, on every screen: once the flashlight, twice a QR code of the manual (any key goes back; the scan goes on meanwhile),
 * held the radio's help. See lamp_tick().
 *
 * Kept in the app's own storage: the airport opened last, and the marks of the last KEEP airports that were changed. */
#include "app/userapp.h"
#include "driver/bk4819.h"
#include "airports.h"

#define APP_VERSION "1.0"
#define APP_NEEDS   "SYS_Feature"

#define FREQ_SQ      13000000u           /* where the system works out its squelch thresholds */
#define SQ_SETTLE_MS 40u                 /* after tuning: the chip's answer is not believed yet */
#define SQ_WAIT_MS   100u                /* the scan: strong enough, but the squelch is not open yet: up to this long */
#define SQ_HANG_MS   100u                /* closed this long before the audio is muted */
#define EQ_HOLD_MS   1000u               /* = down this long: monitor */
#define SCAN_STAY_MS 3000u               /* after a signal: the answer comes on the same frequency */
#define SCAN_MISS_MS 250u                /* the squelch opened for the scan and not again: a click, go on */
#define ALL_HOLD_MS  1000u               /* MENU down this long: all of them */
#define NOTE_MS      1500u               /* what MENU did, on the screen */
#define SAVE_IDLE_MS 5000u               /* the system takes one save in 5 s, so not at each change */
#define KEEP         31u                 /* airports with marks of their own */
#define KEEP_KEY     0x31505041u         /* "APP1": the record's layout */

#define LIST_ROWS    10u                 /* of the countries and airports */
#define LIST_Y       14u
#define FREQ_ROWS    6u                  /* of the frequencies */
#define FREQ_Y       63u
#define ROW_H        10u
#define FREQ_H       9u

_Static_assert(FREQS_MAX <= 32, "a bit for each in the marks");

enum { V_COUNTRY, V_AIRPORT, V_FREQ };

typedef struct {
	uint16_t code, sum;                  /* the airport, and its list's checksum: a new table may have another order */
	uint32_t in;                         /* a bit for each frequency: the scan takes it */
} Mark_t;
typedef struct {
	uint16_t last, n;                    /* the airport opened last; how many marks */
	Mark_t   m[KEEP];                    /* the newest first */
} Kept_t;
_Static_assert(sizeof(Kept_t) <= APPDATA_MAX, "what a system of 1.0.22 stores");

static Kept_t   s_kept;
static uint8_t  s_view, s_country, s_airport, s_n;   /* s_n: the airport's frequencies */
static uint8_t  s_top, s_ch;             /* the first row shown; the frequency it is on */
static const uint8_t *s_a;               /* the airport's record in AIRPORTS */
static uint32_t s_in;                    /* the scan takes these */

static uint16_t s_level, s_ms;
static uint8_t  s_sq;                    /* the radio's squelch level the chip is set to */
static uint16_t s_thr, s_bw, s_af;       /* REG_78 and REG_43 as the system set them, REG_47 with the audio on */
static uint16_t s_r13, s_r73, s_r7e;     /* as they were, for leave() */
static uint8_t  s_gain, s_gain_hold;
static uint16_t s_gain_was;
static uint32_t s_tuned, s_heard, s_eq_at;   /* gAppsUptimeMs: when tuned, when a signal was last there, when = went down */
static bool     s_open, s_eq, s_mon;     /* audio on; = is down; held long enough, monitoring */
static bool     s_scan, s_hop, s_got;    /* scanning; between frequencies, silent; a signal was heard on this one */
static bool     s_up;                    /* the scan goes up the list */
static const LightFeature_t *s_light;
static const InputFeature_t *s_input;
static const StorageFeature_t *s_store;
static bool     s_menu, s_dirty;         /* MENU is down; not written yet */
static uint8_t  s_menu_ch;               /* the frequency it was on when MENU went down; 0xFF: between two */
static uint32_t s_menu_at, s_dirty_at, s_note_at;
static char     s_note[14];

#define LAMP_TWICE_MS 350u               /* LAMP again this soon: twice */
#define LAMP_HOLD_MS  480u               /* down this long: the radio's again, which opens its help at 500 */
static bool     s_qr;                    /* the QR code is on the screen */
static bool     s_lamp_ours, s_lamp_down, s_lamp_tap, s_lamp_again, s_lamp_on;   /* claimed; down; tapped once; the second; lit */
static uint32_t s_lamp_at;               /* when it went down, or up */

/* ------------------------------------------------------------------------------------------------ the table */
static const uint8_t *freqs_of(const uint8_t *a)     /* after the city and its 0 */
{
	for (a += 4; *a++; )
		;
	return a;
}

static const uint8_t *airport(unsigned country, unsigned i)
{
	const uint8_t *a = AIRPORTS + COUNTRY[country].at;

	while (i--)
		a = freqs_of(a) + 3u * a[3];
	return a;
}

static uint16_t code_of(const uint8_t *a) { return (uint16_t)(((a[0] - 'A') * 26 + a[1] - 'A') * 26 + a[2] - 'A' + 1); }

static uint32_t entry(unsigned i)
{
	const uint8_t *f = freqs_of(s_a) + 3u * i;

	return (uint32_t)f[0] << 16 | (uint32_t)f[1] << 8 | f[2];
}
static unsigned khz(unsigned i)     { return 108000u + (entry(i) >> 11) * 5u; }
static unsigned service(unsigned i) { return entry(i) >> 6 & 31u; }

/* A channel's name to its carrier, in 10 Hz. In each 25 kHz: 00 is the old 25 kHz channel, 05, 10 and 15 are the three of
 * 8.33 kHz, at 0, 8.333 and 16.667 kHz. */
static uint32_t carrier(unsigned k)
{
	unsigned part = k % 25u;

	return (k - part) * 100u + (part == 10u ? 833u : part == 15u ? 1667u : 0u);
}

/* three letters for which one of several, or "" */
static void put_mark(char *o, unsigned i)
{
	unsigned m = entry(i) & 63u;

	*o = 0;
	if (m > 18u)
		Put(o, MARK[m - 19u]);
	else if (m) {
		o[0] = 'R';
		o[1] = (char)('0' + m / 10u);
		o[2] = (char)('0' + m % 10u);
		o[3] = 0;
	}
}

static void put_mhz(char *o, unsigned k) /* 121.935 */
{
	for (unsigned d = 100000u; d; d /= 10u) {
		*o++ = (char)('0' + k / d % 10u);
		if (d == 1000u)
			*o++ = '.';
	}
	*o = 0;
}

/* ------------------------------------------------------------------------------------------------ the marks */
static uint16_t sum(void)
{
	const uint8_t *f = freqs_of(s_a);
	uint16_t s = s_n;

	for (unsigned i = 0; i < 3u * s_n; i++)
		s = (uint16_t)((s << 5 | s >> 11) ^ f[i]);
	return s;
}

static uint32_t all(void) { return s_n >= 32u ? 0xFFFFFFFFu : (1ul << s_n) - 1u; }

/* with nothing marked: all but what never stops talking */
static uint32_t usual(void)
{
	uint32_t in = 0;

	for (unsigned i = 0; i < s_n; i++)
		if (service(i) >= BROADCAST)
			in |= 1ul << i;
	return in ? in : all();
}

static bool skipped(unsigned i) { return !(s_in >> i & 1u); }

static void changed(void)
{
	s_dirty = true;
	s_dirty_at = gAppsUptimeMs;
}

static void marks_load(void)
{
	uint16_t c = code_of(s_a), x = sum();

	s_in = usual();
	for (unsigned i = 0; i < s_kept.n; i++)
		if (s_kept.m[i].code == c && s_kept.m[i].sum == x)
			s_in = s_kept.m[i].in & all();
}

/* this airport's marks to the front, or out when they are the usual ones; the oldest falls off the end */
static void marks_keep(void)
{
	Mark_t m = { code_of(s_a), sum(), s_in };
	unsigned n = 0;

	for (unsigned i = 0; i < s_kept.n; i++)
		if (s_kept.m[i].code != m.code)
			s_kept.m[n++] = s_kept.m[i];
	if (s_in != usual()) {
		if (n == KEEP)
			n--;
		for (unsigned i = n; i; i--)
			s_kept.m[i] = s_kept.m[i - 1u];
		s_kept.m[0] = m;
		n++;
	}
	s_kept.n = (uint16_t)n;
	changed();
}

static void save(void)
{
	uint32_t len = 4u + s_kept.n * sizeof(Mark_t);

	s_dirty = s_store && s_store->save(KEEP_KEY, &s_kept, len) != len;
	s_dirty_at = gAppsUptimeMs;          /* refused: again after the same wait */
}

static void note(const char *text)
{
	Put(s_note, text);
	s_note_at = gAppsUptimeMs;
}

/* ------------------------------------------------------------------------------------------------ the receiver */
/* REG_13, and the dB against 0x03BE, the usual gain: some of the steps of the system's table */
static const struct { uint16_t reg; int8_t db; } GAIN[] = {
	{ 0x03BE, 0 }, { 0x037E, -5 }, { 0x02FF, -12 }, { 0x02BF, -16 }, { 0x00FF, -21 }, { 0x00BF, -25 }, { 0x007F, -30 },
	{ 0x005F, -35 }, { 0x003F, -40 }, { 0x001F, -45 }, { 0x001D, -51 }, { 0x000D, -57 }, { 0x000B, -66 },
};
#define GAIN_N (sizeof GAIN / sizeof GAIN[0])

static uint16_t rssi(void) { return BK4819_ReadRegister(0x67) & 0x01FFu; }

/* the squelch, the filter and the gain, after each tuning: the system sets its own there */
static void chip(void)
{
	BK4819_WriteRegister(0x43, s_bw);
	BK4819_WriteRegister(0x78, s_thr);
	s_gain = s_gain_hold = 0;
	s_gain_was = 0;
	BK4819_WriteRegister(0x13, GAIN[0].reg);
}

/* The level, as if the gain were the usual one; the gain down where the demodulator would distort. It is never put so low that the
 * chip's squelch, which sees the level after it, would close. */
static void gain_tick(void)
{
	int now = rssi(), most = (160 - 89) * 2, open = (s_thr >> 8) + 8, d;
	unsigned g = s_gain;

	if (most < open)
		most = open;
	d = (now + (s_gain_was ? s_gain_was : now)) / 2 - most;          /* half dBs too much */
	s_gain_was = (uint16_t)now;
	s_level = (uint16_t)(now - 2 * GAIN[g].db);
	if (d > 0) {                         /* far too much: nearly there at once; a little: one step */
		while (++g < GAIN_N - 1u && d >= 20 && GAIN[g].db > GAIN[s_gain].db - d / 2 + 8)
			;
		if (g >= GAIN_N)
			g = GAIN_N - 1u;
		s_gain_hold = 30;
	} else if (!g || d / 2 + GAIN[g - 1u].db - GAIN[g].db > -3)
		s_gain_hold = 30;                /* one up would be too much again */
	else if (s_gain_hold)
		s_gain_hold--;
	else
		g--;
	if (g != s_gain) {
		BK4819_WriteRegister(0x13, GAIN[g].reg);
		s_gain = (uint8_t)g;
		s_gain_was = 0;
	}
}

/* the audio and the green LED where s_open says */
static void apply(void)
{
	BK4819_WriteRegister(0x47, s_open ? s_af : (uint16_t)(s_af & ~0x0F00u));   /* bits 8-11: the source, 0 = mute */
	if (s_light)
		s_light->led(false, s_open);
}

/* on a frequency, to hear it */
static void tune(unsigned ch)
{
	uint8_t mod = gVfo.mod;

	s_ch = (uint8_t)ch;
	s_hop = s_got = false;
	gVfo.mod = MOD_AM;                   /* whatever the selected side is on */
	RADIO_ProbeListen(carrier(khz(s_ch)));
	gVfo.mod = mod;
	s_af = BK4819_ReadRegister(0x47);
	s_tuned = s_heard = gAppsUptimeMs;
	s_open = !s_sq || s_mon;             /* muted until the chip says there is a signal */
	apply();
	chip();
	s_level = RADIO_ProbeLevel();
}

/* the scan's next one that is not skipped, round the ends; 0xFF: they all are */
static unsigned scan_next(void)
{
	unsigned c = s_ch;

	for (unsigned n = s_n; n; n--) {
		c = s_up ? (c ? c - 1u : s_n - 1u) : (c + 1u < s_n ? c + 1u : 0u);
		if (!skipped(c))
			return c;
	}
	return 0xFF;
}

/* on to it, with the audio path off (RADIO_ProbeRssi); scan_tick looks at the squelch when it has settled */
static void hop(void)
{
	unsigned c = scan_next();

	if (c == 0xFF) {                     /* nothing to scan: stay here, heard */
		s_scan = false;
		if (s_hop)
			tune(s_ch);
		note("ALL SKIPPED");
		return;
	}
	s_ch = (uint8_t)c;
	if (s_open && s_light)
		s_light->led(false, false);      /* * pressed on a signal */
	s_hop = true;
	s_got = s_open = false;
	BK4819_WriteRegister(0x13, GAIN[0].reg);
	s_level = RADIO_ProbeRssi(carrier(khz(s_ch)), 1000);
	chip();
	s_tuned = gAppsUptimeMs;
}

/* The receiver, and the system's thresholds and AM filter: gVfo is borrowed for one RADIO_Apply() and put back. That comes
 * before ProbeBegin, which sets the chip to FM again whatever the side is on; so what AM needs of it is set here after that. */
static void begin(void)
{
	uint32_t f = gVfo.freq;
	uint8_t mod = gVfo.mod;

	RADIO_ProbeEnd();
	gVfo.freq = FREQ_SQ;
	gVfo.mod = MOD_AM;
	RADIO_Apply();
	gVfo.freq = f;
	gVfo.mod = mod;
	s_thr = BK4819_ReadRegister(0x78);
	s_bw = BK4819_ReadRegister(0x43);
	s_sq = gVfo.squelch;
	RADIO_ProbeBegin();
	s_r13 = BK4819_ReadRegister(0x13);
	s_r73 = BK4819_ReadRegister(0x73);
	s_r7e = BK4819_ReadRegister(0x7E);
	BK4819_WriteRegister(0x73, (uint16_t)(s_r73 | 0x10u));                     /* no AFC */
	BK4819_WriteRegister(0x7E, (uint16_t)((s_r7e & 0x0FFFu) | 0xB000u));       /* the gain is REG_13's, set by gain_tick */
	BK4819_WriteRegister(0x13, GAIN[0].reg);
}

/* as ProbeBegin left the chip: the system only writes these when its own mode changes */
static void end(void)
{
	BK4819_WriteRegister(0x7E, s_r7e);
	BK4819_WriteRegister(0x13, s_r13);
	BK4819_WriteRegister(0x73, s_r73);
}

static void squelch_tick(void)
{
	uint32_t now = gAppsUptimeMs;

	if (s_eq) {
		s_eq = (s_input->down() & INPUT_BIT(KEY_EQUALS)) != 0;
		if (s_eq)
			s_mon = now - s_eq_at >= EQ_HOLD_MS;
		else if (s_mon)
			s_mon = s_open = false;      /* the squelch decides again, at once */
	}
	if (!s_sq || s_mon)
		s_open = true;
	else if (now - s_tuned >= SQ_SETTLE_MS) {
		if (BK4819_ReadRegister(0x0C) & 0x0002u) {
			s_open = s_got = true;
			s_heard = now;
		} else if (now - s_heard >= SQ_HANG_MS)
			s_open = false;
	}
}

static void scan_tick(void)
{
	uint32_t now = gAppsUptimeMs;

	if (!s_hop) {                        /* on a signal, or it just went */
		if (now - s_heard >= (s_got ? SCAN_STAY_MS : SCAN_MISS_MS))
			hop();
	} else if (now - s_tuned >= SQ_SETTLE_MS) {
		if (BK4819_ReadRegister(0x0C) & 0x0002u)
			tune(s_ch);
		else if (now - s_tuned >= SQ_WAIT_MS || rssi() < s_thr >> 8)
			hop();                       /* REG_78's high byte is the level that opens, in half dB as rssi() */
	}
}

/* no more scanning: on this frequency, heard */
static void stay(void)
{
	bool was = s_hop;

	s_scan = false;
	if (was)
		tune(s_ch);
}

static void scan(void)
{
	if (!s_sq)                           /* always open: it would stop at the first one */
		return;
	s_scan = true;
	hop();
}

/* ------------------------------------------------------------------------------------------------ skipping */
/* MENU tapped on frequency c */
static void skip_one(unsigned c)
{
	if (c == 0xFF) {                     /* ten and more a second: nobody can mean one of them */
		note("STOP FIRST");
		return;
	}
	s_in ^= 1ul << c;
	note(skipped(c) ? "SKIPPED" : "IN SCAN");
	marks_keep();
	if (s_scan && !s_hop && c == s_ch && skipped(c))
		hop();                           /* that signal is not wanted: on */
}

/* MENU held: no marks if there are any, else all */
static void skip_all(void)
{
	bool any = s_in != all();

	s_in = any ? all() : 0;
	if (!any)
		stay();
	note(any ? "SKIP NONE" : "SKIP ALL");
	marks_keep();
}

/* ------------------------------------------------------------------------------------------------ the screens */
static unsigned rows(void)  { return s_view == V_COUNTRY ? COUNTRIES : COUNTRY[s_country].n; }
static uint8_t *cursor(void) { return s_view == V_COUNTRY ? &s_country : &s_airport; }

static void put_city(char *b, const uint8_t *a)      /* "PHX PHOENIX" */
{
	b[0] = (char)a[0];
	b[1] = (char)a[1];
	b[2] = (char)a[2];
	b[3] = ' ';
	Put(b + 4, (const char *)a + 4);
}

static void list_row(unsigned i)
{
	char b[22];
	uint8_t y = (uint8_t)(LIST_Y + ROW_H * (i - s_top));
	bool on = i == *cursor();
	uint16_t bg = on ? COLOR_BAR : COLOR_BG;

	b[0] = 0;
	if (i < rows()) {
		if (s_view == V_COUNTRY)
			Put(b, COUNTRY[i].name);
		else
			put_city(b, airport(s_country, i));
	}
	ST7735S_FillRect(0, (uint8_t)(y - 1u), 128, 1, bg);
	ST7735S_FillRect(0, y, 2, ROW_H - 1u, bg);
	ST7735S_FillRect(2, (uint8_t)(y + 7u), 126, ROW_H - 8u, bg);
	UI_PrintPadded(b, 2, y, on ? COLOR_ACCENT : COLOR_TEXT, bg, 21);
	if (s_view == V_COUNTRY && i < rows()) {             /* how many airports, at the right */
		unsigned n = COUNTRY[i].n;

		APPS_PutInt(b, (int)n);
		UI_PrintString(b, n > 9u ? 114 : 120, y, COLOR_DIM, bg, 1);
	}
}

static void list_place(void)
{
	char b[10], *o = PutInt(Put(PutInt(b, *cursor() + 1), "/"), (int)rows());
	const char *t = s_view == V_COUNTRY ? "AIRPORT" : COUNTRY[s_country].name;
	int n = 0;

	while (t[n])
		n++;
	if (o - b + n <= 14)   /* a part of it would be a wrong number */
		UI_TitleRight(b, COLOR_DIM);
}

/* the rows, scrolled to the one it is on */
static void list_draw(bool full)
{
	unsigned at = *cursor(), n = rows(), top = s_top, most = n > LIST_ROWS ? n - LIST_ROWS : 0u;

	if (full) {
		top = at > LIST_ROWS / 2u ? at - LIST_ROWS / 2u : 0u;
		Clear(s_view == V_COUNTRY ? "AIRPORT" : COUNTRY[s_country].name, "");
		UI_PrintString("MENU OPEN  2-9 LETTER", 2, 118, COLOR_DIM, COLOR_BG, 1);
	} else if (at < top)
		top = at;
	else if (at >= top + LIST_ROWS)
		top = at - LIST_ROWS + 1u;
	s_top = (uint8_t)(top > most ? most : top);
	for (unsigned i = 0; i < LIST_ROWS; i++)
		list_row(s_top + i);
	list_place();
}

static void list_move(unsigned to)
{
	uint8_t was = *cursor();

	*cursor() = (uint8_t)to;
	if (to < s_top || to >= s_top + LIST_ROWS)
		list_draw(false);
	else if (to != was) {
		list_row(was);
		list_row(to);
		list_place();
	}
}

/* the first one that starts with this key's first letter; again: its next letter, and round (8: T, U, V, T) */
static void list_letter(int d)
{
	static const char FIRST[] = "ADGJMPTW[";             /* of the keys 2 to 9, and one past Z */
	const uint8_t *a = s_view == V_AIRPORT ? airport(s_country, 0) : 0;
	unsigned n = rows(), low = 0xFF, next = 0xFF;
	char from = FIRST[d - 2], to = FIRST[d - 1], on = a ? (char)airport(s_country, s_airport)[0] : COUNTRY[s_country].name[0];

	for (unsigned i = 0; i < n; i++) {
		char c = a ? (char)a[0] : COUNTRY[i].name[0];

		if (c >= from && c < to) {
			if (low == 0xFF)
				low = i;
			if (c > on && on >= from && next == 0xFF)
				next = i;
		}
		if (a)
			a = freqs_of(a) + 3u * a[3];
	}
	if (next == 0xFF)
		next = low;
	if (next != 0xFF)
		list_move(next);
}

static void freq_row(unsigned i)
{
	char b[10];
	uint8_t y = (uint8_t)(FREQ_Y + FREQ_H * (i - s_top));
	bool on = i == s_ch, out;
	uint16_t bg = on ? COLOR_BAR : COLOR_BG, c;

	ST7735S_FillRect(0, (uint8_t)(y - 1u), 128, 1, bg);
	if (i >= s_n) {
		ST7735S_FillRect(0, y, 128, FREQ_H - 1u, bg);
		return;
	}
	out = skipped(i);
	c = out ? COLOR_DIM : on ? COLOR_ACCENT : COLOR_TEXT;
	ST7735S_FillRect(0, y, 2, FREQ_H - 1u, bg);          /* the box: full, the scan takes it; empty, it does not */
	ST7735S_FillRect(2, y, 5, 1, bg);
	ST7735S_FillRect(2, (uint8_t)(y + 1u), 5, 5, out ? COLOR_DIM : COLOR_RX);
	if (out)
		ST7735S_FillRect(3, (uint8_t)(y + 2u), 3, 3, bg);
	ST7735S_FillRect(2, (uint8_t)(y + 6u), 5, 1, bg);
	ST7735S_FillRect(7, y, 2, 7, bg);
	put_mhz(b, khz(i));
	UI_PrintPadded(b, 9, y, c, bg, 7);
	ST7735S_FillRect(51, y, 3, 7, bg);
	UI_PrintPadded(SERVICE[service(i)], 54, y, c, bg, 9);
	put_mark(b, i);
	UI_PrintPadded(b, 108, y, c, bg, 3);
	ST7735S_FillRect(126, y, 2, 7, bg);
	ST7735S_FillRect(0, (uint8_t)(y + 7u), 128, 1, bg);
}

static uint8_t s_row;                    /* the one drawn as the one it is on */

static void freq_rows(bool full)
{
	unsigned top = s_top, most = s_n > FREQ_ROWS ? s_n - FREQ_ROWS : 0u;

	if (s_ch < top)
		top = s_ch;
	else if (s_ch >= top + FREQ_ROWS)
		top = s_ch - FREQ_ROWS + 1u;
	if (top > most)
		top = most;
	if (full || top != s_top) {
		s_top = (uint8_t)top;
		for (unsigned i = 0; i < FREQ_ROWS; i++)
			freq_row(top + i);
	} else if (s_row != s_ch) {
		freq_row(s_row);
		freq_row(s_ch);
	}
	s_row = s_ch;
}

/* the name and the frequency, large, and its row: all that changes from one of the scan to the next */
static void draw_ch(bool full)
{
	char b[12], *o = Put(b, SERVICE[service(s_ch)]);
	uint16_t c = skipped(s_ch) ? COLOR_DIM : COLOR_ACCENT;

	while (o < b + 9)
		*o++ = ' ';
	*o = 0;
	UI_PrintString(b, 2, 14, c, COLOR_BG, 2);
	put_mark(b, s_ch);
	UI_PrintPadded(b, 110, 21, c, COLOR_BG, 3);
	put_mhz(b, khz(s_ch));
	UI_PrintString(b, 2, 31, COLOR_TEXT, COLOR_BG, 2);
	freq_rows(full);
}

/* what MENU just did, or it is skipped, or the scan */
static void draw_state(void)
{
	const char *t = "";
	uint16_t c = COLOR_RX;

	if (s_note[0]) {
		t = s_note;
		c = COLOR_WARN;
	} else if (!s_scan && skipped(s_ch)) {
		t = "SKIPPED";
		c = COLOR_WARN;
	} else if (!s_sq) {
		t = "SQ0 NO SCAN";
		c = COLOR_DIM;
	} else if (s_scan && !s_hop)
		t = "SCAN HOLDS";
	else if (s_scan) {
		t = s_up ? "SCAN UP" : "SCAN DOWN";
		c = COLOR_ACCENT;
	}
	UI_PrintPadded("= MONITOR", 2, 53, s_mon ? COLOR_RX : COLOR_DIM, COLOR_BG, 10);
	UI_PrintPadded(t, 62, 53, c, COLOR_BG, 11);
}

static void freq_draw(bool full)
{
	char b[24];
	int bars;

	if (full) {
		put_city(b, s_a);
		Clear(b, "");
		UI_PrintString("* SCAN  MENU SKIP/ALL", 2, 119, COLOR_DIM, COLOR_BG, 1);
	}
	draw_ch(full);
	Put(APPS_PutInt(b, (int)s_level / 2 - 160), "DBM");
	UI_PrintPadded(b, 86, 31, COLOR_DIM, COLOR_BG, 7);
	APPS_PutInt(Put(b, "SQ "), s_sq);
	UI_PrintPadded(b, 86, 39, COLOR_DIM, COLOR_BG, 7);
	bars = ((int)s_level / 2 - 160 + 130) * 124 / 90;
	bars = bars < 0 ? 0 : bars > 124 ? 124 : bars;
	if (bars)
		ST7735S_FillRect(2, 48, (uint8_t)bars, 3, s_open ? COLOR_RX : COLOR_DIM);
	if (bars < 124)
		ST7735S_FillRect((uint8_t)(2 + bars), 48, (uint8_t)(124 - bars), 3, COLOR_FAINT);
	draw_state();
}

/* ------------------------------------------------------------------------------------------------ the manual */
/* https://github.com/MegaTheLEGEND/UV-5R-Mini-Apps/blob/main/airport/README.md
 * as a QR code: version 4, 33 x 33, error correction L, the left module in a byte's high bit. Made with Python's segno:
 * segno.make(url, error='l', boost_error=False) */
#define QR_N  33u
#define QR_PX 3u
static const uint8_t QR[QR_N][5] = {
	{ 0xFE, 0xE6, 0x2F, 0x3F, 0x80 },
	{ 0x82, 0xA8, 0xAA, 0x20, 0x80 },
	{ 0xBA, 0x74, 0x5D, 0x2E, 0x80 },
	{ 0xBA, 0x17, 0x33, 0x2E, 0x80 },
	{ 0xBA, 0xE2, 0xE7, 0x2E, 0x80 },
	{ 0x82, 0x80, 0x06, 0xA0, 0x80 },
	{ 0xFE, 0xAA, 0xAA, 0xBF, 0x80 },
	{ 0x00, 0x9B, 0xBA, 0x80, 0x00 },
	{ 0xE6, 0xE8, 0x8D, 0xF9, 0x80 },
	{ 0x65, 0x53, 0xB9, 0xB1, 0x80 },
	{ 0x46, 0x93, 0x75, 0xF0, 0x80 },
	{ 0xA8, 0x48, 0x02, 0x78, 0x00 },
	{ 0xC7, 0x58, 0x8C, 0xB1, 0x80 },
	{ 0xE4, 0x8B, 0xBD, 0xA3, 0x80 },
	{ 0xD6, 0x57, 0x71, 0x94, 0x80 },
	{ 0x9C, 0x28, 0x08, 0xE0, 0x00 },
	{ 0xF3, 0xC9, 0x8D, 0x34, 0x80 },
	{ 0xC9, 0x8D, 0xA8, 0xB7, 0x80 },
	{ 0x16, 0x79, 0x35, 0x08, 0x80 },
	{ 0x64, 0xAA, 0xA8, 0x50, 0x00 },
	{ 0x77, 0x58, 0xAB, 0xE4, 0x80 },
	{ 0x29, 0xAB, 0xD5, 0xB7, 0x80 },
	{ 0xD2, 0xF3, 0x19, 0x18, 0x80 },
	{ 0x11, 0x41, 0xB3, 0xEC, 0x00 },
	{ 0xE6, 0x58, 0x95, 0xFD, 0x00 },
	{ 0x00, 0x8B, 0x0A, 0x8C, 0x80 },
	{ 0xFE, 0x55, 0xB4, 0xA8, 0x80 },
	{ 0x82, 0xC9, 0x0B, 0x8C, 0x00 },
	{ 0xBA, 0x7B, 0x95, 0xFC, 0x00 },
	{ 0xBA, 0x2D, 0xD3, 0x4A, 0x00 },
	{ 0xBA, 0xB9, 0x50, 0xEA, 0x80 },
	{ 0x82, 0xF3, 0x88, 0xE4, 0x00 },
	{ 0xFE, 0xF4, 0x8A, 0xA8, 0x80 },
};

static void qr_draw(void)
{
	const uint16_t white = RGB565(255, 255, 255), black = RGB565(0, 0, 0);   /* not the theme's: a phone has to read it */
	const uint8_t x0 = (LCD_WIDTH - QR_N * QR_PX) / 2u, y0 = 20;

	Clear("ABOUT", "EXIT");
	ST7735S_FillRect(0, 11, LCD_WIDTH, LCD_HEIGHT - 11, white);
	for (unsigned y = 0; y < QR_N; y++)
		for (unsigned x = 0, n; x < QR_N; x += n) {          /* a run of black at a time */
			for (n = 0; x + n < QR_N && (QR[y][(x + n) / 8u] >> (7u - (x + n) % 8u) & 1u); n++)
				;
			if (n)
				ST7735S_FillRect((uint8_t)(x0 + x * QR_PX), (uint8_t)(y0 + y * QR_PX), (uint8_t)(n * QR_PX), QR_PX, black);
			else
				n = 1;
		}
}

static void qr_show(bool on)
{
	s_qr = on;
	if (on)
		qr_draw();
	else if (s_view == V_FREQ)
		freq_draw(true);
	else
		list_draw(true);
}

/* LAMP never comes to key(): the radio keeps it, and each tap there is a step of off, on and strobe, so two would leave it
 * flashing. So it is claimed, and the flashlight is switched here, once it is sure that no second tap comes. Held, it is let go
 * of just before the radio would take it as held. */
static void lamp_tick(void)
{
	InputEdge_t e[8];
	unsigned n;

	if (!s_input)
		return;
	n = s_input->edges(e, 8);
	for (unsigned i = 0; i < n; i++) {
		if (e[i].contact != KEY_LAMP)
			continue;
		if (e[i].down) {
			s_lamp_again = s_lamp_tap && e[i].ms - s_lamp_at <= LAMP_TWICE_MS;
			s_lamp_down = s_lamp_ours;
			s_lamp_tap = false;
		} else if (s_lamp_down) {
			s_lamp_down = false;
			if (s_lamp_again)
				qr_show(!s_qr);
			else
				s_lamp_tap = true;
		}
		s_lamp_at = e[i].ms;
	}
	if (s_lamp_down && gAppsUptimeMs - s_lamp_at >= LAMP_HOLD_MS) {
		s_input->release(INPUT_BIT(KEY_LAMP));
		s_lamp_ours = s_lamp_down = false;
	}
	if (s_lamp_tap && gAppsUptimeMs - s_lamp_at > LAMP_TWICE_MS) {
		s_lamp_tap = false;
		s_lamp_on = !s_lamp_on;
		if (s_light)
			s_light->flashlight(s_lamp_on);
	}
	if (!s_lamp_ours && !(s_input->down() & INPUT_BIT(KEY_LAMP)))
		s_lamp_ours = s_input->claim(INPUT_BIT(KEY_LAMP));
}

/* ------------------------------------------------------------------------------------------------ an airport */
static void airport_open(void)
{
	s_a = airport(s_country, s_airport);
	s_n = s_a[3];
	s_view = V_FREQ;
	s_top = s_ch = 0;
	marks_load();
	if (s_kept.last != code_of(s_a)) {
		s_kept.last = code_of(s_a);
		changed();
	}
	s_eq = s_mon = s_scan = s_hop = s_up = s_menu = false;
	s_note[0] = 0;
	s_ms = 0;
	while (s_ch + 1u < s_n && skipped(s_ch))             /* not on the ATIS, which would hold it with squelch 0 */
		s_ch++;
	tune(s_ch);
	if (s_sq) {                          /* from the first one, and not the one after it */
		s_ch = s_ch ? (uint8_t)(s_ch - 1u) : (uint8_t)(s_n - 1u);
		scan();
	}
	freq_draw(true);
}

static void airport_close(void)
{
	s_scan = s_hop = s_open = s_mon = s_eq = s_menu = false;
	RADIO_ProbeListen(0);
	if (s_light)
		s_light->led(false, false);
	s_view = V_AIRPORT;
	list_draw(true);
}

/* a tap acts when MENU is let go, as it could still become the hold */
static void menu_tick(void)
{
	if (!s_menu)
		return;
	if (!(s_input->down() & INPUT_BIT(KEY_MENU))) {
		s_menu = false;
		skip_one(s_menu_ch);
	} else if (gAppsUptimeMs - s_menu_at >= ALL_HOLD_MS) {
		s_menu = false;
		skip_all();
	} else
		return;
	if (!s_qr)
		freq_rows(true);
}

/* the lists where the airport opened last is */
static void find_last(void)
{
	s_country = s_airport = 0;
	for (unsigned c = 0; s_kept.last && c < COUNTRIES; c++) {
		const uint8_t *a = airport(c, 0);

		for (unsigned i = 0; i < COUNTRY[c].n; i++) {
			if (code_of(a) == s_kept.last) {
				s_country = (uint8_t)c;
				s_airport = (uint8_t)i;
				return;
			}
			a = freqs_of(a) + 3u * a[3];
		}
	}
}

static void enter(void)
{
	s_light = (const LightFeature_t *)SYS_Feature(SYS_FEATURE_LIGHT, 1);
	s_input = (const InputFeature_t *)SYS_Feature(SYS_FEATURE_INPUT, INPUT_FEATURE_REV);
	s_store = (const StorageFeature_t *)SYS_Feature(SYS_FEATURE_STORE, 1);
	memset(&s_kept, 0, sizeof s_kept);
	if (s_store) {
		uint32_t len = s_store->load(KEEP_KEY, &s_kept, sizeof s_kept);

		if (len < 4u || s_kept.n > KEEP || len < 4u + s_kept.n * sizeof(Mark_t))
			memset(&s_kept, 0, sizeof s_kept);
	}
	s_dirty = s_scan = s_hop = s_open = s_mon = s_eq = s_menu = false;
	s_qr = s_lamp_ours = s_lamp_down = s_lamp_tap = s_lamp_on = false;
	s_view = V_COUNTRY;
	find_last();
	begin();
}

static void leave(void)
{
	if (s_dirty)
		save();
	RADIO_ProbeListen(0);
	end();
	RADIO_ProbeEnd();
}

static AppsResult_t list_key(KEY_Code_t k)
{
	unsigned n = rows(), at = *cursor();
	int d = KEY_Digit(k);

	if (k == KEY_ACT_EXIT) {
		if (s_view == V_COUNTRY)
			return APPS_EXIT;
		s_view = V_COUNTRY;
		list_draw(true);
	} else if (k == KEY_ACT_MENU) {
		if (s_view == V_AIRPORT)
			airport_open();
		else {
			uint8_t c = s_country;

			find_last();                 /* the last airport's country: on that airport; else on the first */
			if (s_country != c)
				s_airport = 0;
			s_country = c;
			s_view = V_AIRPORT;
			list_draw(true);
		}
	} else if (k == KEY_ACT_UP)
		list_move(at ? at - 1u : n - 1u);
	else if (k == KEY_ACT_DOWN)
		list_move(at + 1u < n ? at + 1u : 0u);
	else if (k == KEY_STAR)
		list_move(at + 1u >= n ? 0u : at + LIST_ROWS < n ? at + LIST_ROWS : n - 1u);
	else if (d >= 2)
		list_letter(d);
	return APPS_STAY;
}

static AppsResult_t key(KEY_Code_t k)
{
	if (s_qr) {
		qr_show(false);
		return APPS_STAY;
	}
	if (s_view != V_FREQ)
		return list_key(k);
	s_eq = s_mon = s_menu = false;       /* another key ends the monitor */
	s_note[0] = 0;
	if (k == KEY_ACT_EXIT) {
		airport_close();
		return APPS_STAY;
	}
	if (k == KEY_ACT_UP || k == KEY_ACT_DOWN) {
		if (!s_scan)
			tune(k == KEY_ACT_UP ? (s_ch ? s_ch - 1u : s_n - 1u) : (s_ch + 1u < s_n ? s_ch + 1u : 0u));
		else {
			s_up = k == KEY_ACT_UP;
			if (!s_hop)                  /* between two: the one it is on is looked at first, so none is left out */
				hop();
		}
	} else if (k == KEY_STAR) {
		if (s_scan && s_hop)
			stay();
		else
			scan();                      /* also on from a signal the scan is on */
	} else if (k == KEY_EQUALS && s_input) {   /* squelch_tick sees how long it is held */
		stay();
		s_eq = true;
		s_eq_at = gAppsUptimeMs;
	} else if (k == KEY_ACT_MENU) {
		s_menu_ch = s_hop ? 0xFF : s_ch; /* the scan may be gone from it when MENU is let go */
		s_menu_at = gAppsUptimeMs;
		s_menu = s_input != 0;           /* menu_tick sees how long it is held */
		if (!s_menu) {
			skip_one(s_menu_ch);
			freq_rows(true);
		}
	}
	freq_draw(false);
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	bool menu = s_menu, was = s_open, mon = s_mon, hopping = s_hop, noted = s_note[0] != 0, now;
	uint8_t ch = s_ch;

	lamp_tick();
	if (s_qr && full)
		qr_draw();
	if (s_dirty && !s_open && gAppsUptimeMs - s_dirty_at >= SAVE_IDLE_MS)
		save();                          /* erasing the sector takes a moment: not while somebody talks */
	if (gVfo.squelch != s_sq) {          /* changed while the app is open */
		end();
		begin();
		if (!s_sq)
			s_scan = false;
		if (s_view == V_FREQ)
			tune(s_ch);
	}
	if (s_view != V_FREQ) {
		if (full && !s_qr)
			list_draw(true);
		return APPS_STAY;
	}
	now = (s_ms = (uint16_t)(s_ms + APP_TICK_MS)) >= 250u;
	menu_tick();
	if (s_note[0] && gAppsUptimeMs - s_note_at >= NOTE_MS)
		s_note[0] = 0;
	if (!s_hop) {
		bool o = s_open;

		gain_tick();
		squelch_tick();
		if (o != s_open)
			apply();
	}
	if (s_scan)
		scan_tick();
	if (now)
		s_ms = 0;
	if (s_qr)
		return APPS_STAY;                /* it goes on being heard under the QR code */
	if (now || full || menu != s_menu || was != s_open || mon != s_mon || hopping != s_hop || noted != (s_note[0] != 0))
		freq_draw(full);
	else if (ch != s_ch)                 /* the scan went on: every one is shown, while the next one settles */
		draw_ch(false);
	return APPS_STAY;
}

/* _RX: a call on the selected side doesn't come over it. The scan needs that: the system's look at that side once a second
 * (RADIO_ProbePeek) would tune the chip away between two frequencies. */
USER_APP_RX("AIRPORT", enter, key, tick, leave,
	"MENU  OPEN\nUP/DN  NEXT, SCAN WAY\n2-9  NEXT LETTER\n*  PAGE / SCAN\nEXIT  BACK\nLAMP X2  ABOUT, QR\nON A FREQUENCY\nMENU  SKIP / UNSKIP\nHOLD MENU  ALL\nHOLD =  MONITOR\nATIS IS NOT SCANNED\nUNTIL UNSKIPPED");

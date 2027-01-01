/* ANALOG HOME: a home screen with an analog S-meter, five looks (A/B switches). */
#include "app/userapp.h"
#include "app/app.h"
#include "app/keys.h"
#include "app/appdata.h"
#include "app/menu.h"
#include "app/input.h"
#include "app/launch.h"
#include "radio/radio.h"
#include "ui/screen_apps.h"
#include "ui/screen_main.h"

#define APP_HOME 1                        /* can be the home screen */

#define METER_SAMPLE_MS 100u
#define METER_SAY_MS    2000u

/* Layout (the screen is 128 x 128) */
#define NAME_Y    16                      /* top corners beside the dial */
#define DIAL_X    64                      /* pivot of the needle */
#define DIAL_Y    75
#define NEEDLE0   5                       /* the needle runs from this radius ... */
#define NEEDLE1   38                      /* ... to this one */
#define MARK0     41                      /* peak mark sits inside the double-arc track */
#define MARK1     44
#define ARC_IN    40                      /* inner arc of the scale */
#define ARC_R     46                      /* outer arc of the scale */
#define LABEL_R   56
#define S9_STEP   38                      /* step (2 degrees each, 0 to 60) where S9 is */

#define R_DIAL_Y 70
#define R_NEEDLE0 7
#define R_NEEDLE1 43
#define TRACK_R 35
#define R_ARC_R 39
#define R_LABEL_R 50
#define R_DIAL_Y 70
#define R_NEEDLE0 7
#define R_NEEDLE1 43
#define TRACK_R 35
#define R_ARC_R 39
#define R_LABEL_R 50
#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define C_PAPER   RGB(240, 226, 184)
#define C_INK     RGB(32, 24, 8)
#define C_FAINT   RGB(128, 112, 80)
#define C_SHADOW  RGB(196, 181, 140)
#define C_RED     RGB(224, 48, 32)
#define C_PEAK    RGB(16, 96, 192)
#define C_SEGOFF  RGB(38, 40, 46)
#define SKINS 5
#define SAVE_KEY 0x4D4D5431u
#define BAR_SEGS  30                      /* dotted bar: 21 segments, 4 px each */
#define BAR_X     3
#define BAR_Y     84
#define BAR_H     11
#define VAL_X     91                      /* dBm now, and the peak under it */
#define VAL_Y     82

#define HY        s_hy
#define HH        s_hh
#define HN        122                     /* samples in it: ~12.2 s at 100 ms */
#define BOTTOM_Y  119
#define TXTN      23

#define C_LINE    COLOR_ACCENT            /* history line */
#define C_HOT     COLOR_WARN              /* history line over S9 */
#define C_FILL    0x0194                  /* tmavě modrá průsvitná výplň pod grafem */


#define FILL(x, y, w, h, c) ST7735S_FillRect((uint8_t)(x), (uint8_t)(y), (uint8_t)(w), (uint8_t)(h), (c))

static int16_t   s_dbm, s_peak;
static bool      s_open, s_tx;
static uint8_t   s_skin, s_hy, s_hh, s_cy, s_m0, s_led;
static char      s_left[8], s_right[16], s_bottom[22], s_sun[10];
static int16_t   s_hist[HN];
static uint16_t  s_hn, s_ms, s_say_ms;
static uint32_t  s_typed_v;
static uint8_t   s_typed;

/* screen state cache */
static int       s_nq;
static int       s_np = -1, s_pkd = -1;
static uint8_t   s_sg[BAR_SEGS];
static uint8_t   s_hl[HN], s_hhi[HN], s_hcc[HN];
static char      s_txt[9][TXTN + 1];
static uint16_t  s_txc[9], s_txbg[9];


/* sine and cosine of 0, 2, ... 60 degrees, times 256 */
static const uint16_t SIN8[31] = { 0, 9, 18, 27, 36, 44, 53, 62, 71, 79, 88, 96, 104, 112, 120, 128, 136, 143, 150, 158, 165, 171, 178, 184, 190, 196, 202, 207, 212, 217, 222 };
static const uint16_t COS8[31] = { 256, 256, 255, 255, 254, 252, 250, 248, 246, 243, 241, 237, 234, 230, 226, 222, 217, 212, 207, 202, 196, 190, 184, 178, 171, 165, 158, 150, 143, 136, 128 };

static int16_t dbm_now(void)
{
	uint16_t raw = RADIO_Rssi();
	return raw ? (int16_t)((int)(raw / 2u) - 160) : -160;
}

/* S-units from dBm: S9 = -93, 6 dB each below; "S9+10" above */
static void sunits(char *b, int16_t dbm)
{
	if (dbm >= -93) {
		int over = (dbm + 93) / 10 * 10;
		*b++ = 'S'; *b++ = '9';
		if (over > 0) {
			*b++ = '+';
			b = APPS_PutInt(b, over > 60 ? 60 : over);
		}
		*b = 0;
		return;
	}
	{
		int s = 9 - (-93 - dbm + 5) / 6;
		if (s < 0)
			s = 0;
		*b++ = 'S';
		*b++ = (char)('0' + s);
		*b = 0;
	}
}

static uint8_t hist_h(int16_t dbm)        /* -130..-40 dBm -> 0..HH-1 */
{
	int v = dbm < -130 ? -130 : dbm > -40 ? -40 : dbm;
	return (uint8_t)((v + 130) * (HH - 1) / 90);
}

static void copy(char *d, const char *s, unsigned n)
{
	while (n-- > 1 && *s)
		*d++ = *s++;
	*d = 0;
}

/* ---- the dial ---------------------------------------------------------------- */

static int pos(int dbm)
{
	if (dbm <= -141) {
		int p = 6 - (-141 - dbm) / 2;
		return p < 0 ? 0 : p;
	}
	if (dbm <= -93)
		return 6 + (dbm + 141) * 2 / 3;
	if (dbm >= -33)
		return 60;
	return S9_STEP + (dbm + 93) * 22 / 60;
}

static void pt(int step, int r, int *x, int *y)
{
	int k = step >= 30 ? step - 30 : 30 - step;
	int s = (int)(((unsigned)SIN8[k] * (unsigned)r + 128u) >> 8);
	int c = (int)(((unsigned)COS8[k] * (unsigned)r + 128u) >> 8);

	*x = DIAL_X + (step >= 30 ? s : -s);
	*y = s_cy - c;
}

static void band(int r0, int r1, int a, int b, uint16_t col)
{
	int ax, ay, bx, by;

	pt(a, 64, &ax, &ay);
	pt(b, 64, &bx, &by);
	ax -= DIAL_X; ay = s_cy - ay; bx -= DIAL_X; by = s_cy - by;
	for (int h = r0 / 2; h <= r1; h++)
		for (int x = -r1; x <= r1; x++) {
			int d = x * x + h * h;
			if (d >= r0 * r0 && d <= r1 * r1 && x * ay >= h * ax && x * by <= h * bx)
				FILL(DIAL_X + x, s_cy - h, 1, 1, col);
		}
}

static void radial(int step, int r0, int r1, uint16_t col)
{
	for (int r = r0; r <= r1; r++) {
		int x, y;
		pt(step, r, &x, &y);
		FILL(x, y, 1, 1, col);
	}
}

static void needle(int step, uint16_t col)
{
	radial(step, NEEDLE0, NEEDLE1, col);
	/* slightly thicker base for a realistic needle taper */
	for (int r = NEEDLE0; r <= NEEDLE0 + 12; r++) {
		int x, y;
		pt(step, r, &x, &y);
		FILL(x - 1, y, 2, 1, col);
	}
}

static void mark(int step, uint16_t col)
{
	for (int r = s_m0; r <= s_m0 + 3; r++) {
		int x, y;
		pt(step, r, &x, &y);
		FILL(x, y, 2, 1, col);
	}
}

static void label(int dbm, const char *t, uint16_t col)
{
	int x, y, n = 0;

	while (t[n])
		n++;
	pt(pos(dbm), LABEL_R, &x, &y);
	UI_PrintString(t, (uint8_t)(x - 3 * n), (uint8_t)(y - 4), col, COLOR_BG, 1);
}

static void draw_hub(void)
{
	/* mechanical pivot screw look */
	FILL(DIAL_X - 3, s_cy - 2, 7, 5, COLOR_DIM);
	FILL(DIAL_X - 2, s_cy - 3, 5, 7, COLOR_DIM);
	FILL(DIAL_X - 2, s_cy - 2, 5, 5, COLOR_TEXT);
	FILL(DIAL_X - 1, s_cy - 1, 3, 3, COLOR_ACCENT);
}

static void scale(void)
{
	/* double arc forming a track for the peak marker */
	for (int s = 0; s <= 60; s++) {
		int x, y;
		uint16_t col = s >= S9_STEP ? COLOR_WARN : COLOR_DIM;
		pt(s, ARC_R, &x, &y);
		FILL(x, y, 1, 1, col);
		if (s % 2 == 0 || s >= S9_STEP) {
			pt(s, ARC_IN, &x, &y);
			FILL(x, y, 1, 1, col);
		}
	}
	/* end caps of the double arc */
	radial(0, ARC_IN, ARC_R, COLOR_DIM);
	radial(60, ARC_IN, ARC_R, COLOR_WARN);

	/* S1 to S9 ticks */
	for (int k = 0; k <= 8; k++)
		radial(pos(-141 + 6 * k), ARC_R + 1, ARC_R + (k % 2 == 0 ? 5 : 3), COLOR_TEXT);
	/* +10 to +60 ticks */
	for (int j = 1; j <= 6; j++)
		radial(pos(-93 + 10 * j), ARC_R + 1, ARC_R + (j % 2 == 0 ? 5 : 3), COLOR_WARN);

	label(-141, "1", COLOR_TEXT);
	label(-129, "3", COLOR_TEXT);
	label(-117, "5", COLOR_TEXT);
	label(-105, "7", COLOR_TEXT);
	label(-93, "9", COLOR_TEXT);
	label(-73, "20", COLOR_WARN);
	label(-53, "40", COLOR_WARN);
	label(-33, "60", COLOR_WARN);
}

#define N_BG   RGB(8, 12, 24)
#define N_BOX  RGB(18, 30, 52)
#define N_EDGE RGB(78, 108, 160)
#define N_GREY RGB(120, 140, 172)

#define C_TIP     RGB(205, 38, 20)          /* peak pointer */

/* retro looks: everything from row 76 down is amber on dark brown */
#define AMBER     (s_skin == 1 || s_skin == 4)
#define AM_BG     RGB(42, 27, 8)
#define AM_HI     RGB(255, 176, 56)
#define AM_LINE   RGB(170, 115, 40)
#define AM_FILL   RGB(78, 50, 14)

static uint16_t tone(int y, uint16_t c)
{
	if (!AMBER || y < 76)
		return c;
	if (c == COLOR_BG)
		return AM_BG;
	if (c == COLOR_DIM)
		return AM_LINE;
	if (c == COLOR_TEXT || c == COLOR_INFO || c == COLOR_RX || c == COLOR_WARN)
		return AM_HI;
	return c;
}
#undef FILL
#define FILL(x, y, w, h, c) ST7735S_FillRect((uint8_t)(x), (uint8_t)(y), (uint8_t)(w), (uint8_t)(h), tone((y), (c)))

/* Flicker-free needle in very little RAM (apps have 1536 bytes): only the run of pixels of each row is kept. */
#define ROW0 24
#define NROW 48
typedef struct { uint8_t lo[NROW], hi[NROW]; } Needle;
static Needle s_old, s_new;
static uint8_t s_replay;    /* 0: paint all, 1: only where the needle left, 2: all but under the needle */

static const uint8_t hub_half[7] = { 2, 4, 5, 5, 6, 6, 6 };

/* colour of the needle or its shadow at x, y; 0 when there is neither */
static uint16_t ncol(const Needle *n, int x, int y)
{
	int i = y - ROW0, k = y - (R_DIAL_Y - 6);

	if (i < 1 || i >= NROW)
		return 0;
	if (k >= 0 && k < 7 && x >= DIAL_X - hub_half[k] && x <= DIAL_X + hub_half[k])
		return 0;
	if (x >= n->lo[i] && x <= n->hi[i])
		return C_INK;
	if (x >= n->lo[i - 1] + 3 && x <= n->hi[i - 1] + 2)
		return C_SHADOW;
	return 0;
}

/* one pixel of the static dial art */
static void px(int x, int y, uint16_t c)
{
	if (s_replay && ncol(&s_new, x, y))
		return;
	if (s_replay == 1 && !ncol(&s_old, x, y))
		return;
	FILL(x, y, 1, 1, c);
}

static void r_dot(int step, int r, int w, uint16_t col)
{
	int x, y;
	pt(step, r, &x, &y);
	for (int i = 0; i < w; i++)
		px(x + i, y, col);
}

static void r_radial(int step, int r0, int r1, uint16_t col)
{
	for (int r = r0; r <= r1; r++)
		r_dot(step, r, 1, col);
}

/* the needle as a straight line (Bresenham), 2 pixels wide */
static void r_needle(int step)
{
	int x0, y0, x1, y1;

	for (int i = 0; i < NROW; i++) {
		s_new.lo[i] = 255;
		s_new.hi[i] = 0;
	}
	pt(step, R_NEEDLE0, &x0, &y0);
	pt(step, R_NEEDLE1, &x1, &y1);

	int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x1 > x0 ? 1 : -1;
	int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y1 > y0 ? 1 : -1;
	int e = dx + dy;

	for (;;) {
		int i = y0 - ROW0;
		if (i >= 0 && i < NROW) {
			if (x0 < s_new.lo[i])
				s_new.lo[i] = (uint8_t)x0;
			if (x0 + 1 > s_new.hi[i])
				s_new.hi[i] = (uint8_t)(x0 + 1);
		}
		if (x0 == x1 && y0 == y1)
			break;
		int e2 = 2 * e;
		if (e2 >= dy) { e += dy; x0 += sx; }
		if (e2 <= dx) { e += dx; y0 += sy; }
	}
}

/* solid scale arc: black up to S9, red band above */
static void r_arc(void)
{
	for (int h = 18; h <= R_ARC_R + 4; h++)
		for (int dx = -38; dx <= 38; dx++) {
			int d = dx * dx + h * h;

			if (d < R_ARC_R * (R_ARC_R - 1) || dx * 128 > h * 222 || dx * 128 < -h * 222)
				continue;
			if (dx * 246 >= h * 71) {             /* right of S9 */
				if (d <= (R_ARC_R + 3) * (R_ARC_R + 4))
					px(DIAL_X + dx, R_DIAL_Y - h, C_RED);
			} else if (d <= R_ARC_R * (R_ARC_R + 1))
				px(DIAL_X + dx, R_DIAL_Y - h, C_INK);
		}
}

static void r_mark(int step, uint16_t col)
{
	for (int r = R_ARC_R - 8; r <= R_ARC_R - 1; r++)
		r_dot(step, r, 2, col);
}

static void r_label(int dbm, const char *t, uint16_t col)
{
	int x, y, n = 0;

	while (t[n])
		n++;
	pt(pos(dbm), R_LABEL_R, &x, &y);
	UI_PrintString(t, (uint8_t)(x - 3 * n), (uint8_t)(y - 4), col, C_PAPER, 1);
}

static void r_draw_hub(void)
{
	for (int k = 0; k < 7; k++)
		FILL(DIAL_X - hub_half[k], R_DIAL_Y - 6 + k, 2 * hub_half[k] + 1, 1, C_INK);
	FILL(DIAL_X - 1, R_DIAL_Y - 2, 3, 2, COLOR_DIM);
}

/* "S METER" from own glyphs, so single pixels can be restored under the needle */
static void caption(void)
{
	static const uint8_t g[7][7] = {
		{ 14, 17, 16, 14,  1, 17, 14 }, /* S */
		{  0,  0,  0,  0,  0,  0,  0 },
		{ 17, 27, 21, 21, 17, 17, 17 }, /* M */
		{ 31, 16, 16, 30, 16, 16, 31 }, /* E */
		{ 31,  4,  4,  4,  4,  4,  4 }, /* T */
		{ 31, 16, 16, 30, 16, 16, 31 }, /* E */
		{ 30, 17, 17, 30, 20, 18, 17 }, /* R */
	};

	for (int c = 0; c < 7; c++)
		for (int r = 0; r < 7; r++)
			for (int b = 0; b < 5; b++)
				if (g[c][r] & (16 >> b))
					px(43 + c * 6 + b, 45 + r, C_FAINT);
}

/* everything the needle or the peak mark can cross */
static void r_art(int pk)
{
	caption();
	for (int s = 0; s <= 60; s += 2)
		r_dot(s, TRACK_R, 1, C_FAINT);
	r_arc();
	for (int k = 0; k <= 8; k++)
		r_radial(pos(-141 + 6 * k), R_ARC_R + 1, R_ARC_R + (k % 2 == 0 ? 5 : 3), C_INK);
	for (int j = 1; j <= 6; j++)
		r_radial(pos(-93 + 10 * j), R_ARC_R + 1, R_ARC_R + (j % 2 == 0 ? 5 : 3), C_RED);
	r_mark(pk, C_TIP);
}

static void r_scale(void)
{
	FILL(3, 15, 122, 61, C_PAPER);
	FILL(2, 16, 124, 59, C_PAPER);
	r_label(-141, "1", C_INK);
	r_label(-129, "3", C_INK);
	r_label(-117, "5", C_INK);
	r_label(-105, "7", C_INK);
	r_label(-93, "9", C_INK);
	r_label(-73, "20", C_RED);
	r_label(-53, "40", C_RED);
	r_label(-33, "60", C_RED);
}

static void r_dial(bool full)
{
	int np = (s_nq + 8) >> 4;
	int pk = pos(s_peak);

	if (!full && np == s_np && pk == s_pkd)
		return;

	r_needle(np);
	if (full) {
		r_scale();
		s_replay = 0;
		r_art(pk);
		r_draw_hub();
	} else {
		/* paper where the needle left */
		for (int y = ROW0; y < ROW0 + NROW; y++)
			for (int x = 16; x < 112; x++)
				if (ncol(&s_old, x, y) && !ncol(&s_new, x, y))
					FILL(x, y, 1, 1, C_PAPER);
		if (pk != s_pkd) {
			s_replay = 2;
			r_mark(s_pkd, C_PAPER);
			r_art(pk);
		} else {
			s_replay = 1;
			r_art(pk);
		}
		s_replay = 0;
	}

	/* the new needle: only pixels that change */
	for (int y = ROW0; y < ROW0 + NROW; y++)
		for (int x = 16; x < 112; x++) {
			uint16_t c = ncol(&s_new, x, y);
			if (c && (full || c != ncol(&s_old, x, y)))
				FILL(x, y, 1, 1, c);
		}
	for (int i = 0; i < NROW; i++) {
		s_old.lo[i] = s_new.lo[i];
		s_old.hi[i] = s_new.hi[i];
	}
	s_np = np;
	s_pkd = pk;
}

/* look 4: the same dial with a solid coloured arc */
static void bold_scale(void)
{
	band(43, 46, 0, 22, COLOR_ACCENT);
	band(43, 46, 22, S9_STEP, COLOR_RX);
	band(43, 46, S9_STEP, 60, COLOR_WARN);
	for (int i = 0; i <= 60; i += 2) {
		int x, y;
		radial(i, 47, 47, COLOR_DIM);
		pt(i, 40, &x, &y);
		FILL(x, y, 1, 1, COLOR_DIM);
	}
	for (int k = 0; k <= 8; k++)
		radial(pos(-141 + 6 * k), 47, 50, COLOR_TEXT);
	label(-141, "1", COLOR_TEXT);
	label(-129, "3", COLOR_TEXT);
	label(-105, "7", COLOR_TEXT);
	label(-117, "5", COLOR_TEXT);
	label(-93, "9", COLOR_TEXT);
	label(-73, "20", COLOR_WARN);
	label(-53, "40", COLOR_WARN);
	label(-33, "60", COLOR_WARN);
	/* corner brackets */
	for (int k = 0; k < 4; k++) {
		int x = k & 1 ? 127 : 0, y = k & 2 ? 82 : 16;
		FILL(k & 1 ? x - 7 : x, y, 8, 1, COLOR_ACCENT);
		FILL(x, k & 2 ? y - 7 : y, 1, 8, COLOR_ACCENT);
	}
}

/* look 3: dark panel, segmented arc, short needle from a dome, two big readouts */
static char s_big[2][7];

/* 5x7 glyphs doubled: digits, S, + and - */
static void big(int x, int y, char ch, uint16_t col, uint16_t bg)
{
	static const uint8_t F[13][7] = {
		{14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31}, {31,2,4,2,1,17,14}, {2,6,10,18,31,2,2},
		{31,16,30,1,1,17,14}, {6,8,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14}, {14,17,17,15,1,2,12},
		{15,16,16,14,1,1,30}, {0,4,4,31,4,4,0}, {0,0,0,31,0,0,0},
	};
	int d = ch == 'S' ? 10 : ch == '+' ? 11 : ch == '-' ? 12 : ch >= '0' && ch <= '9' ? ch - '0' : -1;

	for (int r = 0; r < 7; r++)
		for (int c = 0; c < 5; c++)
			FILL(x + c * 2, y + r * 2, 2, 2, d >= 0 && (F[d][r] & (16 >> c)) ? col : bg);
}

static void card(int x, int y, int w, int h)
{
	FILL(x + 2, y, w - 4, h, N_BOX);
	FILL(x + 1, y + 1, w - 2, h - 2, N_BOX);
	FILL(x, y + 2, w, h - 4, N_BOX);
}

/* rounded outline */
static void frame(int x, int y, int w, int h)
{
	FILL(x + 2, y, w - 4, 1, N_EDGE);
	FILL(x + 2, y + h - 1, w - 4, 1, N_EDGE);
	FILL(x, y + 2, 1, h - 4, N_EDGE);
	FILL(x + w - 1, y + 2, 1, h - 4, N_EDGE);
	for (int k = 0; k < 4; k++)
		FILL(k & 1 ? x + w - 2 : x + 1, k & 2 ? y + h - 2 : y + 1, 1, 1, N_EDGE);
}

static void big_text(int n, int x, const char *t, uint16_t col)
{
	int end = 0;

	for (int i = 0; i < 5; i++) {
		char c = 0;
		if (!end && t[i])
			c = t[i];
		else
			end = 1;
		if (c != s_big[n][i])
			big(x + i * 11, 77, c, col, N_BOX);
		s_big[n][i] = c;
	}
}

static uint16_t seg_col(int i, bool on)    /* i: 0..30 */
{
	if (i >= 19)
		return on ? RGB(255, 80, 40) : RGB(60, 20, 24);
	if (!on)
		return RGB(48, 52, 20);
	return i < 7 ? RGB(0, 200, 255) : i < 13 ? RGB(0, 230, 130) : RGB(150, 235, 30);
}

static void stub(int step, int r0, int r1, uint16_t col)
{
	for (int r = r0; r <= r1; r++) {
		int x, y;
		pt(step, r, &x, &y);
		FILL(x, y, 2, 1, col);
	}
}

static void dome(void)
{
	static const uint8_t h[10] = { 9, 13, 15, 16, 17, 18, 18, 18, 18, 18 };

	for (int k = 0; k < 10; k++)
		FILL(DIAL_X - h[k], 64 + k, 2 * h[k] + 1, 1, N_BOX);
	FILL(DIAL_X - 2, 66, 5, 5, C_PEAK);
	FILL(DIAL_X, 68, 1, 1, COLOR_TEXT);
}

static void led(bool full)
{
	static const uint8_t at[8][2] = { {20,32}, {32,24}, {46,19}, {61,17}, {76,19}, {85,23}, {97,30}, {108,40} };
	static const char *const lb[8] = { "1", "3", "5", "7", "9", "20", "40", "60" };
	static uint8_t peak_seg;
	int n = (pos(s_dbm) + 1) / 2, pk = pos(s_peak) / 2;
	int np = (s_nq + 8) >> 4;

	if (full) {
		FILL(0, 15, 128, 59, N_BG);
		for (int i = 0; i < 8; i++)
			UI_PrintString(lb[i], at[i][0], at[i][1], i < 4 ? N_GREY : i == 4 ? COLOR_TEXT : RGB(255, 60, 60), N_BG, 1);
		card(1, 75, 61, 17);
		card(66, 75, 61, 17);
		card(16, 93, 96, 11);
		card(1, 105, 126, 13);
		frame(1, 15, 126, 59);
		frame(1, 75, 61, 17);
		frame(66, 75, 61, 17);
		frame(16, 93, 96, 11);
		frame(1, 105, 126, 13);
		frame(0, 118, 128, 10);
		FILL(8, 75, 47, 1, RGB(0, 220, 255));
		FILL(73, 75, 47, 1, RGB(170, 110, 255));
		for (int i = 0; i < 5; i++)
			s_big[0][i] = s_big[1][i] = 1;
		s_np = -1;
	}
	for (int i = 0; i <= 30; i++)
		if (full || (i < n) != (i < s_led) || i == pk || i == peak_seg)
			stub(i * 2, 43, 50, i == pk ? COLOR_TEXT : seg_col(i, i < n));
	s_led = (uint8_t)n;
	peak_seg = (uint8_t)pk;
	if (np != s_np) {
		if (s_np >= 0) {
			stub(s_np, 17, 40, N_BG);
		}
		stub(np, 17, 40, COLOR_TEXT);
		dome();
		s_np = np;
	}
}

static void swing(void)
{
	int d = pos(s_dbm) * 16 - s_nq;
	s_nq += d > 0 ? (d + 2) / 3 : -((-d + 7) / 8);
}

static void tip(int step, uint16_t col)
{
	for (int r = 35; r <= 42; r++) {
		int x, y;
		pt(step, r, &x, &y);
		FILL(x, y, 2, 1, col);
	}
}

/* bold look: the peak is a short tip that sits just under the arc */
static void tip_dial(int np, int pk)
{
	if (np == s_np && pk == s_pkd)
		return;
	if (s_pkd >= 0 && pk != s_pkd) {
		tip(s_pkd, COLOR_BG);
		for (int i = 0; i <= 60; i += 2) {   /* put the dotted track back */
			int x, y;
			pt(i, 40, &x, &y);
			FILL(x, y, 1, 1, COLOR_DIM);
		}
	}
	if (s_np >= 0 && np != s_np)
		needle(s_np, COLOR_BG);
	needle(np, COLOR_TEXT);
	tip(pk, RGB(255, 120, 45));
	draw_hub();
	s_np = np;
	s_pkd = pk;
}

static void dial(bool full)
{
	int np = (s_nq + 8) >> 4;
	int pk = pos(s_peak);

	if (full) {
		if (s_skin == 3)
			bold_scale();
		else
			scale();
		draw_hub();
		s_np = s_pkd = -1;
	}
	if (s_skin == 3) {
		tip_dial(np, pk);
		return;
	}
	if (pk != s_pkd) {
		if (s_pkd >= 0)
			mark(s_pkd, COLOR_BG);
		mark(pk, COLOR_WARN);
		s_pkd = pk;
	}
	if (np != s_np) {
		if (s_np >= 0)
			needle(s_np, COLOR_BG);
		needle(np, COLOR_TEXT);
		draw_hub(); /* keep pivot clean over needle tail */
		s_np = np;
	}
}

/* ---- the dotted bar ----------------------------------------------------------- */

static uint16_t zone_col(int seg)
{
	if (s_skin == 1)          /* LED colours of the old days, tinted amber */
		return seg < 9 ? RGB(150, 200, 58) : seg < 12 ? RGB(255, 200, 30) : seg < 14 ? RGB(255, 135, 30) : RGB(245, 70, 38);
	int st = (seg * 60 + 30) / (s_skin == 3 ? 30 : s_skin == 1 ? 20 : 21);
	return st < 22 ? COLOR_ACCENT : st < S9_STEP ? COLOR_RX : COLOR_WARN;
}

static void bar(void)
{
	bool r = s_skin == 1;
	bool t = s_skin == 3;
	int by = r ? 78 : t ? 85 : BAR_Y, bh = r ? 6 : t ? 3 : BAR_H, w = r ? 5 : 3, step = r ? 6 : 4, segs = r ? 20 : t ? 30 : 21;

	int n = pos(s_dbm) * segs / 60;
	int pk = pos(s_peak) * segs / 60 - 1;

	for (int i = 0; i < segs; i++) {
		uint8_t st = i < n ? 1 : i == pk ? 2 : 0;
		int x = (r || t ? 4 : BAR_X) + i * step;

		if (st == s_sg[i])
			continue;
		FILL(x, by, w, bh, st == 1 ? zone_col(i) : !r ? COLOR_BG : i < 9 ? RGB(40, 42, 8) : i < 12 ? RGB(60, 42, 6) : i < 14 ? RGB(64, 32, 6) : RGB(66, 20, 8));
		if (st == 2)
			FILL(x + w / 2, by, 1, bh, COLOR_TEXT);
		else if (!st && !r)
			FILL(x, by + bh / 2 - 1, w, 2, COLOR_DIM);
		s_sg[i] = st;
	}
}

/* ---- history: framed chart with S9 reference line ----------------------------- */

static int hy(int i) { return HY + HH - 1 - hist_h(s_hist[i]); }

/* graph of looks 1-4: blue below S9, yellow from S9, orange from S9+20; the area under it in a darker shade */
static const uint16_t GR_LINE[3] = { RGB(0, 170, 255), RGB(255, 215, 0), RGB(255, 130, 0) };
static const uint16_t GR_FILL[3] = { RGB(0, 68, 102), RGB(102, 86, 0), RGB(102, 52, 0) };

static void history(void)
{
	int y_s9 = HY + HH - 1 - hist_h(-93);

	for (int i = 0; i < HN; i++) {
		int x = 3 + i, lo = 255, hi = 255, cc = 2;

		if (i < s_hn) {
			int y = hy(i);
			int a = (y + (i > 0 ? hy(i - 1) : y)) / 2;
			int b = (y + (i + 1 < s_hn ? hy(i + 1) : y)) / 2;

			lo = y < a ? y : a;
			if (b < lo) lo = b;
			hi = y > a ? y : a;
			if (b > hi) hi = b;
			cc = s_skin != 2 ? (s_hist[i] > -73 ? 9 : s_hist[i] > -93 ? 8 : 7) : s_hist[i] > -83 ? 6 : s_hist[i] > -93 ? 5 : s_hist[i] > -110 ? 4 : 3;
		}
		if (s_hl[i] == lo && s_hhi[i] == hi && s_hcc[i] == cc)
			continue;

		/* clear background column */
		FILL(x, HY, 1, HH, s_skin == 2 ? N_BOX : COLOR_BG);

		/* subtle vertical time grid every 30 samples (3s) & S9 horizontal dotted line */
		if (i % 30 == 0) {
			for (int gy = HY + 1; gy < HY + HH; gy += 3)
				FILL(x, gy, 1, 1, s_skin == 2 ? N_EDGE : COLOR_DIM);
		}
		if (i % 2 == 0)
			FILL(x, y_s9, 1, 1, s_skin == 2 ? N_EDGE : COLOR_DIM);

		if (cc != 2) {
			if (hi < HY + HH - 1)
				FILL(x, hi + 1, 1, HY + HH - 1 - hi, cc >= 7 ? (AMBER ? (cc == 7 ? RGB(68, 44, 12) : cc == 8 ? RGB(106, 70, 14) : RGB(146, 92, 18)) : GR_FILL[cc - 7]) : cc < 5 ? RGB(10, 50, 72) : cc == 5 ? RGB(40, 28, 72) : RGB(66, 20, 48));
			FILL(x, lo, 1, hi - lo + 1, cc >= 7 ? (AMBER ? (cc == 7 ? AM_LINE : cc == 8 ? AM_HI : RGB(255, 208, 110)) : GR_LINE[cc - 7]) : cc < 5 ? RGB(0, 220, 255) : cc == 5 ? RGB(170, 110, 255) : RGB(255, 70, 160));
		}
		s_hl[i] = (uint8_t)lo;
		s_hhi[i] = (uint8_t)hi;
		s_hcc[i] = (uint8_t)cc;
	}
}

/* ---- text & badges ----------------------------------------------------------- */

static void show_badge(int n, int x, int y, const char *s, uint16_t fg, uint16_t bg, int w)
{
	char *t = s_txt[n];
	int i;

	for (i = 0; s[i] && i < TXTN; i++)
		if (t[i] != s[i])
			break;
	if (s[i] == 0 && t[i] == 0 && s_txc[n] == fg && s_txbg[n] == bg)
		return;
	for (i = 0; s[i] && i < TXTN; i++)
		t[i] = s[i];
	t[i] = 0;
	s_txc[n] = fg;
	s_txbg[n] = bg;
	UI_PrintPadded(s, (uint8_t)x, (uint8_t)y, tone(y, fg), tone(y, bg), w);
}

static void chan_line(char *b)
{
	static const uint8_t ids[3] = { 14, 8, 11 };      /* TX POWER, BANDWIDTH, TX TONE */
	const MenuFeature_t *m = (const MenuFeature_t *)SYS_Feature(SYS_FEATURE_MENU, 1);
	const char *n = APP_ChannelName(), *p = s_left;
	char *o = b, *end = b + 20;
	SetRow_t r;

	while (*p && o < end)
		*o++ = *p++;
	if (APP_Channel() >= 0 && n && n[0] && n[0] != ' ') {  /* the name is at the top: the frequency here */
		char t[16];

		UI_FormatFreq(t, gVfo.freq);
		for (p = t; *p == ' '; p++)
			;
		*o++ = ' ';
		while (*p && o < end)
			*o++ = *p++;
	} else
		for (int i = 0; m && i < 3; i++) {
			if (!m->get(ids[i], &r) || (r.value[0] == 'O' && r.value[1] == 'F'))
				continue;
			if (o < end)
				*o++ = ' ';
			for (p = r.value; *p && o < end; )
				*o++ = *p++;
		}
	*o = 0;
}

/* look: slide dial. Every pixel is computed, so only changed pixels are written (no flicker, no RAM). */
static int slide_x(int step) { return 8 + step * 112 / 60; }

/* is x, y a lit dot of the text t placed at tx, ty (5x7 glyphs) */
static bool text_at(int x, int y, int tx, int ty, const char *t)
{
	static const char set[] = "0123456789SMETR";
	static const uint8_t g[15][7] = {
		{14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31}, {31,2,4,2,1,17,14}, {2,6,10,18,31,2,2},
		{31,16,30,1,1,17,14}, {6,8,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14}, {14,17,17,15,1,2,12},
		{14,17,16,14,1,17,14}, {17,27,21,21,17,17,17}, {31,16,16,30,16,16,31}, {31,4,4,4,4,4,4}, {30,17,17,30,20,18,17},
	};
	int c = x - tx, r = y - ty;

	if (c < 0 || r < 0 || r > 6)
		return false;
	for (int i = 0; t[i]; i++, c -= 6) {
		if (c >= 5)
			continue;
		if (c < 0)
			return false;
		for (int k = 0; k < 15; k++)
			if (set[k] == t[i])
				return (g[k][r] & (16 >> c)) != 0;
		return false;
	}
	return false;
}

/* colour of the pixel with the needle at column nx and the peak at column pk */
static uint16_t slide_px(int x, int y, int nx, int pk)
{
	static const uint8_t st[8] = { 6, 14, 22, 30, 38, 46, 52, 60 };   /* 46: the 20 tick sits on a small tick */
	static const char *const lb[8] = { "1", "3", "5", "7", "9", "20", "40", "60" };
	int d = x - nx, red = slide_x(S9_STEP);

	/* screws and bevel stay, everything below is drawn 3 px lower */
	if ((x >= 4 && x <= 6) || (x >= 121 && x <= 123))
		if ((y >= 18 && y <= 20) || (y >= 69 && y <= 71))
			return (x == 5 || x == 122) && (y == 19 || y == 70) ? RGB(48, 50, 56) : RGB(138, 141, 148);
	if (x >= 3 && x <= 124) {
		if (y == 17)
			return RGB(201, 185, 142);
		if (y == 71)
			return RGB(255, 248, 224);
	}
	y -= 3;

	/* carriage, needle, shadow */
	if (y >= 45 && y <= 52 && d >= -4 && d <= 5) {
		if ((y == 46 && d >= -3 && d <= 4) || ((y == 48 || y == 49) && (d == 0 || d == 1)))
			return RGB(192, 196, 204);
		return RGB(48, 50, 56);
	}
	if (y >= 18 && y < 45) {
		if (d == 0)
			return RGB(255, 112, 96);
		if (d == 1)
			return C_RED;
		if (d == 3 && y >= 20)
			return C_SHADOW;
	}
	/* peak: a red line in the lower third with a small foot */
	if ((y >= 39 && y <= 49 && (x == pk || x == pk + 1)) ||
	    (y >= 47 && y <= 49 && x >= pk - 1 && x <= pk + 2))
		return RGB(176, 20, 40);
	if (y == 53 && d >= -4 && d <= 5)
		return C_SHADOW;

	/* groove */
	if (x >= 8 && x <= 120 && y >= 46 && y <= 50)
		return y == 46 ? RGB(138, 122, 85) : y == 50 ? RGB(255, 248, 224) : C_INK;

	/* scale */
	if (y == 41 && x >= 8 && x < red)
		return C_INK;
	if (y >= 41 && y <= 43 && x >= red && x <= 120)
		return C_RED;
	if (y >= 33 && y <= 40) {
		for (int i = 0; i < 8; i++)
			if (x == slide_x(st[i]))
				return i > 4 ? C_RED : C_INK;
		if (y >= 37)
			for (int i = 2; i < 60; i += 2)
				if (x == slide_x(i))
					return i > S9_STEP ? C_RED : C_INK;
	}
	if (y >= 21 && y <= 27)
		for (int i = 0; i < 8; i++)
			if (text_at(x, y, slide_x(st[i]) - (i == 5 ? 6 : i > 4 ? 5 : 2), 21, lb[i]))
				return i > 4 ? C_RED : C_INK;
	if (text_at(x, y, 44, 60, "S METER"))
		return C_FAINT;
	return C_PAPER;
}

static void slide(bool full)
{
	int np = (s_nq + 8) >> 4, pk = pos(s_peak);
	int nx = slide_x(np), px1 = slide_x(pk);

	if (full) {
		FILL(3, 15, 122, 59, C_PAPER);
		FILL(2, 16, 124, 57, C_PAPER);
		for (int y = 16; y <= 72; y++)
			for (int x = 2; x <= 125; x++) {
				uint16_t c = slide_px(x, y, nx, px1);
				if (c != C_PAPER)
					FILL(x, y, 1, 1, c);
			}
	} else if (np != s_np || pk != s_pkd) {
		int ox = slide_x(s_np), op = slide_x(s_pkd);
		for (int y = 21; y <= 58; y++)
			for (int x = 4; x <= 125; x++) {
				bool near = (x >= ox - 4 && x <= ox + 5) || (x >= nx - 4 && x <= nx + 5) ||
				            (x >= op - 2 && x <= op + 2) || (x >= px1 - 2 && x <= px1 + 2);
				if (!near)
					continue;
				uint16_t c = slide_px(x, y, nx, px1);
				if (c != slide_px(x, y, ox, op))
					FILL(x, y, 1, 1, c);
			}
	}
	s_np = np;
	s_pkd = pk;
}

static void line_h(int y)
{
	int m = AMBER && y >= 76 ? 2 : 0;

	FILL(m, y, 128 - 2 * m, 1, COLOR_DIM);
}

/* per look: x, y of SQL, VFO/MEM, delta, S value, dBm, peak */
static const uint8_t AT[SKINS][12] = {
	{  2, 16, 102, 16,  2, 69, 96, 69, 91, 82, 91, 90 },
	{ 100, 64, 104, 18, 4, 18,  3, 87, 49, 87, 89, 87 },
	{  5, 62, 103, 18, 92, 62,  0,  0,  0,  0, 22, 95 },
	{  2, 16, 108, 16,  2, 69, 90, 93,  3, 93, 90, 69 },
	{ 10, 60, 100, 61,  0,  0,  3, 79, 49, 79, 89, 79 },
};

static char s_head[16];                   /* what the top bar shows */

/* the channel's name, or the frequency */
static void head_text(char *b)
{
	const char *n = APP_ChannelName(), *f;
	char t[16];

	if (APP_Channel() >= 0 && n && n[0] && n[0] != ' ') {
		copy(b, n, 15);
		return;
	}
	UI_FormatFreq(t, gVfo.freq);
	for (f = t; *f == ' '; f++)
		;
	copy(b, f, 15);
}

static void draw(bool full)
{
	const uint8_t *a = AT[s_skin];
	char b[24];
	uint16_t paper = s_skin == 1 || s_skin == 4 ? C_PAPER : s_skin == 2 ? N_BG : COLOR_BG;

	if (full) {
		static const uint8_t box[SKINS][2] = { { 100, 17 }, { 98, 19 }, { 106, 11 }, { 107, 9 }, { 90, 26 } };
		s_hy = box[s_skin][0];
		s_hh = box[s_skin][1];
		s_cy = s_skin == 0 ? 75 : s_skin == 2 ? 80 : 75;
		s_m0 = s_skin == 3 ? 39 : MARK0;
		head_text(s_head);
		Clear(s_head, "");
		if (AMBER) {          /* rounded amber panel */
			FILL(2, 77, 124, 51, COLOR_BG);
			for (int k = 0; k < 4; k++)
				ST7735S_FillRect(k & 1 ? 125 : 2, k & 2 ? 127 : 77, 1, 1, COLOR_BG);
		}
		if (s_skin != 2) {
			line_h(12);
			line_h(117);
			line_h(HY - 2);
		}
		if (s_skin == 0) {
			line_h(80);
			FILL(89, 81, 1, 17, COLOR_DIM);
		} else if (s_skin == 1) {
			s_cy = R_DIAL_Y;
			line_h(76);
			line_h(85);
		} else if (s_skin == 4) {
			line_h(76);
			FILL(40, 77, 1, 11, COLOR_DIM);
			FILL(86, 77, 1, 11, COLOR_DIM);
		} else
		{
			if (s_skin != 2)
				line_h(89);
		}
		if (s_skin == 3)
			FILL(64, 91, 1, 13, COLOR_DIM);
		for (int i = 0; i < 9; i++) {
			s_txt[i][0] = 1;
			s_txbg[i] = 0xFFFF;
		}
		for (int i = 0; i < BAR_SEGS; i++)
			s_sg[i] = 255;
		for (int i = 0; i < HN; i++)
			s_hcc[i] = 255;
	}
	else {
		char h[16];
		int n = 0;

		head_text(h);
		while (h[n] && h[n] == s_head[n])
			n++;
		if (h[n] != s_head[n]) {
			copy(s_head, h, sizeof s_head);
			UI_TitleBar(s_head, "");
		}
	}
	if (s_skin == 4)
		slide(full);
	else if (s_skin == 2)
		led(full);
	else if (s_skin == 1) {
		r_dial(full);
		bar();
	} else {
		dial(full);
		bar();
	}
	history();

	if (s_tx)
		show_badge(5, a[0], a[1], "BUSY", COLOR_BG, COLOR_WARN, 4);
	else if (s_open)
		show_badge(5, a[0], a[1], s_skin == 2 ? " RX " : "SQL ", COLOR_BG, COLOR_RX, 4);
	else
		show_badge(5, a[0], a[1], "    ", paper, paper, 4);
	show_badge(6, a[2], a[3], APP_ChannelMode() ? "MEM" : "VFO", s_skin == 1 || s_skin == 4 ? C_PEAK : COLOR_INFO, paper, 3);

	if (s_tx)
		Put(b, "TX");
	else if (s_dbm >= s_peak)
		Put(b, "PEAK!");
	else
		Put(PutInt(b, s_dbm - s_peak), "dB");
	if (s_skin != 4)
		show_badge(8, a[4], a[5], b, s_skin == 1 ? C_FAINT : COLOR_DIM, paper, 5);

	if (s_skin != 2)
		show_badge(0, a[6], a[7], s_tx ? "TX" : s_sun, COLOR_INFO, COLOR_BG, 5);
	*PutInt(b, s_dbm) = 0;
	if (s_skin == 2) {
		uint16_t c = s_dbm > -73 ? RGB(255, 70, 160) : s_dbm > -93 ? RGB(170, 110, 255) : RGB(0, 220, 255);
		big_text(0, 6, s_tx ? "-" : s_sun, c);
		big_text(1, 71, b, COLOR_TEXT);
		Put(PutInt(Put(b, "PEAK "), s_peak), " DBM");
		show_badge(3, a[10], a[11], b, N_GREY, N_BOX, 13);
	} else {
	show_badge(2, a[8], a[9], b, s_tx ? COLOR_WARN : s_open ? COLOR_RX : COLOR_TEXT, COLOR_BG, 5);
	*PutInt(Put(b, "PK"), s_peak) = 0;
	show_badge(3, a[10], a[11], b, COLOR_DIM, COLOR_BG, 6);
	}

	if (s_bottom[0])
		show_badge(4, s_skin == 2 ? 4 : 2, BOTTOM_Y, s_bottom, COLOR_TEXT, COLOR_BG, AMBER || s_skin == 2 ? 20 : 21);
	else {
		chan_line(b);
		{
			const MenuFeature_t *m = (const MenuFeature_t *)SYS_Feature(SYS_FEATURE_MENU, 1);
			int w = AMBER || s_skin == 2 ? 20 : 21, n = 0, len = 0;
			SetRow_t r;

			if (m && m->get(9, &r)              /* MODULATION */) {
				while (r.value[len] && len < 6)
					len++;
				while (b[n] && n < w - len - 1)
					n++;
				while (n < w - len)
					b[n++] = ' ';
				for (int k = 0; k < len; k++)
					b[n++] = r.value[k];
				b[n] = 0;
			}
		}
		show_badge(4, s_skin == 2 ? 4 : 2, BOTTOM_Y, b, AMBER ? COLOR_TEXT : COLOR_DIM, COLOR_BG, AMBER || s_skin == 2 ? 20 : 21);
	}
}

/* ---- radio logic ------------------------------------------------------------- */

static void title(void)
{
	int ch = APP_Channel();
	const char *n = APP_ChannelName();

	if (ch >= 0) {
		unsigned k = (unsigned)ch + 1u;
		char *p = s_left;
		*p++ = 'M'; *p++ = 'R'; *p++ = ' ';
		*p++ = (char)('0' + k / 100u);
		*p++ = (char)('0' + k / 10u % 10u);
		*p++ = (char)('0' + k % 10u);
		*p = 0;
		if (n && n[0] && n[0] != ' ') {
			copy(s_right, n, sizeof s_right);
			return;
		}
	} else
		copy(s_left, "VFO", sizeof s_left);
	UI_FormatFreq(s_right, gVfo.freq);
}

static void fresh(void)
{
	title();
	s_dbm = dbm_now();
	s_peak = s_dbm;
	/* start with a full graph lying on the bottom, so it only scrolls right to left */
	for (int i = 0; i < HN; i++)
		s_hist[i] = -160;
	s_hn = HN;
	sunits(s_sun, s_dbm);
	s_nq = pos(s_dbm) * 16;
}

static void say(const char *t)
{
	copy(s_bottom, t, sizeof s_bottom);
	s_say_ms = METER_SAY_MS;
}

static void typed_text(void)
{
	char *p = s_bottom;
	uint32_t v = s_typed_v;
	bool ch = APP_ChannelMode();
	int n = ch ? 3 : 7;

	copy(p, ch ? "TUNE CH " : "TUNE ", sizeof s_bottom);
	while (*p)
		p++;
	for (int k = 0; k < n; k++)
		p[k] = (!ch && k == 3) ? '.' : '_';
	for (int k = s_typed - 1; k >= 0; k--) {
		p[(ch || k < 3) ? k : k + 1] = (char)('0' + v % 10u);
		v /= 10u;
	}
	p[n] = 0;
	s_say_ms = 0;
}

static void typed_tune(void)
{
	bool ch = APP_ChannelMode(), ok;

	if (ch)
		ok = APP_TuneChannel((int)s_typed_v - 1);
	else {
		uint32_t khz = s_typed_v;
		for (int k = s_typed; k < 6; k++)
			khz *= 10u;
		ok = APP_TuneFreq(khz * 100u);
	}
	s_typed = 0;
	s_bottom[0] = 0;
	if (ok)
		fresh();
	else
		say(ch ? "NO SUCH CHANNEL" : "NOT RECEIVED");
}

static const StorageFeature_t *store(void)
{
	return (const StorageFeature_t *)SYS_Feature(SYS_FEATURE_STORE, 1);
}

/* remember the look (the firmware allows one save in 5 s; leave() tries again) */
static bool     s_force;                  /* set SINGLE VFO on the first tick */
static uint8_t  s_watch_was;              /* the WATCH MODE to give back on leaving, 0: nothing */
static bool     s_dirty;                  /* the look is not saved yet */
static uint16_t s_save_ms;

/* the radio takes one save in 5 s: a refused one is tried again from tick() */
static void keep(void)
{
	const StorageFeature_t *st = (const StorageFeature_t *)SYS_Feature(SYS_FEATURE_STORE, 1);

	s_dirty = st && st->save(SAVE_KEY, &s_skin, 1) != 1;
	s_save_ms = 0;
}

/* ---- the radio's settings and keys --------------------------------------------- */

#define TILES    9                        /* eight tiles and the radio's menu under them */
#define HOLD_MS  500u
#define DOUBLE_MS 300u
/* the radio's ids of A/B, SQUELCH, STEP, BANDWIDTH, TX POWER */
enum { ID_AB = 0, ID_SQL = 5, ID_STEP = 7, ID_BW = 8, ID_MOD = 9, ID_TXTONE = 11, ID_POWER = 14 };

static bool       s_menu, s_f;
static uint8_t    s_sel;
static KEY_Code_t s_pend;                 /* a key down, not yet known to be a tap or a hold */
static uint16_t   s_pend_ms, s_eq_ms;     /* s_eq_ms: time left for a second tap of = */
static AppsResult_t s_result;

static const MenuFeature_t *menu_feature(void)
{
	return (const MenuFeature_t *)SYS_Feature(SYS_FEATURE_MENU, 1);
}

static const InputFeature_t *input(void)
{
	return (const InputFeature_t *)SYS_Feature(SYS_FEATURE_INPUT, INPUT_FEATURE_REV);
}

static bool at_home(void)
{
	const MenuFeature_t *m = menu_feature();

	return m && m->is_home();
}

/* a setting one choice on (dir +1) or back (-1), round and round */
static int8_t s_sql_was = -1;             /* the squelch to go back to while monitoring, or -1 */

static void set_change(int id, int dir)
{
	const MenuFeature_t *m = menu_feature();
	SetRow_t r;
	char b[12];
	int v = 0;

	if (!m || !m->get(id, &r))
		return;
	if (id == ID_SQL)
		s_sql_was = -1;
	if (r.kind == SETK_STEP) {
		m->put(id, dir > 0 ? "+" : "-");
		return;
	}
	if (r.kind == SETK_LIST && r.a > 0)
		v = (r.b + dir + r.a) % r.a;
	else if (r.kind == SETK_NUM) {
		for (const char *p = r.value; *p >= '0' && *p <= '9'; p++)
			v = v * 10 + (*p - '0');
		v += dir;
		v = v > r.b ? r.a : v < r.a ? r.b : v;
	} else
		return;
	*APPS_PutInt(b, v) = 0;
	m->put(id, b);
}

static void look_next(void)
{
	/* order of the looks: original, bold, retro, slide, dark */
	static const uint8_t order[SKINS] = { 0, 3, 1, 4, 2 };
	int i = 0;

	while (i < SKINS - 1 && order[i] != s_skin)
		i++;
	s_skin = order[(i + 1) % SKINS];
	keep();
}

static void open_app(const char *name)
{
	const LaunchFeature_t *l = (const LaunchFeature_t *)SYS_Feature(SYS_FEATURE_LAUNCH, LAUNCH_FEATURE_REV);

	if (l && l->open(name, 0, 0)) {
		s_result = APPS_EXIT;           /* the radio opens it next */
	} else
		say("APP NOT INSTALLED");
}

static void scan_toggle(void)
{
	const MenuFeature_t *m = menu_feature();

	if (m)
		m->scan(m->scanning() ? 0 : 1);
}

static void monitor_off(void)
{
	const MenuFeature_t *m = menu_feature();
	char b[8];

	if (m && s_sql_was >= 0) {
		*APPS_PutInt(b, s_sql_was) = 0;
		m->put(ID_SQL, b);
	}
	s_sql_was = -1;
}

/* a short press: the squelch stays open until the next one */
static void monitor_toggle(void)
{
	const MenuFeature_t *m = menu_feature();
	SetRow_t r;
	int v = 0;

	if (s_sql_was >= 0) {
		monitor_off();
		say("MONITOR OFF");
		return;
	}
	if (!m || !m->get(ID_SQL, &r))
		return;
	for (const char *p = r.value; *p >= '0' && *p <= '9'; p++)
		v = v * 10 + (*p - '0');
	s_sql_was = (int8_t)v;
	m->put(ID_SQL, "0");
	say("MONITOR ON");
}

static void vfo_mr(void)
{
	APP_SetChannelMode(!APP_ChannelMode());
	fresh();
}

/* what BUTTON MAP gives a key: its row there (0 = press, 1 = twice, 2 = held, 4 A/B, 5 V/M, 6 MENU held) */
static bool mapped(int row)
{
	const MenuFeature_t *m = menu_feature();
	SetRow_t r;
	int id;

	if (!m || m->sections() < 1)
		return false;
	id = m->row(m->sections() - 1, row);
	if (id < 0 || !m->get(id, &r) || r.kind != SETK_LIST || r.b <= 0)
		return false;
	switch (r.b) {                          /* the order of BUTTON MAP's list */
	case 1:
		if (row == 2)                   /* held: open while the key stays down */
			m->monitor();
		else
			monitor_toggle();
		break;
	case 2:  scan_toggle(); break;
	case 3:  set_change(ID_AB, +1); fresh(); break;
	case 4:  vfo_mr(); break;
	case 5:  set_change(ID_BW, +1); break;
	case 6:  set_change(ID_POWER, +1); break;
	case 9:  m->keylock(1); break;
	case 10: set_change(ID_SQL, +1); break;
	case 11: set_change(ID_SQL, -1); break;
	default:
		if (r.b >= 15)
			open_app(r.value);
		else
			say("NOT IN THIS APP");
	}
	return true;
}

/* a digit held, or after #: as on the normal home screen */
static void second_job(int d)
{
	switch (d) {
	case 0: open_app("FM RADIO"); break;
	case 1: set_change(ID_STEP, +1); say("STEP CHANGED"); break;
	case 2: set_change(ID_AB, +1); fresh(); break;
	case 3: vfo_mr(); break;
	case 4: open_app("SIGNAL METER"); break;
	case 5: open_app("SPECTRUM"); break;
	case 6: set_change(ID_POWER, +1); say("POWER CHANGED"); break;
	case 9:
		if (menu_feature())
			menu_feature()->monitor();
		break;
	default: break;
	}
}

/* ---- the quick menu: tiles in the colors of the look --------------------------- */

static const char *const TILE_NAME[8] = { "SQL", "POWER", "STEP", "WIDTH", "MOD", "TX TONE", "APPS", "SAVE CH" };
static const uint8_t ICON[8][7] = {       /* 7 x 7, one byte a row */
	{ 0x01, 0x01, 0x05, 0x05, 0x15, 0x55, 0x55 }, { 0x08, 0x0C, 0x1E, 0x3F, 0x0C, 0x06, 0x02 },
	{ 0x22, 0x63, 0x7F, 0x63, 0x22, 0x00, 0x00 }, { 0x08, 0x08, 0x1C, 0x1C, 0x3E, 0x3E, 0x7F },
	{ 0x00, 0x30, 0x48, 0x49, 0x09, 0x06, 0x00 }, { 0x0C, 0x0A, 0x09, 0x08, 0x38, 0x78, 0x30 },
	{ 0x77, 0x77, 0x77, 0x00, 0x77, 0x77, 0x77 }, { 0x7E, 0x5B, 0x5B, 0x5F, 0x41, 0x5D, 0x7F } };

static void tile(int i)
{
	const MenuFeature_t *m = menu_feature();
	bool dark = s_skin == 2, on = i == s_sel;
	uint16_t back = AMBER ? AM_BG : dark ? N_BOX : COLOR_BG;
	uint16_t edge = AMBER ? AM_LINE : dark ? N_EDGE : COLOR_DIM;
	uint16_t hi = AMBER ? AM_HI : dark ? RGB(0, 220, 255) : COLOR_ACCENT;
	uint16_t bg = on ? hi : back;
	uint16_t fg = on ? (AMBER || dark ? COLOR_BG : COLOR_TEXT) : (AMBER ? AM_HI : COLOR_TEXT);
	int x = i & 1 ? 65 : 1, y = 14 + (i / 2) * 25, w = 62, h = 25, n, sc;
	const char *value = ">";
	SetRow_t r;

	if (i == 8) {                           /* the bar to the radio's menu */
		x = 1;
		y = 115;
		w = 126;
		h = 12;
	}
	ST7735S_FillRect((uint8_t)x, (uint8_t)y, (uint8_t)w, (uint8_t)h, on ? hi : edge);
	for (int k = 0; k < 4; k++)             /* corners taken off */
		ST7735S_FillRect((uint8_t)(x + (k & 1) * (w - 1)), (uint8_t)(y + (k >> 1) * (h - 1)), 1, 1, COLOR_BG);
	ST7735S_FillRect((uint8_t)(x + 1), (uint8_t)(y + 1), (uint8_t)(w - 2), (uint8_t)(h - 2), bg);
	if (i == 8) {
		UI_PrintString("MAIN MENU  >", 28, (uint8_t)(y + 2), fg, bg, 1);
		return;
	}
	for (int row = 0; row < 7; row++)
		for (int col = 0; col < 7; col++)
			if (ICON[i][row] >> (6 - col) & 1)
				ST7735S_FillRect((uint8_t)(x + 4 + col), (uint8_t)(y + 2 + row), 1, 1, on ? fg : hi);
	UI_PrintString(TILE_NAME[i], (uint8_t)(x + 15), (uint8_t)(y + 2), fg, bg, 1);

	if (i < 6) {
		static const uint8_t ids[6] = { ID_SQL, ID_POWER, ID_STEP, ID_BW, ID_MOD, ID_TXTONE };

		value = m && m->get(ids[i], &r) ? r.value : "-";
	}
	for (n = 0; value[n] && n < 9; n++)
		;
	sc = n <= 4 ? 2 : 1;                    /* short values large */
	if (sc == 2)
		UI_PrintString(value, (uint8_t)(x + (w - 12 * n) / 2), (uint8_t)(y + 10), fg, bg, 2);
	else
		UI_PrintPadded(value, x + (w - 6 * n) / 2, y + 13, fg, bg, n);
	/* the large letters reach into the frame */
	ST7735S_FillRect((uint8_t)(x + 1), (uint8_t)(y + h - 1), (uint8_t)(w - 2), 1, on ? hi : edge);
	ST7735S_FillRect((uint8_t)(x + 1), (uint8_t)(y + h), (uint8_t)(w - 2), 1, COLOR_BG);
}

/* into the radio's menu at a section, by its English or Czech name, and leave */
static AppsResult_t to_menu(const char *en, const char *cs, int id)
{
	const MenuFeature_t *m = menu_feature();

	if (m && m->size >= 48 && !m->open(en, id))
		m->open(cs, id);
	s_menu = false;
	return APPS_EXIT;
}

static void menu_draw(void)
{
	Clear("QUICK MENU", "");
	for (int i = 0; i < TILES; i++)
		tile(i);
}

static void menu_close(void)
{
	s_menu = false;
	title();
	draw(true);
}

static AppsResult_t menu_key(KEY_Code_t k)
{
	int was = s_sel;

	if (k == KEY_ACT_EXIT)
		menu_close();
	else if (k == KEY_ACT_UP || k == KEY_ACT_DOWN) {
		s_sel = (uint8_t)((s_sel + (k == KEY_ACT_UP ? TILES - 1 : 1)) % TILES);
		tile(was);
		tile(s_sel);
	} else if (k == KEY_ACT_MENU) {
		switch (s_sel) {
		case 0: set_change(ID_SQL, +1); break;
		case 1: set_change(ID_POWER, +1); break;
		case 2: set_change(ID_STEP, +1); break;
		case 3: set_change(ID_BW, +1); break;
		case 4: set_change(ID_MOD, +1); break;
		case 5: return to_menu("CHANNEL", "KANÁL", ID_TXTONE);
		case 6: return to_menu("APPS", "APLIKACE", -1);
		case 7: return to_menu("CHANNEL", "KANÁL", 17);   /* SAVE CH */
		default:                        /* leaving a home app opens the radio's menu at its first page */
			s_menu = false;
			return APPS_EXIT;
		}
		tile(s_sel);
	}
	return s_result;
}

static void enter(void)
{
	const StorageFeature_t *st = store();

	if (!st || st->load(SAVE_KEY, &s_skin, 1) != 1 || s_skin >= SKINS)
		s_skin = 0;
	s_dirty = false;
	s_head[0] = 0;
	s_bottom[0] = 0;
	s_tx = false;
	s_open = false;
	s_typed = 0;
	s_say_ms = 0;
	s_ms = 0;
	s_menu = s_f = false;
	s_sel = 0;
	s_pend = KEY_EXIT;
	s_pend_ms = s_eq_ms = 0;
	s_result = APPS_STAY;
	if (input())                            /* # is ours: held it scans, tapped it is F */
		input()->claim(INPUT_BIT(KEY_HASH));
	/* switched on (not back from the menu or an app of ours): the home screen starts on the VFO */
	s_force = at_home();
	s_watch_was = 0;
	fresh();
}

/* WATCH MODE as it was, unless it has been changed since */
static void watch_back(void)
{
	const MenuFeature_t *m = menu_feature();
	SetRow_t r;
	char b[8];

	if (s_watch_was && m && m->get(1, &r) && r.b == 0) {
		*APPS_PutInt(b, s_watch_was) = 0;
		m->put(1, b);
	}
	s_watch_was = 0;
}

static void leave(void)
{
	monitor_off();
	watch_back();
	keep();
}

static AppsResult_t tap(KEY_Code_t k)
{
	int d = KEY_Digit(k);

	if (s_f && d >= 0) {                    /* # then a digit */
		s_f = false;
		second_job(d);
		draw(false);
		return s_result;
	}
	s_f = false;
	if (d >= 0) {
		s_typed_v = s_typed ? s_typed_v * 10u + (uint32_t)d : (uint32_t)d;
		s_typed++;
		if (s_typed >= (APP_ChannelMode() ? 3u : 6u))
			typed_tune();
		else
			typed_text();
	} else if (s_typed && k == KEY_ACT_MENU)
		typed_tune();
	else if (s_typed && k == KEY_ACT_EXIT) {
		s_typed = 0;
		s_bottom[0] = 0;
	} else if (k == KEY_ACT_EXIT)
		return at_home() ? APPS_STAY : APPS_EXIT;
	else if (k == KEY_ACT_MENU) {
		s_menu = true;
		s_sel = 0;
		s_typed = 0;
		s_bottom[0] = 0;
		menu_draw();
		return APPS_STAY;
	}
	else if (k == KEY_VM) {
		s_typed = 0;
		s_bottom[0] = 0;
		APP_SetChannelMode(!APP_ChannelMode());
		fresh();
	} else if (k == KEY_ACT_UP || k == KEY_ACT_DOWN) {
		APP_Step(k == KEY_ACT_UP ? +1 : -1);
		fresh();
	} else if (k == KEY_ACT_AB) {
		look_next();
		draw(true);
		return APPS_STAY;
	} else if (k == KEY_STAR)
		set_change(ID_BW, +1);
	draw(false);
	return s_result;
}

/* a key held: true when it had a second job */
static bool held(KEY_Code_t k)
{
	int d = KEY_Digit(k);

	if (d >= 0 && !s_typed) {
		second_job(d);
		return true;
	}
	if (k == KEY_HASH) {
		scan_toggle();
		return true;
	}
	if (k == KEY_EQUALS)
		return mapped(2);
	if (k == KEY_ACT_AB)
		return mapped(4);
	if (k == KEY_VM)
		return mapped(5);
	if (k == KEY_ACT_MENU)
		return mapped(6);
	return false;
}

/* a key let go before HOLD_MS */
static void let_go(KEY_Code_t k)
{
	if (k == KEY_HASH) {
		s_f = !s_f;
		if (s_f)
			say("F + DIGIT");
	} else if (k == KEY_EQUALS) {
		if (s_eq_ms) {                  /* the second tap */
			s_eq_ms = 0;
			mapped(1);
		} else
			s_eq_ms = DOUBLE_MS;
	} else
		tap(k);
}

/* once a tick: the key that is down, and the single tap of = */
static void keys_tick(void)
{
	const InputFeature_t *in = input();

	if (!in)
		return;
	/* # is claimed, so it never comes to key() */
	if (s_pend == KEY_EXIT && !s_menu && (in->down() & INPUT_BIT(KEY_HASH))) {
		s_pend = KEY_HASH;
		s_pend_ms = 0;
	}
	if (s_pend != KEY_EXIT) {
		KEY_Code_t k = s_pend;
		bool down = (in->down() & INPUT_BIT(k)) != 0;

		if (!down) {
			s_pend = KEY_EXIT;
			if (s_pend_ms < HOLD_MS)
				let_go(k);
		} else if (s_pend_ms < HOLD_MS) {
			s_pend_ms = (uint16_t)(s_pend_ms + APP_TICK_MS);
			if (s_pend_ms >= HOLD_MS && !held(k))
				let_go(k);      /* no second job: the usual one */
		}
	}
	if (s_eq_ms && s_pend != KEY_EQUALS) {
		s_eq_ms = (uint16_t)(s_eq_ms > APP_TICK_MS ? s_eq_ms - APP_TICK_MS : 0);
		if (!s_eq_ms)
			mapped(0);
	}
}

static AppsResult_t key(KEY_Code_t k)
{
	const MenuFeature_t *m = menu_feature();

	if (s_menu)
		return menu_key(k);
	if (m && m->scanning()) {               /* any key ends a scan, UP and DOWN turn it */
		m->scan(k == KEY_ACT_UP ? 1 : k == KEY_ACT_DOWN ? -1 : 0);
		return APPS_STAY;
	}
	if (s_pend != KEY_EXIT) {               /* another key before the last one was let go */
		KEY_Code_t was = s_pend;

		s_pend = KEY_EXIT;
		let_go(was);
	}
	/* keys that do something else when held wait to be let go */
	if (input() && (k == KEY_EQUALS || (!s_typed && (KEY_Digit(k) >= 0 || k == KEY_ACT_AB || k == KEY_VM
	                                                 || k == KEY_ACT_MENU)))) {
		s_pend = k;
		s_pend_ms = 0;
		return APPS_STAY;
	}
	return tap(k);
}

static AppsResult_t tick(bool full)
{
	const char *why = APP_TxRefused();
	bool tx = RADIO_State() == RADIO_TX;

	if (tx != s_tx) {
		s_tx = tx;
		full = full || !tx;
		if (tx && s_menu) {             /* PTT closes the menu */
			s_menu = false;
			full = true;
		}
	}
	if (why && !s_typed)
		say(why);
	if (s_say_ms && (s_say_ms = s_say_ms > APP_TICK_MS ? (uint16_t)(s_say_ms - APP_TICK_MS) : 0) == 0)
		s_bottom[0] = 0;
	s_ms = (uint16_t)(s_ms + APP_TICK_MS);
	if (s_ms >= METER_SAMPLE_MS) {
		s_ms = 0;
		if (!tx) {
			s_dbm = dbm_now();
			if (s_dbm > s_peak)
				s_peak = s_dbm;
			sunits(s_sun, s_dbm);
			s_open = RADIO_State() == RADIO_RX_OPEN;
			if (s_hn < HN)
				s_hist[s_hn++] = s_dbm;
			else {
				for (int i = 1; i < HN; i++)
					s_hist[i - 1] = s_hist[i];
				s_hist[HN - 1] = s_dbm;
			}
		}
	}
	if (s_force) {                          /* WATCH MODE (id 1): 0 is SINGLE VFO */
		const MenuFeature_t *m = menu_feature();
		SetRow_t r;

		s_force = false;
		if (m && m->get(1, &r) && r.b != 0) {
			s_watch_was = r.b;
			m->put(1, "0");
		}
	}
	if (s_dirty && (s_save_ms = (uint16_t)(s_save_ms + APP_TICK_MS)) >= 1000u)
		keep();
	keys_tick();
	if (menu_feature() && menu_feature()->scanning())
		title();                        /* the frequency moves */
	if (s_result == APPS_EXIT)
		return APPS_EXIT;
	if (s_menu) {
		if (full)
			menu_draw();
		return APPS_STAY;
	}
	if (!tx)
		swing();
	draw(full);
	return APPS_STAY;
}

USER_APP_FULL("ANALOG HOME", enter, key, tick, leave, false, true, "UP/DN  CH OR STEP\n0-9  FREQ OR CH\nMENU  QUICK MENU\nHOLD 0  FM RADIO\nHOLD #  SCAN\n*  WIDE/NARROW\nV/M  VFO/MR\nA/B  CHANGE LOOK\nPTT  TRANSMIT\nEXIT  LEAVE (NOT HOME)", 0);

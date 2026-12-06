/* Open-UV5R-Mini: MORSE (ENABLE_APP_MORSE): MENU -> APPS -> MORSE. Our own; the decoder and sender are
 * radio/morse.c.
 *
 * Reads Morse heard on the selected side and shows it as text, the speed it learned and the key level live. The key
 * is the carrier (CW keyed on and off: the signal against the squelch's levels) or the audio level (TONE: a keyed
 * tone on FM, as CW BEACON and most repeater IDs send; REG_64, not proven on a radio: the level shown tells). It
 * also sends: the typed text on the air (a 1000 Hz tone keyed on the carrier, through every transmit check, as CW
 * BEACON), or played on the speaker only, and groups of five random characters to practise copying, shown after
 * they play. Receive priority leaves it open (app.c hears()): it listens to the selected side itself.
 *
 * The screen (Sean, 2026-11-28: "how do i type where is it transmitting??"): HEARD and its text on top; SEND below,
 * with the side and frequency it goes out on (or why it can't), the message, and what each key does. While typing,
 * the bottom says how the keys type.
 *
 * Keys: MENU type the message, 1 send it on the air, 2 play it here, 3 a practice group, UP / DOWN send speed 5-40,
 * * listen to CARRIER / TONE, 4 / 6 the TONE level, 0 clear, any key stops sending, 5 open CW RADIO (the paddle
 * keyer, cw.c: the owner's 1.0.15-p3 CW build on the app API), EXIT back.
 * Its state is in .ram2 (.bss is full). */
#include "app/userapp.h"
#include "app/rf.h"
#include "app/app.h"
#include "app/keys.h"
#include "driver/st7735s.h"
#include "radio/morse.h"
#include "radio/radio.h"
#include "ui/helper.h"
#include "ui/screen_main.h"
#include "ui/status.h"
#include "ui/textentry.h"
#include "ui/theme.h"
#include "cw.h"

#define APP_RF "TX"                  /* the page writes the capability marker into the app's header */

#define ROW_Y(r)  ((uint8_t)(23u + 10u * (r)))
#define LINES     3
#define KEY_Y     53
#define SEND_Y    66                     /* the SEND part */
#define COLS      21
#define TEXT_MAX  20
#define PRACTICE_HZ 700u

enum { IDLE = 0, ON_AIR, PLAYING };

static struct {
	MorseDec_t  dec;
	MorseSend_t snd;
	TextEntry_t te;
	char        line[LINES][COLS + 1];   /* heard, oldest first */
	uint8_t     col;
	char        text[TEXT_MAX + 1];      /* to send */
	char        group[6];                /* the practice group, shown once played */
	char        buf[COLS + 1];
	uint16_t    raw;                     /* the key's level now */
	uint8_t     wpm, mode;
	bool        typing, key, inited, show_group, redraw, full, cw;
	const InputFeature_t *in;            /* SYS_FEATURE_INPUT, for the CW screen's paddles */
	const RfFeature_t    *rf;            /* SYS_FEATURE_RF, revision 2: RF_MODE_CW */
	const char *why;
	uint32_t    seed;
	uint16_t    ms;
} M __attribute__((section(".ram2.morseapp")));

static char *put(char *o, const char *s) { while (*s) *o++ = *s++; *o = 0; return o; }

static void scroll(void)
{
	for (int i = 0; i + 1 < LINES; i++)
		for (int k = 0; k <= COLS; k++)
			M.line[i][k] = M.line[i + 1][k];
	M.line[LINES - 1][0] = 0;
	M.col = 0;
}

static void heard(char c)
{
	if (c == ' ' && M.col == 0)
		return;
	if (M.col >= COLS)
		scroll();
	M.line[LINES - 1][M.col++] = c;
	M.line[LINES - 1][M.col] = 0;
	M.redraw = true;
}

static void clear(void)
{
	for (int i = 0; i < LINES; i++)
		M.line[i][0] = 0;
	M.col = 0;
}

/* the key: source, level (and the TONE threshold), KEY when down */
static void draw_key(void)
{
	bool tone = gMorseSource == MORSE_SRC_TONE;
	char *o = put(M.buf, tone ? "TONE " : "CARRIER ");
	o = APPS_PutInt(o, M.raw);
	if (tone) {
		o = put(o, "/");
		o = APPS_PutInt(o, gMorseToneLevel);
	}
	while (o < M.buf + COLS - 3)
		*o++ = ' ';
	put(o, M.key ? "KEY" : "   ");
	UI_PrintPadded(M.buf, 2, KEY_Y, M.key ? COLOR_RX : COLOR_DIM, COLOR_BG, COLS);
}

static void row(uint8_t y, const char *t, uint16_t color)
{
	UI_PrintPadded(t, 2, y, color, COLOR_BG, COLS);
}

static void draw(void)
{
	char *o;

	if (M.full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		UI_TitleBar("MORSE", "");
	}
	M.full = false;
	UI_TitleRight(M.mode == ON_AIR ? "TX" : M.mode == PLAYING ? "PLAY" : "RX",
	              M.mode == ON_AIR ? COLOR_TX : M.mode == PLAYING ? COLOR_ACCENT : COLOR_RX);
	for (uint8_t r = 0; r < LINES; r++)
		UI_PrintPadded(M.line[r], 2, ROW_Y(r), COLOR_TEXT, COLOR_BG, COLS);

	draw_key();

	o = put(M.buf, "HEARD");
	if (MORSE_DecWpm(&M.dec)) {
		o = put(o, "  ");
		o = APPS_PutInt(o, MORSE_DecWpm(&M.dec));
		put(o, " WPM");
	}
	row(13, M.buf, COLOR_DIM);

	if (M.typing) {
		char t[COLS + 1];
		row(SEND_Y, "TYPE THE MESSAGE", COLOR_WARN);
		TEXT_Line(&M.te, t, COLS - 4);
		o = put(M.buf, t);
		while (o < M.buf + COLS - 3)
			*o++ = ' ';
		put(o, TEXT_ModeName(&M.te));
		row(SEND_Y + 10, M.buf, COLOR_TEXT);
		row(SEND_Y + 20, M.te.numbers ? "0-9 NUMBERS" : "2-9 LETTERS  0 SPACE", COLOR_DIM);
		row(SEND_Y + 30, M.te.numbers ? "" : "SAME KEY: NEXT LETTER", COLOR_DIM);
		row(SEND_Y + 40, "* DELETE  # ABC/123", COLOR_DIM);
		row(118, "MENU DONE", COLOR_ACCENT);
		return;
	}

	/* where 1 sends: the selected side's transmit frequency */
	{
		const Vfo_t *v = APP_Vfo();
		o = put(M.buf, M.mode == ON_AIR ? "SENDING " : "SEND ON ");
		*o++ = APP_Side();
		*o++ = ' ';
		UI_FormatFreq(o, v->tx_freq ? v->tx_freq : v->freq);
	}
	row(SEND_Y, M.buf, M.mode == ON_AIR ? COLOR_TX : COLOR_ACCENT);
	if (M.show_group || (M.mode == PLAYING && M.snd.text == M.group)) {
		o = put(M.buf, "PRACTICE: ");
		put(o, M.show_group ? M.group : "?????");
	} else
		put(M.buf, M.text[0] ? M.text : "(NO MESSAGE)");
	row(SEND_Y + 10, M.buf, COLOR_TEXT);
	if (M.why)
		row(SEND_Y + 20, M.why, COLOR_WARN);
	else {
		o = put(M.buf, "SPEED ");
		o = APPS_PutInt(o, M.wpm);
		put(o, " WPM (UP/DN)");
		row(SEND_Y + 20, M.buf, COLOR_DIM);
	}
	if (M.mode) {
		row(SEND_Y + 30, "", COLOR_DIM);
		row(SEND_Y + 40, "", COLOR_DIM);
		row(118, "ANY KEY STOPS", COLOR_ACCENT);
	} else {
		row(SEND_Y + 30, "MENU TYPE A MESSAGE", COLOR_DIM);
		row(SEND_Y + 40, "1 TRANSMIT IT", COLOR_DIM);
		row(118, "2 PLAY   3 PRACTICE", COLOR_DIM);
	}
}

static void stop(void)
{
	if (M.mode == ON_AIR) {
		RADIO_TxToneOff();
		RADIO_EndTx();
	}
	if (M.mode == PLAYING && M.snd.text == M.group)
		M.show_group = true;
	M.mode = IDLE;
	M.redraw = true;
}

static void send(bool air, const char *what)
{
	M.why = 0;
	if (!what[0])
		return;
	if (air) {
		APP_OwnSide();
		if (!RADIO_StartTx()) {
			M.why = RADIO_TxRefusal();
			if (!M.why)
				M.why = "TX REFUSED";
			return;
		}
		(void)RADIO_TxTone(17, true);    /* the generator on, then silent until an element */
		RADIO_TxToneSilence();
	}
	MORSE_SendStart(&M.snd, what, M.wpm, air ? 300u : 100u);
	M.mode = air ? ON_AIR : PLAYING;
	M.redraw = true;
}

static void practice(void)
{
	static const char SET[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
	M.seed ^= gAppsUptimeMs;
	for (int i = 0; i < 5; i++) {
		M.seed = M.seed * 1103515245u + 12345u;
		M.group[i] = SET[(M.seed >> 16) % (sizeof SET - 1u)];
	}
	M.group[5] = 0;
	M.show_group = false;
	send(false, M.group);
}

static void send_tick(void)
{
	if (M.mode == ON_AIR && RADIO_State() != RADIO_TX) {   /* the time-out timer (or anything else) ended it */
		M.mode = IDLE;
		M.why = "TX ENDED";
		M.redraw = true;
		return;
	}
	switch (MORSE_SendTick(&M.snd, APP_TICK_MS)) {
	case MORSE_ON:
		if (M.mode == ON_AIR)
			(void)RADIO_TxTone(17, true);
		else
			RADIO_Beep(PRACTICE_HZ, M.snd.left);
		break;
	case MORSE_OFF:
		if (M.mode == ON_AIR)
			RADIO_TxToneSilence();
		break;
	case MORSE_DONE:
		stop();
		break;
	default:
		break;
	}
}

static const InputFeature_t *input_feature(void)
{
	const InputFeature_t *f = (const InputFeature_t *)SYS_Feature(SYS_FEATURE_INPUT, INPUT_FEATURE_REV);
	return f && f->size >= (uint16_t)(offsetof(InputFeature_t, release) + sizeof(f->release)) ? f : 0;
}

static const RfFeature_t *rf_feature(void)
{
	const RfFeature_t *f = (const RfFeature_t *)SYS_Feature(SYS_FEATURE_RF, RF_FEATURE_REV);
	return f && f->size >= (uint16_t)(offsetof(RfFeature_t, why) + sizeof(f->why)) ? f : 0;
}

static void enter(void)
{
	if (!M.inited) {                     /* .ram2 is not cleared at start-up */
		put(M.text, "CQ CQ DE N0CALL K");
		M.wpm = 15;
		M.seed = 1;
		M.inited = true;
	}
	if (M.wpm < 5 || M.wpm > 40)
		M.wpm = 15;
	M.in = input_feature();
	M.rf = rf_feature();
	M.cw = false;
	clear();
	MORSE_DecReset(&M.dec);
	M.mode = IDLE;
	M.typing = M.show_group = M.key = false;
	M.why = 0;
	M.group[0] = 0;
	M.redraw = M.full = true;
}

static void leave(void)
{
	if (M.cw) {
		CW_Close();
		M.cw = false;
	}
	stop();
}

static AppsResult_t key(KEY_Code_t k)
{
	if (M.cw) {                          /* the CW screen's keys, EXIT included: it goes back to MORSE */
		if (CW_Key(k) && !CW_Active()) {
			M.cw = false;
			M.full = true;
			MORSE_DecReset(&M.dec);
		}
		return APPS_STAY;
	}
	M.redraw = true;
	if (M.typing) {
		if (TEXT_Key(&M.te, k, gAppsUptimeMs) != TEXT_EDITING)
			M.typing = false;
		return APPS_STAY;
	}
	if (M.mode) {                        /* any key stops it, EXIT too: the next EXIT leaves */
		stop();
		return APPS_STAY;
	}
	if (k == KEY_ACT_EXIT)
		return APPS_EXIT;
	M.why = 0;
	switch (k) {
	case KEY_ACT_MENU:
		TEXT_Start(&M.te, M.text, TEXT_MAX, TEXT_FREE);
		M.typing = true;
		break;
	case KEY_1: send(true, M.text); break;
	case KEY_2: send(false, M.text); break;
	case KEY_3: practice(); break;
	case KEY_5:                      /* CW RADIO: the paddle keyer on the guarded RF table */
		if (!M.in || !M.rf) {
			M.why = "CW RADIO NEEDS A NEWER SYSTEM";
			break;
		}
		M.why = 0;
		if (!CW_Open(M.in, M.rf))
			M.why = "CW RADIO BUSY";
		else {
			M.cw = true;
			M.show_group = false;
		}
		break;
	case KEY_0: clear(); MORSE_DecReset(&M.dec); break;
	case KEY_STAR:
		gMorseSource = gMorseSource == MORSE_SRC_TONE ? MORSE_SRC_CARRIER : MORSE_SRC_TONE;
		MORSE_DecReset(&M.dec);
		break;
	case KEY_4:
		if (gMorseToneLevel > 4u)
			gMorseToneLevel = (uint16_t)(gMorseToneLevel - (gMorseToneLevel / 8u > 1u ? gMorseToneLevel / 8u : 1u));
		break;
	case KEY_6:
		if (gMorseToneLevel < 30000u)
			gMorseToneLevel = (uint16_t)(gMorseToneLevel + (gMorseToneLevel / 8u > 1u ? gMorseToneLevel / 8u : 1u));
		break;
	case KEY_ACT_UP:
		if (M.wpm < 40)
			M.wpm++;
		break;
	case KEY_ACT_DOWN:
		if (M.wpm > 5)
			M.wpm--;
		break;
	default:
		break;
	}
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	bool k;
	char c;

	if (M.cw) {                          /* the CW screen draws and keys itself */
		CW_Tick(full);
		return APPS_STAY;
	}
	if (full)
		M.redraw = M.full = true;
	if (M.mode)
		send_tick();
	k = APP_Vfo() == &gVfo && RADIO_CwKey(gMorseSource == MORSE_SRC_TONE, gMorseToneLevel, &M.raw);
	c = MORSE_DecTick(&M.dec, k, APP_TICK_MS);
	if (c)
		heard(c);
	if ((M.ms = (uint16_t)(M.ms + APP_TICK_MS)) >= 250u) {   /* the level, four times a second */
		M.ms = 0;
		M.key = k;
		draw_key();
	}
	if (k != M.key) {                    /* only its own line: a whole screen would slow the sampling */
		M.key = k;
		draw_key();
	}
	if (M.redraw && (!M.key || M.full || M.typing || M.dec.held)) {   /* the rest between elements */
		M.redraw = false;
		draw();
	}
	return APPS_STAY;
}

static bool busy(void) { return M.mode != IDLE || M.typing || CW_Busy(); }

USER_APP_FULL("MORSE", enter, key, tick, leave, false, false,
	"MENU    TYPE MESSAGE\n1       TRANSMIT IT\n2       PLAY HERE\n3       PRACTICE GROUP\nUP/DN   SEND SPEED\n"
	"*       CARRIER/TONE\n4 6     TONE LEVEL\n5       CW RADIO\n0       CLEAR\nEXIT    LEAVE", busy);

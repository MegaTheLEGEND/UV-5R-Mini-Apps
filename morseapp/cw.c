/* Open-UV5R-Mini: CW RADIO, the MORSE app's PTT-A/PTT-B paddle screen (the owner's 1.0.15-p3 CW build's
 * app/paddle.c, on the app API).
 *
 * 1 selects CW TX: the guarded RF table (app/rf.h, revision 2's RF_MODE_CW) grants this app the channel's
 * calibrated power, and each mark goes through RADIO_CwPrepare/RADIO_CwKeyTx in radio.c: the PA gated, the bias
 * ramped, receive back after every mark. The channel's own band and calibration checks still rule (an erased
 * calibration endpoint, an out-of-band channel and the serial guard all refuse here as they do for voice), and
 * between marks the screen listens in USB/700 Hz. 2 is local practice: the same keyer and sidetone, no transmit.
 *
 * The sidetone is the RF table's: RF_Sidetone plays the MCU's DAC and never the BK4819's generator, whose tone
 * would go out on the carrier. Any refusal stops the run, says why, and waits for both paddles released.
 *
 * Keys: 1 CW TX, 2 LOCAL, 7 IAMBIC A/B, 8 reverse the paddles, UP/DOWN speed 5-40, EXIT back to MORSE.
 * Its state is in .ram2 (.bss is full). */
#include "app/userapp.h"
#include "app/rf.h"
#include "driver/st7735s.h"
#include "ui/helper.h"
#include "ui/screen_main.h"
#include "ui/theme.h"
#include "cw.h"
#include "keyer.h"

#define CONTACT_MS  5u                  /* a contact is this long against the 2 ms tick */
#define ARM_MS      250u
#define PREP_LEAD_MS 12u
#define SERVICE_MS  16u
#define TONE_HZ     700u

typedef struct {
	const InputFeature_t *in;
	const RfFeature_t    *rf;
	Keyer_t   keyer;
	uint8_t   h;                        /* the RF request, 0 when there is none */
	uint32_t  last, changed[2], release;
	uint8_t   raw, stable;
	bool      active, cw, tx, keyed, ready, armed, reverse, redraw, full, fault;
	const char *why;
} Cw_t;
static Cw_t C __attribute__((section(".ram2.morseapp.cw")));

static uint8_t contacts(void)
{
	uint32_t d = C.in ? C.in->down() : 0;
	return (uint8_t)(((d & INPUT_BIT(INPUT_PTT_A)) ? 1u : 0u) | ((d & INPUT_BIT(INPUT_PTT_B)) ? 2u : 0u));
}

static uint8_t swapped(uint8_t m) { return (uint8_t)(((m & 1u) << 1) | ((m & 2u) >> 1)); }

/* Close the grant: key up, the radio back in receive and on the channel it had, the overlay off. */
static void rf_stop(void)
{
	if (C.h) {
		if (C.keyed)
			(void)C.rf->key(C.h, false);
		C.rf->cancel();
		C.rf->release(C.h);             /* receive, the VFO fields back, the overlay off (app/rf.c) */
		C.h = 0;
	}
	C.tx = C.keyed = C.ready = false;
	KEYER_Reset(&C.keyer);              /* also after a refused request: no element is left pending */
}

/* Unqualified cable bytes are not the app's fault: the p3 build's blocked() re-armed by itself after such a
 * stop, and a confirmed session stayed a fault. */
static bool same(const char *a, const char *b)
{
	while (*a && *a == *b) {
		a++;
		b++;
	}
	return *a == *b;
}

static bool link_wait(const char *why) { return why && same(why, "SERIAL WAIT"); }

static void stop(const char *why)
{
	rf_stop();
	C.armed = false;
	C.fault = !link_wait(why);
	C.release = gAppsUptimeMs;
	C.why = why ? why : "CW STOPPED";
	C.redraw = true;
}

/* The request and its session: the channel's frequency, the channel's power, CW. */
/* The refusal text is read before the cleanup: turn the overlay off and why() says OK again. The table returns
 * static strings, so the pointer stays good. */
static bool rf_open(const char **failed)
{
	const Vfo_t *v = APP_Vfo();
	uint8_t h;

	*failed = 0;
	APP_OwnSide();
	if (!C.rf->overlay(RF_OVERLAY_USB)) {
		*failed = C.rf->why();
		return false;
	}
	h = C.rf->request(v->tx_freq ? v->tx_freq : v->freq, RF_POWER_CALIBRATED, RF_MODE_CW, 60000u);
	if (!h) {
		*failed = C.rf->why();
		C.rf->overlay(RF_OVERLAY_OFF);
		return false;
	}
	C.h = h;
	if (!C.rf->session(true)) {
		*failed = C.rf->why();
		C.rf->release(h);
		C.h = 0;
		return false;
	}
	return true;
}

/* Called once a tick: the two contacts, debounced in 5 ms (the core's poll keeps them fresh inside RF waits). */
static void sample(uint32_t now)
{
	uint8_t raw = contacts();
	for (unsigned i = 0; i < 2; i++) {
		uint8_t bit = (uint8_t)(1u << i);
		if ((raw ^ C.raw) & bit)
			C.changed[i] = now;
		if (now - C.changed[i] >= CONTACT_MS)
			C.stable = (uint8_t)((C.stable & (uint8_t)~bit) | (raw & bit));
	}
	C.raw = raw;
}

bool CW_Open(const InputFeature_t *in, const RfFeature_t *rf)
{
	if (C.active || !in || !rf || RADIO_State() == RADIO_TX)
		return false;
	APP_OwnSide();
	C = (Cw_t){0};
	C.in = in;
	C.rf = rf;
	KEYER_Init(&C.keyer, KEYER_DEFAULT_WPM, KEYER_MODE_A);
	C.last = C.release = gAppsUptimeMs;
	C.raw = contacts();
	C.changed[0] = C.changed[1] = C.last;
	C.active = C.redraw = C.full = true;
	C.why = "RELEASE BOTH TO ARM";
	if (!in->claim(INPUT_PTT)) {
		C.why = "PTT CLAIM REFUSED";
		C.fault = true;
	}
	return true;
}

bool CW_Active(void) { return C.active; }
bool CW_Busy(void) { return C.active; }     /* the screen keeps the 2 ms loop: keying and the 5 ms filter */

void CW_Close(void)
{
	if (!C.active)
		return;
	rf_stop();
	if (C.in)
		C.in->release(INPUT_PTT);       /* a held contact must not become voice PTT after EXIT */
	C.active = false;
}

bool CW_Key(KEY_Code_t k)
{
	if (!C.active)
		return false;
	if (k == KEY_ACT_EXIT) {
		CW_Close();
		return true;
	}
	if (k != KEY_1 && k != KEY_2 && k != KEY_7 && k != KEY_8 && k != KEY_ACT_UP && k != KEY_ACT_DOWN)
		return false;                   /* not ours: MORSE does not see it either while this screen is open */
	stop("RELEASE BOTH TO ARM");
	C.fault = false;
	switch (k) {
	case KEY_1:
		C.cw = true;                /* the first mark takes the grant (rf_open in CW_Tick) */
		break;
	case KEY_2: C.cw = false; break;
	case KEY_7:
		(void)KEYER_SetConfig(&C.keyer, C.keyer.wpm,
		                      C.keyer.mode == KEYER_MODE_A ? KEYER_MODE_B : KEYER_MODE_A);
		break;
	case KEY_8: C.reverse = !C.reverse; break;
	case KEY_ACT_UP:
		if (C.keyer.wpm < KEYER_MAX_WPM)
			(void)KEYER_SetConfig(&C.keyer, (uint8_t)(C.keyer.wpm + 1u), (KeyerMode_t)C.keyer.mode);
		break;
	case KEY_ACT_DOWN:
		if (C.keyer.wpm > KEYER_MIN_WPM)
			(void)KEYER_SetConfig(&C.keyer, (uint8_t)(C.keyer.wpm - 1u), (KeyerMode_t)C.keyer.mode);
		break;
	default: break;
	}
	C.why = "RELEASE BOTH TO ARM";
	C.redraw = true;
	return true;
}

void CW_Tick(bool full)
{
	uint32_t now, dt;
	uint8_t mask;
	KeyerEvent_t e;

	if (!C.active)
		return;
	if (full)
		C.redraw = C.full = true;
	now = gAppsUptimeMs;
	dt = now - C.last;
	if (!dt) {
		if (C.redraw && !KEYER_Busy(&C.keyer))
			CW_Draw();
		return;
	}
	C.last = now;
	sample(now);

	if (C.keyed && RADIO_State() != RADIO_TX) {   /* the core ended it: TOT, the ceiling, the link */
		stop("TX ENDED");
		return;
	}
	if (!C.armed) {
		if (C.raw || C.stable)
			C.release = now;
		else if (!C.fault && now - C.release >= ARM_MS) {
			C.armed = true;
			C.why = 0;
			C.redraw = true;
		}
		if (C.redraw && !KEYER_Busy(&C.keyer))
			CW_Draw();
		return;
	}
	/* A late main loop must not stretch an element then replay compressed gaps. The keyer also detects a missed
	 * deadline; this tighter bound catches a stall before its full-dot limit. */
	if (KEYER_RemainingMs(&C.keyer) && dt > SERVICE_MS) {
		stop("TIMING: RELEASE");
		return;
	}
	mask = C.reverse ? swapped(C.stable) : C.stable;
	KEYER_Input(&C.keyer, mask);
	if (C.cw && !C.h && KEYER_Busy(&C.keyer)) {
		const char *why = 0;
		if (!rf_open(&why)) {
			stop(why ? why : "CW RADIO UNAVAILABLE");
			return;
		}
	}
	if (C.cw && C.h && !C.tx && KEYER_Busy(&C.keyer)) {   /* the first mark of a run */
		if (!C.rf->prepare(C.h)) {
			stop(C.rf->why());
			return;
		}
		C.tx = C.ready = true;
		now = C.last = gAppsUptimeMs;  /* an idle keyer ignores the elapsed time: the first mark is full */
		dt = 0;
	}
	/* Spend the preparation inside the gap: count its time once, then let the next mark keep its full length. */
	if (C.cw && C.tx && !C.ready && !KEYER_Tone(&C.keyer) && (C.keyer.paddles | C.keyer.memory) &&
	    KEYER_RemainingMs(&C.keyer) <= dt + PREP_LEAD_MS) {
		uint16_t left = KEYER_RemainingMs(&C.keyer);
		if (!C.rf->prepare(C.h)) {
			stop(C.rf->why());
			return;
		}
		C.ready = true;
		now = gAppsUptimeMs;
		dt += now - C.last;
		C.last = now;
		if (dt > (uint32_t)left + 2u) {
			stop("TIMING: RELEASE");
			return;
		}
	}
	e = KEYER_Tick(&C.keyer, (uint16_t)(dt > 65535u ? 65535u : dt));
	if (e & KEYER_OVERRUN) {
		stop("TIMING: RELEASE");
		return;
	}
	if (e & KEYER_ON) {
		if (C.cw && (!C.tx || !C.ready)) {
			stop("CW NOT READY");
			return;
		}
		if (!C.rf || !C.rf->sidetone(TONE_HZ, KEYER_RemainingMs(&C.keyer))) {
			stop(C.rf->why());              /* CW_Open refuses without the table: never null here */
			return;
		}
		C.last = gAppsUptimeMs;         /* the mark starts here, after admission and audio */
		if (C.cw && !C.rf->key(C.h, true)) {
			stop(C.rf->why());
			return;
		}
		C.keyed = C.cw;
	}
	/* A complete gap starts at the falling edge, and the DAC ring is cleared before RX unmutes (21 ms of
	 * queued sidetone would otherwise cover the listening gap). */
	if (e & KEYER_OFF) {
		if (C.rf)
			C.rf->cancel();
		if (C.keyed) {
			if (!C.rf->key(C.h, false)) {
				stop(C.rf->why());
				return;
			}
			C.keyed = false;
			C.ready = false;
		}
		C.last = gAppsUptimeMs;
	}
	if (!KEYER_Busy(&C.keyer) && C.h) {
		rf_stop();
		C.redraw = true;
	}
	if (C.redraw && !KEYER_Busy(&C.keyer))
		CW_Draw();
}

void CW_Draw(void)
{
	char b[24], *o;

	if (!C.active)
		return;
	C.redraw = false;
	if (C.full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		UI_TitleBar("CW RADIO", C.cw ? "QSK" : "LOCAL");
		C.full = false;
	}
	b[0] = APP_Side();
	b[1] = ' ';
	{
		const Vfo_t *v = APP_Vfo();
		UI_FormatFreq(b + 2, v->tx_freq ? v->tx_freq : v->freq);
	}
	UI_PrintPadded(b, 2, 16, C.cw ? COLOR_TX : COLOR_ACCENT, COLOR_BG, 21);
	UI_PrintPadded(C.reverse ? "PTT-A DAH  PTT-B DIT" : "PTT-A DIT  PTT-B DAH", 2, 30, COLOR_TEXT, COLOR_BG, 21);
	o = APPS_PutInt(b, C.keyer.wpm);
	{
		const char *t = C.keyer.mode == KEYER_MODE_A ? " WPM   IAMBIC A" : " WPM   IAMBIC B";
		while ((*o++ = *t++)) {}
	}
	UI_PrintPadded(b, 2, 44, COLOR_TEXT, COLOR_BG, 21);
	UI_PrintPadded("UP/DN SPEED  7 A/B", 2, 58, COLOR_DIM, COLOR_BG, 21);
	UI_PrintPadded("8 REVERSE PADDLES", 2, 72, COLOR_DIM, COLOR_BG, 21);
	UI_PrintPadded("1 CW TX   2 LOCAL", 2, 86, COLOR_DIM, COLOR_BG, 21);
	UI_PrintPadded(C.why ? C.why : C.cw ? "CW READY" : "LOCAL READY", 2, 100,
	               C.why ? COLOR_WARN : C.cw ? COLOR_TX : COLOR_ACCENT, COLOR_BG, 21);
	UI_PrintPadded(C.fault ? "1/2 RESET  EXIT BACK" : "EXIT BACK", 2, 118, COLOR_DIM, COLOR_BG, 21);
}

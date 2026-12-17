/* CW RADIO owns PTT-A and PTT-B. The RF table supplies the 700 Hz receive overlay, sidetone and guarded CW keying
 * at the selected channel's transmit frequency and power. */
#include "app/userapp.h"
#include "app/rf.h"
#include "driver/st7735s.h"
#include "ui/helper.h"
#include "ui/screen_main.h"
#include "ui/theme.h"
#include "cw.h"
#include "cw_waterfall.h"
#include "keyer.h"

#define CONTACT_MS  5u                  /* a contact is this long against the 2 ms tick */
#define ARM_MS      250u
/* Four NRFB PLL attempts took up to 17.53 ms on the bench. Allow one
 * 2 ms service tick and some margin before the next mark is due. */
#define PREP_LEAD_MS 22u
#define PREP_MAX_MS  24u
#define SERVICE_MS  16u
#define TONE_HZ     700u
#define TUNE_STEP   10u                  /* 100 Hz in VFO mode */

enum { CW_QSK, CW_LOCAL, CW_LISTEN };

typedef struct {
	const InputFeature_t *in;
	const RfFeature_t    *rf;
	Keyer_t   keyer;
	uint8_t   h;                        /* the RF request, 0 when there is none */
	uint32_t  last, changed[2], release, resume_at;
	uint8_t   raw, stable, mode, edge_late;
	bool      active, tx, keyed, ready, armed, reverse, redraw, full, fault, resync, waterfall;
	const char *why;
} Cw_t;
static Cw_t C __attribute__((section(".ram2.morseapp.cw")));

static uint8_t contacts(void)
{
	uint32_t d = C.in ? C.in->down() : 0;
	return (uint8_t)(((d & INPUT_BIT(INPUT_PTT_A)) ? 1u : 0u) | ((d & INPUT_BIT(INPUT_PTT_B)) ? 2u : 0u));
}

static uint8_t swapped(uint8_t m) { return (uint8_t)(((m & 1u) << 1) | ((m & 2u) >> 1)); }

/* Give back the transmit grant. QSK and RX ONLY keep the CW receiver while idle. */
static bool rf_stop(void)
{
	if (C.h) {
		if (C.keyed)
			(void)C.rf->key(C.h, false);
		C.rf->cancel();
		C.rf->release(C.h);             /* receive, the VFO fields back, the overlay off (app/rf.c) */
		C.h = 0;
	}
	C.tx = C.keyed = C.ready = false;
	C.edge_late = 0;
	KEYER_Reset(&C.keyer);              /* also after a refused request: no element is left pending */
	return C.rf->overlay(C.mode == CW_LOCAL || C.waterfall ? RF_OVERLAY_OFF : RF_OVERLAY_USB);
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

static bool stop(const char *why)
{
	bool receive = rf_stop();
	C.armed = C.resync = false;
	C.fault = !receive || !link_wait(why);
	C.last = C.release = SYSTEM_Ms();
	C.why = why ? why : "CW STOPPED";
	C.redraw = true;
	return receive;
}

static bool rearm(void)
{
	if (!stop(C.mode == CW_LISTEN ? "RX ONLY" : "RELEASE BOTH TO ARM")) {
		C.why = C.rf->why();
		return false;
	}
	C.fault = false;
	return true;
}

static void recover_timing(void)
{
	C.rf->cancel();
	if (C.keyed) {
		if (!C.rf->key(C.h, false)) {
			stop(C.rf->why());
			return;
		}
	} else if (C.ready && !rf_stop()) {
		stop(C.rf->why());
		return;
	}
	C.tx = C.keyed = C.ready = false;
	C.edge_late = 0;
	KEYER_Reset(&C.keyer);
	C.last = SYSTEM_Ms();
	C.resume_at = C.last + C.keyer.dot_ms;
	C.resync = true;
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
	if (!in->claim(INPUT_PTT))
		return false;
	APP_OwnSide();
	C = (Cw_t){0};
	C.in = in;
	C.rf = rf;
	KEYER_Init(&C.keyer, KEYER_DEFAULT_WPM, KEYER_MODE_A);
	C.last = C.release = SYSTEM_Ms();
	C.raw = contacts();
	C.changed[0] = C.changed[1] = C.last;
	C.active = C.redraw = C.full = true;
	(void)rearm();                     /* QSK starts with receive, then waits for release to arm */
	return true;
}

bool CW_Active(void) { return C.active; }
bool CW_Busy(void) { return C.active; }     /* the screen keeps the 2 ms loop: keying and the 5 ms filter */

void CW_Close(void)
{
	if (!C.active)
		return;
	if (C.waterfall)
		CW_WaterfallClose();
	C.waterfall = false;
	C.mode = CW_LOCAL;
	(void)rf_stop();
	if (C.in)
		C.in->release(INPUT_PTT);       /* a held contact must not become voice PTT after EXIT */
	C.active = false;
}

static void tune_step(bool up)
{
	if (APP_ChannelMode()) {
		APP_Step(up ? 1 : -1);
	} else {
		uint32_t f = APP_Vfo()->freq;
		f = up ? f + TUNE_STEP : f - TUNE_STEP;
		if (f > FREQ_GAP_LO && f < FREQ_GAP_HI)
			f = up ? FREQ_GAP_HI : FREQ_GAP_LO;
		if (!APP_TuneFreq(f))
			return;
	}
	(void)rearm();
}

bool CW_Key(KEY_Code_t k)
{
	if (!C.active)
		return false;
	if (C.waterfall) {
		AppsResult_t result = CW_WaterfallKey(k);
		if (result == APPS_TUNE || result == APPS_EXIT) {
			CW_WaterfallClose();
			C.waterfall = false;
			if (result == APPS_TUNE)
				(void)APP_TuneFreq(gAppsTune);
			C.full = true;
			(void)rearm();
		}
		return true;
	}
	if (k == KEY_ACT_EXIT) {
		CW_Close();
		return true;
	}
	if (k == KEY_1 || k == KEY_2 || k == KEY_3) {
		C.mode = k == KEY_1 ? CW_QSK : k == KEY_2 ? CW_LOCAL : CW_LISTEN;
		C.full = true;
		(void)rearm();
		return true;
	}
	if (k == KEY_ACT_UP || k == KEY_ACT_DOWN || k == KEY_STAR) {
		if (C.h || KEYER_Busy(&C.keyer) || contacts())
			return true;
		if (k == KEY_STAR) {
			C.waterfall = true;
			if (rearm())
				CW_WaterfallOpen();
			else
				C.waterfall = false;
		} else {
			tune_step(k == KEY_ACT_UP);
		}
		return true;
	}
	if (k != KEY_4 && k != KEY_6 && k != KEY_7 && k != KEY_8)
		return false;
	if (!rearm())
		return true;
	switch (k) {
	case KEY_7:
		(void)KEYER_SetConfig(&C.keyer, C.keyer.wpm,
		                      C.keyer.mode == KEYER_MODE_A ? KEYER_MODE_B : KEYER_MODE_A);
		break;
	case KEY_8: C.reverse = !C.reverse; break;
	case KEY_6:
		if (C.keyer.wpm < KEYER_MAX_WPM)
			(void)KEYER_SetConfig(&C.keyer, (uint8_t)(C.keyer.wpm + 1u), (KeyerMode_t)C.keyer.mode);
		break;
	case KEY_4:
		if (C.keyer.wpm > KEYER_MIN_WPM)
			(void)KEYER_SetConfig(&C.keyer, (uint8_t)(C.keyer.wpm - 1u), (KeyerMode_t)C.keyer.mode);
		break;
	default: break;
	}
	return true;
}

void CW_Tick(bool full)
{
	uint32_t now, dt, late;
	uint16_t remaining;
	uint8_t mask;
	bool qsk, pending;
	KeyerEvent_t e;

	if (!C.active)
		return;
	if (C.waterfall) {
		CW_WaterfallTick(full);
		return;
	}
	if (full)
		C.redraw = C.full = true;
	now = SYSTEM_Ms();
	dt = now - C.last;
	if (!dt) {
		if (C.redraw && !KEYER_Busy(&C.keyer))
			CW_Draw();
		return;
	}
	C.last = now;
	sample(now);
	if (C.mode == CW_LISTEN) {
		if (C.redraw)
			CW_Draw();
		return;
	}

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
	if (C.resync) {
		if ((int32_t)(now - C.resume_at) < 0)
			return;
		C.resync = false;
		C.stable &= C.raw;
		dt = 0;
	}
	remaining = KEYER_RemainingMs(&C.keyer);
	pending = (C.stable | C.keyer.memory | C.keyer.paddles) != 0;
	/* Recover only after an edge was missed. A slow service tick inside a mark can still meet its deadline. */
	if (remaining && dt > SERVICE_MS && dt > (uint32_t)remaining + 2u &&
	    (KEYER_Tone(&C.keyer) || pending)) {
		recover_timing();
		return;
	}
	mask = C.reverse ? swapped(C.stable) : C.stable;
	KEYER_Input(&C.keyer, mask);
	qsk = C.mode == CW_QSK;
	if (qsk && !C.h && KEYER_Busy(&C.keyer)) {
		const char *why = 0;
		if (!rf_open(&why)) {
			stop(why ? why : "CW RADIO UNAVAILABLE");
			return;
		}
	}
	/* gAppsUptimeMs advances only on the next loop. Read the hardware clock
	 * across blocking RF calls so each wait is charged exactly once. */
	if (qsk && C.h && !C.tx && KEYER_Busy(&C.keyer)) {
		if (!C.rf->prepare(C.h)) {
			stop(C.rf->why());
			return;
		}
		C.tx = C.ready = true;
		now = C.last = SYSTEM_Ms();
		dt = 0;                         /* idle acquisition cannot shorten the first mark */
	} else if (qsk && C.tx && !C.ready && !KEYER_Tone(&C.keyer) &&
	           (C.keyer.paddles | C.keyer.memory) && remaining <= dt + PREP_LEAD_MS) {
		/* If a release was seen during the fall, let the contact filter
		 * settle before committing to a repeat. Preserve a memorised tap. */
		bool releasing = !C.raw && C.stable && (!C.keyer.memory || C.keyer.squeezed);
		if (!releasing || dt >= remaining) {
			uint32_t start = SYSTEM_Ms();
			if (!C.rf->prepare(C.h)) {
				stop(C.rf->why());
				return;
			}
			C.ready = true;
			now = SYSTEM_Ms();
			dt += now - C.last;
			C.last = now;
			if (now - start > PREP_MAX_MS) {
				recover_timing();
				return;
			}
			/* If a fresh tap arrived very late, start it once ready. No catch-up
			 * burst, truncated mark or replay of contacts after a genuine stall. */
			if (dt > remaining + 2u)
				dt = remaining;
			sample(now);
			KEYER_Input(&C.keyer, C.reverse ? swapped(C.stable) : C.stable);
		}
	}
	late = remaining && dt > remaining ? dt - remaining : 0;
	e = KEYER_Tick(&C.keyer, (uint16_t)(dt > 65535u ? 65535u : dt));
	if (e & KEYER_OVERRUN) {
		recover_timing();
		return;
	}
	if (e & KEYER_ON) {
		if (qsk && (!C.tx || !C.ready)) {
			stop("CW NOT READY");
			return;
		}
		if (!C.rf || !C.rf->sidetone(TONE_HZ, KEYER_RemainingMs(&C.keyer))) {
			stop(C.rf->why());              /* CW_Open refuses without the table: never null here */
			return;
		}
		C.last = SYSTEM_Ms();         /* mark starts with the rise, after preparation */
		late += C.last - now;
		C.edge_late = late <= 2u ? (uint8_t)late : 0;
		if (qsk && !C.rf->key(C.h, true)) {
			stop(C.rf->why());
			return;
		}
		C.keyed = qsk;
	}
	/* The gap starts at the falling edge, and the DAC ring is cleared before RX unmutes (21 ms of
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
		/* The fall and RX settle already spent part of this gap. Pay back
		 * at most one service tick of rounding, never shorten a mark. */
		late += C.edge_late;
		C.last = now - (late <= 2u ? late : 0u);
		C.edge_late = 0;
	}
	if (!KEYER_Busy(&C.keyer) && C.h) {
		(void)rf_stop();
		C.redraw = true;
	}
	if (C.redraw && !KEYER_Busy(&C.keyer))
		CW_Draw();
}

void CW_Draw(void)
{
	char b[24], *o;
	const Vfo_t *v;

	if (!C.active || C.waterfall)
		return;
	C.redraw = false;
	if (C.full) {
		ST7735S_FillRect(0, 0, LCD_WIDTH, LCD_HEIGHT, COLOR_BG);
		UI_TitleBar("CW RADIO", C.mode == CW_QSK ? "QSK" : C.mode == CW_LOCAL ? "LOCAL" : "RX ONLY");
		C.full = false;
	}
	v = APP_Vfo();
	b[0] = 'R'; b[1] = 'X'; b[2] = ' '; b[3] = APP_Side(); b[4] = ' ';
	UI_FormatFreq(b + 5, v->freq);
	UI_PrintPadded(b, 2, 16, COLOR_ACCENT, COLOR_BG, 21);
	if (C.mode == CW_QSK && !v->rx_only) {
		b[0] = 'T';
		UI_FormatFreq(b + 5, v->tx_freq ? v->tx_freq : v->freq);
		UI_PrintPadded(b, 2, 28, COLOR_TEXT, COLOR_BG, 21);
	} else {
		UI_PrintPadded("TX OFF", 2, 28, COLOR_DIM, COLOR_BG, 21);
	}
	UI_PrintPadded(C.reverse ? "PTT-A DAH  PTT-B DIT" : "PTT-A DIT  PTT-B DAH", 2, 40, COLOR_TEXT, COLOR_BG, 21);
	o = APPS_PutInt(b, C.keyer.wpm);
	{
		const char *t = C.keyer.mode == KEYER_MODE_A ? " WPM   IAMBIC A" : " WPM   IAMBIC B";
		while ((*o++ = *t++)) {}
	}
	UI_PrintPadded(b, 2, 52, COLOR_TEXT, COLOR_BG, 21);
	UI_PrintPadded("UP/DN TUNE   4/6 WPM", 2, 64, COLOR_DIM, COLOR_BG, 21);
	UI_PrintPadded("1 QSK  2 LOCAL  3 RX", 2, 75, COLOR_DIM, COLOR_BG, 21);
	UI_PrintPadded("7 A/B  8 SWAP  * WF", 2, 86, COLOR_DIM, COLOR_BG, 21);
	UI_PrintPadded(C.why ? C.why : C.mode == CW_QSK ? "CW READY" : "LOCAL READY", 2, 100,
	               C.fault ? COLOR_WARN : COLOR_ACCENT, COLOR_BG, 21);
	UI_PrintPadded(C.fault ? "1/2/3 RESET  EXIT" : "EXIT BACK", 2, 118, COLOR_DIM, COLOR_BG, 21);
}

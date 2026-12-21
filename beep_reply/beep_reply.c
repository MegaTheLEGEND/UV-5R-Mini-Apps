/* BEEP REPLY v1.6 - Open UV-5R Mini custom app
 * RF transmit attempt using the same RADIO_StartTx/RADIO_TxTone path
 * as the TONECALL application. Not yet verified on hardware.
 * MENU: manual transmit test; UP/DOWN: 100 ms delay increments.
 * Uses selected VFO frequency. Normal firmware TX offset/channel
 * rules still apply; set SHIFT OFF for simplex RX=TX.
 * Transmit only on frequencies where permitted and identify as required.
 * Vibe coded by Rostislav Persion 2026, seeplusplus@gmail.com
 */

#include "app/userapp.h"
#define APP_VERSION "1.6"
#define APP_WARN "Experimental. Not tried on a radio. It transmits a tone on the current frequency after any signal it receives."
#define DELAY_MIN 100u
#define DELAY_MAX 5000u
#define DELAY_STEP 100u
#define TX_LEAD 150u
#define TONE_MS 1000u
#define RX_MIN_MS 150u
#define COOLDOWN_MS 5000u
#define RF_TONE_2100 20u /* Closest documented RF TX preset to 2000 Hz. */

typedef enum { IDLE, RX_STARTED, WAIT_REPLY, TX_LEAD_IN, TX_TONE, COOLDOWN } Phase;
static Phase phase;
static uint32_t stamp;
static uint32_t call_start;
static uint16_t delay_ms;
static bool redraw;
static const char *message;

static void detach_tx(void)
{
    if (phase == TX_TONE)
        (void)RADIO_TxTone(RF_TONE_2100, false);
    if (phase == TX_TONE || phase == TX_LEAD_IN)
        RADIO_EndTx();
}

static void cooldown(const char *reason)
{
    detach_tx();
    phase = COOLDOWN;
    stamp = gAppsUptimeMs;
    message = reason;
    redraw = true;
}

static void begin_tx(void)
{
    /* The normal firmware TX path respects TX locks and calibration. */
    if (RADIO_State() == RADIO_TX) {
        message = "RADIO ALREADY TX";
        phase = IDLE;
    } else if (!APP_TuneFreq(APP_Vfo()->freq)) {
        message = "TUNE REFUSED";
        phase = IDLE;
    } else if (RADIO_StartTx()) {
        phase = TX_LEAD_IN;
        stamp = gAppsUptimeMs;
        message = "TX KEYED";
    } else {
        const char *why = RADIO_TxRefusal();
        message = why ? why : "TX REFUSED";
        phase = IDLE;
    }
    redraw = true;
}

static void enter(void)
{
    delay_ms = 500;
    phase = IDLE;
    stamp = call_start = 0;
    message = "LISTENING";
    redraw = true;
}

static void leave(void)
{
    detach_tx();
}

static AppsResult_t key(KEY_Code_t k)
{
    if (k == KEY_ACT_EXIT) {
        detach_tx();
        return APPS_EXIT;
    }
    if (k == KEY_ACT_UP && delay_ms < DELAY_MAX) {
        delay_ms += DELAY_STEP;
        if (phase == WAIT_REPLY) stamp = gAppsUptimeMs;
        redraw = true;
    } else if (k == KEY_ACT_DOWN && delay_ms > DELAY_MIN) {
        delay_ms -= DELAY_STEP;
        if (phase == WAIT_REPLY) stamp = gAppsUptimeMs;
        redraw = true;
    } else if (k == KEY_ACT_MENU &&
               (phase == IDLE || phase == WAIT_REPLY)) {
        /* A deliberate test, not a local speaker beep. */
        if (!RADIO_Carrier()) begin_tx();
    }
    return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
    uint32_t now = gAppsUptimeMs;
    bool rx = RADIO_Carrier();
    switch (phase) {
    case IDLE:
        if (rx && RADIO_State() != RADIO_TX) {
            call_start = now;
            phase = RX_STARTED;
            message = "RECEIVING";
            redraw = true;
        }
        break;
    case RX_STARTED:
        if (!rx) {
            if ((uint32_t)(now - call_start) >= RX_MIN_MS) {
                phase = WAIT_REPLY;
                stamp = now;
                message = "REPLY PENDING";
            } else {
                phase = IDLE;
                message = "LISTENING";
            }
            redraw = true;
        }
        break;
    case WAIT_REPLY:
        if (rx) {
            phase = RX_STARTED;
            call_start = now;
            message = "RECEIVING";
            redraw = true;
        } else if ((uint32_t)(now - stamp) >= delay_ms) {
            begin_tx();
        }
        break;
    case TX_LEAD_IN:
        if (RADIO_State() != RADIO_TX) {
            cooldown("TX DROPPED");
        } else if ((uint32_t)(now - stamp) >= TX_LEAD) {
            /* True RF tone API instead of RADIO_Beep (speaker only). */
            (void)RADIO_TxTone(RF_TONE_2100, true);
            phase = TX_TONE;
            stamp = now;
            message = "TX TONE ACTIVE";
            redraw = true;
        }
        break;
    case TX_TONE:
        if (RADIO_State() != RADIO_TX)
            cooldown("TX INTERRUPTED");
        else if ((uint32_t)(now - stamp) >= TONE_MS)
            cooldown("TX FINISHED");
        break;
    case COOLDOWN:
        if ((uint32_t)(now - stamp) >= COOLDOWN_MS) {
            phase = rx ? RX_STARTED : IDLE;
            call_start = now;
            message = rx ? "RECEIVING" : "LISTENING";
            redraw = true;
        }
        break;
    }
    if (full || redraw) {
        char label[22];
        char freq[12];
        APPS_FormatMhz(freq, APP_Vfo()->freq);
        char *out = Put(label, "DELAY ");
        out = PutInt(out, delay_ms);
        Put(out, " MS");
        Clear("BEEP REPLY", "1.6");
        Print(2, message, COLOR_TEXT);
        Print(3, freq, COLOR_ACCENT);
        Print(4, label, COLOR_INFO);
        Print(5, "UP/DN: SET DELAY", COLOR_DIM);
        Print(6, "TX TONE 2100 HZ", COLOR_INFO);
        Print(7, "FOR 1 SECOND", COLOR_INFO);
        Print(8, "MENU: TEST RF TX", COLOR_WARN);
        Print(9, "EXIT: STOP", COLOR_DIM);
        redraw = false;
    }
    return APPS_STAY;
}
USER_APP("BEEP REPLY", enter, key, tick, leave,
         "UP/DN  DELAY +/-100MS\n"
         "MENU  MANUAL TX TEST\n"
         "EXIT  STOP AND LEAVE");

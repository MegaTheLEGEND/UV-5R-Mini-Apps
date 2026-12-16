/* Open-UV5R-Mini: RNS TNC — a KISS modem for Reticulum. Proposal and green
 * light: MegaTheLEGEND/UV-5R-Mini-Apps issue #16 ("[PROPOSAL] RNS-TNC app").
 *
 * A PC or phone runs RNS (Sideband) and speaks standard KISS over the programming
 * cable (app/serial.h: 115200 8N1, the SerialFeature_t session, SERIAL_RING bytes
 * of buffering). This app moves frames between that cable and the air:
 *
 *   TX   KISS data frame -> CRC-16 FCS appended (local ax25_fcs) -> 40 ms quiet
 *        on the cable -> CSMA (RADIO_Carrier + persistence/slottime) ->
 *        RADIO_TxRefusal gate -> RADIO_StartTx + RADIO_SendAfsk (Bell 202
 *        1200/2200 through the BK4819 tone generator, like APRS) + RADIO_EndTx.
 *   RX   FSKRX_Poll (the BK4819 packet modem, FCS already checked) ->
 *        KISS-escaped -> SerialFeature write to the host.
 *
 * Design notes:
 *   - Frames ride raw (no AX.25 header): AX25_RxBit validates only the HDLC
 *     framing, a minimum length (AX25_MIN_FRAME, 18 B) and the FCS (ax25.c,
 *     AX25_RxBit) — it does not parse addresses — so a raw RNS packet (>= 18 B)
 *     round-trips fine. The RX modem's FIFO is FSKRX_LEN (250) bytes after the
 *     sync word, so payload + FCS must stay inside it with bit-stuffing
 *     headroom: the KISS payload is capped at PAYLOAD_MAX (224 B), air frame
 *     <= 226 B. The host's interface declares RNS MTU 224 (RNS's absolute
 *     minimum is 219, Reticulum.py:93).
 *   - The app API does not export the core's SERIAL_* functions, AX25_Fcs or
 *     APP_TxRefusal (only names in src/module/modules.def are linked into an
 *     app): the cable is the SerialFeature_t table (SYS_FEATURE_SERIAL), the
 *     FCS is local, and the radio's own refusal is RADIO_TxRefusal()/
 *     RADIO_StartTx(). SERIALGUARD's 40 ms quiet after the last cable byte is
 *     waited by the app itself; programming/update still take the cable first
 *     (the serial claim ends), and a refused key is counted in DEN and
 *     answered with READY so the host never stalls.
 *   - Nothing is written to flash while the modem runs: the 1-byte RX-mode
 *     setting is stored only when the user changes it. TXDELAY/P/SLOTTIME/
 *     TXTAIL arrive from the host as KISS commands at connect time, like on
 *     any TNC.
 *   - Flow control (Reticulum's KISS READY, 0x0F, with the 0x01 parameter byte
 *     the stock host needs): one frame in flight. The app answers READY when a
 *     frame has been transmitted or dropped, so the ring never overflows as
 *     long as the host paces its writes (the reference interface in host/
 *     sends <= 192 bytes per 20 ms).
 *   - Foreground only: a background app has no serial session, so the modem
 *     runs while the app is open. Tune the radio to an amateur packet
 *     frequency first; the app uses the current VFO. leave() shuts the modem
 *     down and background ticks do nothing (see s_open).
 */

#include "app/userapp.h"
#include "radio/ax25.h"
#include "radio/fskrx.h"

#define APP_VERSION "0.2"

/* ------------------------------------------------------------------ KISS */
#define KISS_FEND     0xC0u
#define KISS_FESC     0xDBu
#define KISS_TFEND    0xDCu
#define KISS_TFESC    0xDDu

#define KISS_DATA     0x00u
#define KISS_TXDELAY  0x01u        /* 10 ms units */
#define KISS_P        0x02u        /* 0..255, 255 = transmit whenever free */
#define KISS_SLOTTIME 0x03u        /* 10 ms units */
#define KISS_TXTAIL   0x04u        /* 10 ms units; the tail itself is RADIO_SendAfsk's */
#define KISS_READY    0x0Fu        /* Reticulum flow control */

#define FRAME_MAX     AX25_MAX_FRAME          /* an air frame fits in here */
#define PAYLOAD_MAX   224u                    /* KISS payload cap: payload + FCS <= 226
                                                 must fit FSKRX_LEN (250) with stuffing
                                                 headroom; >= RNS's minimum MTU (219) */
#define ESC_MAX       36u                     /* escape scratch, see kiss_send */
#define READ_MAX      64u
#define DRAIN_MAX     8u                      /* read chunks per tick, ring catches up */
#define PRE_MAX       150u                    /* ~1 s of preamble flags at most */
#define RX_POLL_MAX   2u                      /* frames taken from FSKRX per tick */

#define MODE_KEY      0x524E5331u             /* "RNS1", the kept RX mode */

static const char *const MODE_NAME[2] = { "1200/1800", "1200/2400" };

#define C_WHITE       0xFFFFu
#define C_GRAY        0x8C71u
#define C_RED         0xF800u

/* ------------------------------------------------------------- state (RAM) */
static uint8_t  s_frame[FRAME_MAX];      /* accepted KISS payload, FCS appended */
static uint8_t  s_esc[ESC_MAX];          /* escape scratch for writes to host */
static uint16_t s_len;                   /* air length incl FCS, while s_air */
static bool     s_air;                   /* a frame is queued for the air */
static uint32_t s_next_check;            /* the next CSMA slot to test */

static uint8_t  s_rxmode;                /* 0: 1200/1800, 1: 1200/2400 */

/* KISS parameters, set by the host (defaults until then) */
static uint16_t s_txdelay_ms;
static uint8_t  s_persist;
static uint16_t s_slot_ms;
static uint16_t s_txtail_ms;             /* accepted and shown; tail is SendAfsk's */

/* KISS parser */
static bool     s_inframe, s_gotcmd, s_escd, s_over, s_skip;
static uint8_t  s_cmd, s_param;
static uint16_t s_pos;

/* link and counters */
static const SerialFeature_t *s_ser;     /* system's serial session, 0 when absent */
static const char *s_why;                /* why the last frame was refused, on the screen */
static bool     s_open, s_claimed, s_redraw;
static uint32_t s_last_rx;               /* gAppsUptimeMs of the last cable byte seen */
static uint32_t s_rx, s_in, s_airframes, s_drops, s_denied, s_wfail;

/* --------------------------------------------------------------- helpers */
static const SerialFeature_t *serial(void)
{
    const SerialFeature_t *f = (const SerialFeature_t *)SYS_Feature(SYS_FEATURE_SERIAL, SERIAL_FEATURE_REV);
    const uint16_t need = (uint16_t)(offsetof(SerialFeature_t, release) + sizeof(f->release));

    return f && f->size >= need ? f : 0;
}

/* CRC-16/X.25, low byte first on the air: the core's AX25_Fcs is not in the
 * app API, and AX25_RxBit accepts any >= AX25_MIN_FRAME payload with this FCS. */
static uint16_t ax25_fcs(const uint8_t *p, unsigned n)
{
    uint16_t crc = 0xFFFFu;

    while (n--) {
        crc ^= *p++;
        for (int k = 0; k < 8; k++)
            crc = (crc & 1u) ? (uint16_t)((crc >> 1) ^ 0x8408u) : (uint16_t)(crc >> 1);
    }
    return (uint16_t)~crc;
}
static char *put_str(char *o, const char *s)
{
    while (*s)
        *o++ = *s++;
    *o = 0;
    return o;
}

static char *put_u32(char *o, uint32_t v, unsigned digits)
{
    unsigned d;
    for (d = digits; d; d--) {
        o[d - 1] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    o += digits;
    *o = 0;
    return o;
}

static const StorageFeature_t *store(void)
{
    const StorageFeature_t *st = (const StorageFeature_t *)SYS_Feature(SYS_FEATURE_STORE, APPDATA_FEATURE_REV);
    return st && st->size >= sizeof *st ? st : 0;
}

/* --------------------------------------------------------- KISS to host */
static void out_write(const uint8_t *b, unsigned n)
{
    if (!s_ser || s_ser->write(b, (uint16_t)n) != n)
        s_wfail++;
}

static void kiss_ready(void)
{
    /* FEND 0x0F 0x01 FEND: the stock host's read loop acts on the byte after
     * the READY command (KISSInterface.py:336), so the parameter is required */
    const uint8_t b[4] = { KISS_FEND, KISS_READY, 0x01u, KISS_FEND };
    out_write(b, 4u);
}

static void kiss_send(const uint8_t *d, unsigned n)
{
    unsigned k = 0, i;
    s_esc[k++] = KISS_FEND;
    s_esc[k++] = KISS_DATA;
    for (i = 0; i < n; i++) {
        uint8_t c = d[i];
        if (c == KISS_FEND) {
            s_esc[k++] = KISS_FESC;
            s_esc[k++] = KISS_TFEND;
        } else if (c == KISS_FESC) {
            s_esc[k++] = KISS_FESC;
            s_esc[k++] = KISS_TFESC;
        } else
            s_esc[k++] = c;
        /* flush before the scratch could take another 2-byte escape */
        if (k >= ESC_MAX - 2u)
            out_write(s_esc, k), k = 0;
    }
    s_esc[k++] = KISS_FEND;
    out_write(s_esc, k);
}

/* --------------------------------------------------------- KISS from host */
static void air_send(void)
{
    unsigned pre = ((uint32_t)s_txdelay_ms * 3u + 19u) / 20u;  /* 1 flag = 6.67 ms */
    bool ok;
    if (pre < 8u)
        pre = 8u;
    if (pre > PRE_MAX)
        pre = PRE_MAX;
    s_why = RADIO_TxRefusal();           /* band/TX lock/calibration/RX mode */
    if (s_why) {                         /* refuse this frame, keep the host moving */
        s_air = false;
        s_denied++;
        kiss_ready();
        s_redraw = true;
        return;
    }
    FSKRX_Stop();                        /* half duplex: modem off while we transmit */
    ok = RADIO_StartTx();
    if (ok) {
        ok = RADIO_SendAfsk(s_frame, s_len, pre);
        if (!ok)
            s_why = "SEND FAIL";
        RADIO_EndTx();
    } else
        s_why = "START REFUSED";
    FSKRX_Start(s_rxmode);
    s_air = false;
    if (ok) {
        s_airframes++;
        s_why = 0;
    } else
        s_denied++;
    kiss_ready();                        /* the host may send the next frame */
    s_redraw = true;
}

static void csma(void)
{
    uint32_t now = gAppsUptimeMs;
    if ((int32_t)(now - s_next_check) < 0)
        return;
    if ((uint32_t)(now - s_last_rx) < 40u) {  /* SERIALGUARD's 40 ms quiet: wait
                                                * out cable traffic before keying */
        s_next_check = now + 20u;
        return;
    }
    if (RADIO_Carrier()) {
        s_next_check = now + (uint32_t)s_slot_ms;
        return;
    }
    if (s_persist >= 255u || (uint32_t)Random(256) < (uint32_t)s_persist)
        air_send();
    else
        s_next_check = now + (uint32_t)s_slot_ms;
}

static void frame_end(void)
{
    if (!s_gotcmd)
        return;                          /* empty frame */
    if (s_cmd != KISS_DATA) {
        if (s_pos == 1u) {
            uint8_t v = s_param;
            switch (s_cmd) {
                case KISS_TXDELAY:  s_txdelay_ms = (uint16_t)v * 10u; break;
                case KISS_P:        s_persist    = v;                  break;
                case KISS_SLOTTIME: s_slot_ms    = (uint16_t)v * 10u; break;
                case KISS_TXTAIL:   s_txtail_ms  = (uint16_t)v * 10u; break;
                default: break;      /* READY probe, FULLDUPLEX, SETHARDWARE: ignored */
            }
            s_redraw = true;
        }
        return;
    }
    /* a data frame */
    s_in++;
    if (s_skip || s_over || s_pos == 0u) {
        s_drops++;
        kiss_ready();                    /* never leave the host waiting on a drop */
        s_redraw = true;
        return;
    }
    {
        uint16_t f = ax25_fcs(s_frame, s_pos);
        s_frame[s_pos++] = (uint8_t)f;
        s_frame[s_pos++] = (uint8_t)(f >> 8u);
    }
    s_len = s_pos;
    s_air = true;
    s_next_check = gAppsUptimeMs;        /* CSMA starts on the next tick */
}

static void kiss_byte(uint8_t b)
{
    if (b == KISS_FEND) {
        if (s_inframe)
            frame_end();
        s_inframe = true;
        s_gotcmd = false;
        s_escd = false;
        s_over = false;
        s_skip = false;
        s_pos = 0;
        return;
    }
    if (!s_inframe)
        return;                          /* garbage between frames */
    if (!s_gotcmd) {
        s_cmd = b & 0x0Fu;               /* low nibble is the command, high the port */
        s_gotcmd = true;
        s_skip = s_cmd == KISS_DATA && s_air;   /* one frame in flight: skip it */
        return;
    }
    if (s_skip)
        return;
    if (b == KISS_FESC) {
        s_escd = true;
        return;
    }
    if (s_escd) {
        if (b == KISS_TFEND)
            b = KISS_FEND;
        else if (b == KISS_TFESC)
            b = KISS_FESC;
        s_escd = false;
    }
    if (s_cmd == KISS_DATA) {
        if (s_pos >= PAYLOAD_MAX)        /* room for the FCS and the RX modem's
                                          * FIFO stays (see PAYLOAD_MAX) */
            s_over = true;
        else
            s_frame[s_pos++] = b;
    } else if (s_pos == 0u) {            /* parameter commands carry one byte */
        s_param = b;
        s_pos = 1u;
    }
}

/* ------------------------------------------------------------------ UI */
static void draw(void)
{
    char b[24];
    char *o;
    Clear("RNS TNC", !s_ser ? "NO SERIAL" : s_claimed ? "LINK" : "NO LINK");

    o = put_str(b, MODE_NAME[s_rxmode & 1u]);
    Print(1, b, C_WHITE);

    o = put_str(b, "TD");
    o = put_u32(o, s_txdelay_ms, 3);
    o = put_str(o, " P");
    o = put_u32(o, s_persist, 3);
    o = put_str(o, " SL");
    o = put_u32(o, s_slot_ms, 4);
    o = put_str(o, " T");
    o = put_u32(o, s_txtail_ms, 3);
    Print(2, b, C_GRAY);

    o = put_str(b, s_air ? "CSMA WAIT" : "IDLE");
    Print(3, b, s_air ? C_GRAY : C_WHITE);

    o = put_str(b, "RX ");
    o = put_u32(o, s_rx, 6);
    Print(4, b, C_WHITE);

    o = put_str(b, "IN ");
    o = put_u32(o, s_in, 6);
    Print(5, b, C_WHITE);

    o = put_str(b, "AIR ");
    o = put_u32(o, s_airframes, 6);
    Print(6, b, C_WHITE);

    o = put_str(b, "DRP ");
    o = put_u32(o, s_drops, 4);
    o = put_str(o, " DEN ");
    o = put_u32(o, s_denied, 4);
    Print(7, b, s_denied ? C_RED : C_WHITE);

    o = put_str(b, "WFAIL ");
    o = put_u32(o, s_wfail, 5);
    Print(8, b, s_wfail ? C_RED : C_GRAY);

    Print(9, s_why ? s_why : "", s_why ? C_RED : C_GRAY);
}

/* ------------------------------------------------------------ app hooks */
static void enter(void)
{
    const StorageFeature_t *st = store();
    uint8_t m = 0;

    s_open = true;
    s_air = false;
    s_len = 0;
    s_next_check = 0;
    s_inframe = false;
    s_gotcmd = false;
    s_escd = false;
    s_over = false;
    s_skip = false;
    s_pos = 0;
    s_cmd = 0;
    s_txdelay_ms = 300u;
    s_persist = 63u;
    s_slot_ms = 300u;
    s_txtail_ms = 30u;
    s_rx = 0;
    s_in = 0;
    s_airframes = 0;
    s_drops = 0;
    s_denied = 0;
    s_wfail = 0;
    s_why = 0;
    s_rxmode = 0;
    if (st && st->load(MODE_KEY, &m, 1) == 1)
        s_rxmode = m & 1u;
    s_ser = serial();
    s_last_rx = gAppsUptimeMs - 40u;     /* quiet before the first frame */
    s_claimed = s_ser && s_ser->claim();
    FSKRX_Start(s_rxmode);
    s_redraw = true;
}

static void leave(void)
{
    /* the app may keep ticking in the background: stay inert and give the
     * radio back (a background app has no serial session anyway) */
    s_open = false;
    if (s_ser)
        s_ser->release();
    s_ser = 0;
    s_claimed = false;
    FSKRX_Stop();
}

static AppsResult_t key(KEY_Code_t k)
{
    switch (k) {
        case KEY_EXIT:
            return APPS_EXIT;
        case KEY_STAR: {
            const StorageFeature_t *st = store();
            s_rxmode = (uint8_t)(s_rxmode ^ 1u);
            FSKRX_Start(s_rxmode);
            if (st)                      /* the only flash write: on user action */
                st->save(MODE_KEY, &s_rxmode, 1);
            s_redraw = true;
            break;
        }
        case KEY_5:
            kiss_ready();                /* resync a stalled host by hand */
            break;
        case KEY_0:
            s_rx = 0;
            s_in = 0;
            s_airframes = 0;
            s_drops = 0;
            s_denied = 0;
            s_wfail = 0;
            s_redraw = true;
            break;
        default:
            break;
    }
    return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
    uint8_t rb[READ_MAX];
    unsigned round, k;

    if (!s_open)
        return APPS_STAY;
    if (full || s_redraw) {
        draw();
        s_redraw = false;
    }
    if (!s_claimed)
        s_claimed = s_ser && s_ser->claim();   /* e.g. after a busy link clears */
    if (!s_claimed)
        return APPS_STAY;

    for (round = 0; round < DRAIN_MAX; round++) {
        uint16_t n = s_ser->read(rb, (uint16_t)sizeof rb), i;
        if (n == 0u)
            break;
        s_last_rx = gAppsUptimeMs;
        for (i = 0; i < n; i++)
            kiss_byte(rb[i]);
    }

    if (s_air)
        csma();

    for (k = 0; k < RX_POLL_MAX; k++) {
        const uint8_t *f;
        unsigned n = FSKRX_Poll(&f);
        if (n == 0u)
            break;
        s_rx++;
        kiss_send(f, n);
        s_redraw = true;
    }
    return APPS_STAY;
}

USER_APP("RNS TNC", enter, key, tick, leave,
         "HOST RUNS RNS + KISS\n"
         "CABLE 115200 8N1\n"
         "* RX MODE 1800/2400\n"
         "5 SEND READY TO HOST\n"
         "0 RESET COUNTERS\n"
         "EXIT BACK");

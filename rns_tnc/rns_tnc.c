/* Open-UV5R-Mini: RNS TNC — a KISS modem for Reticulum. Proposal and green
 * light: MegaTheLEGEND/UV-5R-Mini-Apps issue #16 ("[PROPOSAL] RNS-TNC app").
 *
 * A PC or phone runs RNS (Sideband) and speaks standard KISS over the programming
 * cable (app/serial.h: 115200 8N1, the SerialFeature_t session, SERIAL_RING bytes
 * of buffering) or over the radio's BLE serial link (bt/bt.h: Nordic UART Service,
 * 20-byte notifications). The link is an app option: key 4 swaps cable <-> BLE.
 * This app moves frames between that host link and the air:
 *
 *   TX   KISS data frame -> CRC-16 FCS appended (local ax25_fcs) -> 40 ms quiet
 *        on the cable -> CSMA (RADIO_Carrier + persistence/slottime) ->
 *        RADIO_TxRefusal gate -> RADIO_StartTx + own Bell 202 AFSK keying
 *        (1200/2200 through the BK4819 single-tone generator, see the NRFB
 *        workaround in send_afsk) + RADIO_EndTx.
 *   RX   FSKRX_Poll (the BK4819 packet modem, FCS already checked; mode 0 is
 *        Bell 202 1200/2200 with the TA1JS registers, mode 1 is FFSK
 *        1200/2400) -> KISS-escaped -> host write (cable SerialFeature or
 *        BLE BT_Send).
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
 *   - BLE uses the core's public Bluetooth API (BT_Init/BT_Send/BT_IsConnected,
 *     bt/bt.h), which an app may call without an APP_BT flag. The receive
 *     handler runs in the main loop (BTLE_Tick) and copies into a 256-byte
 *     app ring; the tick feeds kiss_byte. Pair the PC once with the radio's
 *     BLUETOOTH ON (menu) or BT SERIAL's 5 pairing mode; ENABLE_BT_PAIRED_ONLY
 *     is on by default, so a paired host reconnects encrypted.
 *   - Foreground only: a background app has no serial session, so the modem
 *     runs while the app is open. Tune the radio to an amateur packet
 *     frequency first; the app uses the current VFO. leave() shuts the modem
 *     down and background ticks do nothing (see s_open).
 */

#include "app/userapp.h"
#include "app/monitor.h"
#include "bt/bt.h"
#include "driver/bk4819.h"
#include "radio/ax25.h"
#include "radio/fskrx.h"

#define APP_VERSION "0.4"

#define AFSK_MARK_HZ  1200u                   /* Bell 202: mark 1200 Hz, space 2200 Hz */
#define AFSK_SPACE_HZ 2200u

/* ------------------------------------------------------------------ KISS */
#define KISS_FEND     0xC0u
#define KISS_FESC     0xDBu
#define KISS_TFEND    0xDCu
#define KISS_TFESC    0xDDu

#define KISS_DATA     0x00u
#define KISS_TXDELAY  0x01u        /* 10 ms units */
#define KISS_P        0x02u        /* 0..255, 255 = transmit whenever free */
#define KISS_SLOTTIME 0x03u        /* 10 ms units */
#define KISS_TXTAIL   0x04u        /* 10 ms units; the tail itself is send_afsk's */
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

#define BT_RING       256u                    /* BLE receive ring, one KISS frame
                                                 with escaping fits (host paces) */
#define MODE_KEY      0x524E5331u             /* "RNS1", bit0 RX mode, bit1 BLE */

/* Mode 0 is the BK4819 FSKRX Bell 202 set-up (REG_58 0x3FC3, 1200/2200 Hz);
 * mode 1 is the alternate FFSK 1200/2400 set-up. */
static const char *const MODE_NAME[2] = { "1200/2200", "1200/2400" };

#define C_WHITE       0xFFFFu
#define C_GRAY        0x8C71u
#define C_RED         0xF800u
#define C_INFO        0x7E5Fu                    /* theme INFO (120,200,255) */
#define C_RX          0x06EAu                    /* theme RX (0,220,80) */
#define C_TX          0xF945u                    /* theme TX (255,40,40) */

/* ------------------------------------------------------------- state (RAM) */
static uint8_t  s_frame[FRAME_MAX];      /* accepted KISS payload, FCS appended */
static uint8_t  s_esc[ESC_MAX];          /* escape scratch for writes to host */
static uint16_t s_len;                   /* air length incl FCS, while s_air */
static bool     s_air;                   /* a frame is queued for the air */
static uint32_t s_next_check;            /* the next CSMA slot to test */

static uint8_t  s_rxmode;                /* 0: Bell 202 1200/2200, 1: FFSK 1200/2400 */

/* KISS parameters, set by the host (defaults until then) */
static uint16_t s_txdelay_ms;
static uint8_t  s_persist;
static uint16_t s_slot_ms;
static uint16_t s_txtail_ms;             /* accepted and shown; tail is send_afsk's */

/* KISS parser */
static bool     s_inframe, s_gotcmd, s_escd, s_over, s_skip;
static uint8_t  s_cmd, s_param;
static uint16_t s_pos;

/* link and counters */
static const SerialFeature_t *s_ser;     /* system's serial session, 0 when absent */
static const char *s_why;                /* why the last frame was refused, on the screen */
static bool     s_open, s_claimed, s_redraw;
static uint8_t  s_link_seen = 0xFFu;     /* last link state drawn (title/status row) */
static uint32_t s_last_rx;               /* gAppsUptimeMs of the last cable byte seen */
static uint32_t s_rx, s_in, s_airframes, s_drops, s_denied, s_wfail;

/* host link: cable (SerialFeature) or BLE NUS (BT_Init/BT_Send) */
static bool     s_bt;
static uint8_t  s_btrx[BT_RING];         /* bytes from the BLE receive handler */
static volatile uint16_t s_bthead, s_bttail;
static volatile bool s_btover;           /* ring overflow: resync at the next FEND */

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

static void save_mode(void)
{
    const StorageFeature_t *st = store();
    uint8_t m = (uint8_t)((s_rxmode & 1u) | (s_bt ? 2u : 0u));

    if (st)                              /* the only flash write: on user action */
        st->save(MODE_KEY, &m, 1);
}

static void kiss_reset(void)
{
    s_inframe = false;
    s_gotcmd = false;
    s_escd = false;
    s_over = false;
    s_skip = false;
    s_pos = 0;
    s_cmd = 0;
    s_param = 0;
}

/* BLE receive handler (bt/bt.h): called from BTLE_Tick in the main loop.
 * Only copies bytes; the tick drains the ring into kiss_byte. */
static void bt_rx(const uint8_t *d, uint16_t n)
{
    if (s_btover)
        return;
    for (uint16_t i = 0; i < n; i++) {
        uint16_t h = (uint16_t)((s_bthead + 1u) & (BT_RING - 1u));
        if (h == s_bttail) {
            s_btover = true;
            return;
        }
        s_btrx[s_bthead] = d[i];
        s_bthead = h;
    }
}

/* --------------------------------------------------------- KISS to host */
static void out_write(const uint8_t *b, unsigned n)
{
    if (s_bt) {
        if (!BT_IsConnected() || BT_Send(b, (uint16_t)n) != 0)
            s_wfail++;
        return;
    }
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

/* --------------------------------------------------------------- air TX */
/* Workaround for NRFB 1.0.26 (BK4819 0x4829): RADIO_SendAfsk calls
 * BK4819_TxMonitor(true), whose REG_48 = 0xB8A2 write kills the tone
 * modulation on the air (it drops the carrier to an unmodulated state).
 * RADIO_TxTone(17, false) takes the same single-tone TxToneMode path with the
 * monitor off; the Bell 202 bit stream is keyed directly on REG_71/REG_72,
 * using the same pacing and AX.25 HDLC/NRZI rules as the core. */
static uint16_t tone_word(uint16_t hz)
{
    return (uint16_t)(((uint32_t)hz * 1032444u + 50000u) / 100000u);
}

static void air_tx_start(Ax25Tx_t *t, const uint8_t *frame, unsigned len, unsigned pre, unsigned post)
{
    t->p = frame;
    t->n = (uint16_t)len;
    t->i = 0;
    t->pre = (uint16_t)(pre ? pre : 1u);
    t->post = (uint16_t)(post ? post : 1u);
    t->bit = 8;
    t->ones = 0;
    t->flag = t->stuff = t->done = false;
    t->level = true;
}

static int air_tx_next(Ax25Tx_t *t)
{
    int b;

    if (t->stuff) {
        t->stuff = false;
        t->ones = 0;
        b = 0;
    } else {
        if (t->bit >= 8u) {
            if (t->pre) {
                t->pre--;
                t->byte = 0x7Eu;
                t->flag = true;
            } else if (t->i < t->n) {
                t->byte = t->p[t->i++];
                t->flag = false;
            } else if (t->post) {
                t->post--;
                t->byte = 0x7Eu;
                t->flag = true;
            } else {
                t->done = true;
                return -1;
            }
            t->bit = 0;
        }
        b = t->byte >> t->bit++ & 1;
        if (t->flag)
            t->ones = 0;
        else if (b) {
            if (++t->ones == 5u)
                t->stuff = true;
        } else
            t->ones = 0;
    }
    if (!b)
        t->level = !t->level;
    return t->level ? 1 : 0;
}

static bool send_afsk(const uint8_t *frame, unsigned len, unsigned pre)
{
    Ax25Tx_t t;
    const uint16_t mark = tone_word(AFSK_MARK_HZ), space = tone_word(AFSK_SPACE_HZ);
    uint32_t t0, tps = SYSTEM_TicksPerSec(), k = 0;
    int lv;

    if (!RADIO_TxTone(17, false))
        return false;
    air_tx_start(&t, frame, len, pre, 3u);
    t0 = SYSTEM_Raw();
    while ((lv = air_tx_next(&t)) >= 0) {
        BK4819_WriteRegister(BK4819_REG_71, lv ? mark : space);
        BK4819_WriteRegister(BK4819_REG_72, 0);
        k++;
        while (SYSTEM_Raw() - t0 < k * (tps / 8u) / 150u)  /* k / 1200 s */
            ;
        if (!(k & 63u))
            SYSTEM_WatchdogClear();
    }
    RADIO_TxToneOff();
    return true;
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
        ok = send_afsk(s_frame, s_len, pre);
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
#if MON_ENABLE
/* Bench diagnostics over the monitor: "!app stat" shows the BK4819 FSK modem counters. */
static char *put_hex4(char *o, uint16_t v)
{
    static const char d[] = "0123456789ABCDEF";
    *o++ = d[(v >> 12) & 15u];
    *o++ = d[(v >> 8) & 15u];
    *o++ = d[(v >> 4) & 15u];
    *o++ = d[v & 15u];
    return o;
}

static bool mon(const char *a)
{
    char b[120], *o;
    const FskRxStat_t *st = FSKRX_Stat();

    if (a[0] == 's' && a[1] == 't' && a[2] == 'a' && a[3] == 't' && (!a[4] || a[4] == ' ')) {
        o = put_str(b, "@fsk syncs ");
        o = APPS_PutInt(o, st->syncs);
        o = put_str(o, " done ");
        o = APPS_PutInt(o, st->done);
        o = put_str(o, " words ");
        o = APPS_PutInt(o, st->words);
        o = put_str(o, " frames ");
        o = APPS_PutInt(o, st->frames);
        o = put_str(o, " bad ");
        o = APPS_PutInt(o, st->bad);
        o = put_str(o, " order ");
        o = APPS_PutInt(o, st->order == 0xFF ? -1 : st->order);
        MON_Line(b);
        return true;
    }
    if (a[0] == 'r' && a[1] == 'a' && a[2] == 'w' && (!a[3] || a[3] == ' ')) {
        uint16_t w[FSKRX_RAW];
        unsigned n = FSKRX_Raw(w), i;

        for (i = 0; i < n; i += 16u) {
            o = put_str(b, "@fsk raw ");
            for (unsigned k = 0; k < 16u && i + k < n; k++) {
                if (k)
                    *o++ = ' ';
                o = put_hex4(o, w[i + k]);
            }
            *o = 0;
            MON_Line(b);
        }
        return true;
    }
    return false;
}
#endif

/* Reticulum logo, 32x32 one bit per pixel (white ink on the app background),
 * derived from markqvist/Reticulum docs/source/graphics/rns_logo_256.webp.
 * Copyright (c) 2016-2026 Mark Qvist; Reticulum License
 * (https://markqvist.github.io/Reticulum/manual/license.html). */
static const uint8_t RNS_LOGO[32][4] = {
    { 0x00, 0x00, 0x00, 0x00 },
    { 0x00, 0x00, 0x00, 0x00 },
    { 0x00, 0x07, 0xE0, 0x00 },
    { 0x00, 0x3F, 0xFC, 0x00 },
    { 0x00, 0xF0, 0x0F, 0x00 },
    { 0x01, 0xD0, 0x03, 0x80 },
    { 0x03, 0x10, 0x00, 0xC0 },
    { 0x06, 0x00, 0x00, 0x60 },
    { 0x0C, 0x0C, 0x00, 0x30 },
    { 0x0C, 0x0C, 0x00, 0x30 },
    { 0x18, 0x01, 0xD3, 0x98 },
    { 0x18, 0xC1, 0xFD, 0x18 },
    { 0x10, 0xC1, 0xD4, 0x8C },
    { 0x30, 0x00, 0x01, 0x8C },
    { 0x30, 0x04, 0x00, 0x0C },
    { 0x30, 0x0F, 0x00, 0x0C },
    { 0x30, 0x0F, 0x00, 0x0C },
    { 0x30, 0x0C, 0x00, 0x0C },
    { 0x30, 0x00, 0x00, 0x0C },
    { 0x10, 0x00, 0x00, 0x0C },
    { 0x18, 0x00, 0x00, 0x18 },
    { 0x18, 0x00, 0x00, 0x18 },
    { 0x0C, 0x83, 0x0C, 0x38 },
    { 0x0C, 0x07, 0x00, 0x30 },
    { 0x06, 0x0B, 0x70, 0x60 },
    { 0x03, 0x00, 0x70, 0xC0 },
    { 0x0F, 0xC0, 0x23, 0x80 },
    { 0x0C, 0xF0, 0x0F, 0x00 },
    { 0x0C, 0x3F, 0xFE, 0x00 },
    { 0x00, 0x0F, 0xF0, 0x00 },
    { 0x00, 0x00, 0x00, 0x00 },
    { 0x00, 0x00, 0x00, 0x00 },
};

#define LOGO_X 95u
#define LOGO_Y 95u
static void draw_logo(void)
{
    ST7735S_SetWindow(LOGO_X, LOGO_Y, 32u, 32u);
    for (uint8_t row = 0; row < 32u; row++)
        for (uint8_t col = 0; col < 32u; col++)
            ST7735S_PushPixel((RNS_LOGO[row][col >> 3] >> (7u - (col & 7u))) & 1u ? C_INFO : COLOR_BG);
    ST7735S_End();
}

static char *put_dbm(char *o, int dbm)
{
    if (dbm < 0) {
        *o++ = '-';
        dbm = -dbm;
    } else
        *o++ = '+';
    if (dbm > 999)
        dbm = 999;
    *o++ = (char)('0' + dbm / 100);
    *o++ = (char)('0' + dbm / 10 % 10);
    *o++ = (char)('0' + dbm % 10);
    *o = 0;
    return o;
}

static uint8_t link_state(void)
{
    if (s_bt)
        return !BT_IsAvailable() ? 1u : BT_IsConnected() ? 2u : 3u;
    return !s_ser ? 4u : s_claimed ? 5u : 6u;
}

static const char *link_title(void)
{
    if (s_bt) {
        if (!BT_IsAvailable())
            return "NO BLE";
        return BT_IsConnected() ? "BLE OK" : "BLE ...";
    }
    if (!s_ser)
        return "NO SER";
    return s_claimed ? "CABLE" : "NO LINK";
}

static void draw(void)
{
    char b[24], fb[12], *o;
    const FskRxStat_t *st = FSKRX_Stat();
    int dbm = (int)(RADIO_Rssi() / 2u) - 160;
    const char *msg;

    Clear("RNS TNC", link_title());

    APPS_FormatMhz(fb, APP_Vfo()->freq);
    o = put_str(b, fb);
    o = put_str(o, "  RX ");
    o = put_str(o, MODE_NAME[s_rxmode & 1u]);
    Print(0, b, C_WHITE);

    o = put_str(b, s_air ? "CSMA WAIT" : "IDLE");
    o = put_str(o, "  RSSI ");
    o = put_dbm(o, dbm);
    Print(1, b, s_air ? C_GRAY : C_WHITE);

    o = put_str(b, "RX ");
    o = put_u32(o, s_rx, 6);
    o = put_str(o, "  TX ");
    o = put_u32(o, s_airframes, 6);
    Print(2, b, C_WHITE);

    o = put_str(b, "IN ");
    o = put_u32(o, s_in, 6);
    o = put_str(o, "  DRP ");
    o = put_u32(o, s_drops, 4);
    Print(3, b, C_WHITE);

    o = put_str(b, "DEN ");
    o = put_u32(o, s_denied, 4);
    o = put_str(o, " WFAIL ");
    o = put_u32(o, s_wfail, 5);
    Print(4, b, (s_denied || s_wfail) ? C_RED : C_WHITE);

    o = put_str(b, "TD");
    o = put_u32(o, s_txdelay_ms, 3);
    o = put_str(o, " P");
    o = put_u32(o, s_persist, 3);
    o = put_str(o, " SL");
    o = put_u32(o, s_slot_ms, 4);
    o = put_str(o, " T");
    o = put_u32(o, s_txtail_ms, 3);
    Print(5, b, C_GRAY);

    msg = s_why;
    if (!msg && s_bt) {
        if (!BT_IsAvailable())
            msg = "NO BLUETOOTH";
        else if (!BT_IsConnected())
            msg = "PAIR: BLUETOOTH ON";
    }
    Print(6, msg ? msg : "", s_why ? C_RED : C_GRAY);

    /* bottom left: FSKRX counters and a short key hint; the logo is on the right */
    o = put_str(b, "SYNC ");
    o = put_u32(o, st ? st->syncs : 0u, 5);
    UI_PrintString(b, 2, 93, C_GRAY, COLOR_BG, 1);
    o = put_str(b, "BAD ");
    o = put_u32(o, st ? st->bad : 0u, 5);
    UI_PrintString(b, 2, 104, st && st->bad ? C_RED : C_GRAY, COLOR_BG, 1);
    UI_PrintString("4LNK *MODE 5RDY", 2, 115, C_INFO, COLOR_BG, 1);

    draw_logo();
}

/* ------------------------------------------------------------ app hooks */
static void enter(void)
{
    const StorageFeature_t *st = store();
    uint8_t m = 0;

    s_open = true;
#if MON_ENABLE
    gMonApp = mon;
#endif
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
    s_bt = false;
    s_link_seen = 0xFFu;
    if (st && st->load(MODE_KEY, &m, 1) == 1) {
        s_rxmode = m & 1u;
        s_bt = (m & 2u) != 0;
    }
    s_ser = serial();
    s_bthead = s_bttail = 0;
    s_btover = false;
    s_last_rx = gAppsUptimeMs - 40u;     /* quiet before the first frame */
    if (s_bt) {
        s_claimed = false;
        if (BT_IsAvailable())
            BT_Init(bt_rx);
    } else {
        s_claimed = s_ser && s_ser->claim();
    }
    FSKRX_Start(s_rxmode);
    s_redraw = true;
}

static void leave(void)
{
    /* the app may keep ticking in the background: stay inert and give the
     * radio back (a background app has no serial session anyway) */
    s_open = false;
#if MON_ENABLE
    gMonApp = 0;
#endif
    if (s_bt && BT_IsAvailable())
        BT_Init(0);                      /* core restarts the monitor link if BLUETOOTH ON */
    if (s_ser)
        s_ser->release();
    s_ser = 0;
    s_claimed = false;
    s_bt = false;
    FSKRX_Stop();
}

static AppsResult_t key(KEY_Code_t k)
{
    switch (k) {
        case KEY_EXIT:
            return APPS_EXIT;
        case KEY_STAR:
            s_rxmode = (uint8_t)(s_rxmode ^ 1u);
            FSKRX_Start(s_rxmode);
            save_mode();
            s_redraw = true;
            break;
        case KEY_4:                      /* host link: cable <-> BLE */
            s_bthead = s_bttail = 0;
            s_btover = false;
            kiss_reset();
            s_air = false;
            if (s_bt) {
                if (BT_IsAvailable())
                    BT_Init(0);
                s_bt = false;
                s_claimed = s_ser && s_ser->claim();
            } else {
                if (s_ser && s_claimed)
                    s_ser->release();
                s_claimed = false;
                s_bt = true;
                if (BT_IsAvailable())
                    BT_Init(bt_rx);
            }
            save_mode();
            s_redraw = true;
            break;
        case KEY_5:
            if ((s_bt && BT_IsAvailable() && BT_IsConnected()) || (!s_bt && s_claimed))
                kiss_ready();            /* resync a stalled host by hand */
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
    {
        uint8_t ls = link_state();
        if (ls != s_link_seen) {
            s_link_seen = ls;
            s_redraw = true;
        }
    }
    if (full || s_redraw) {
        draw();
        s_redraw = false;
    }
    if (s_bt) {
        if (BT_IsAvailable())
            BT_Init(bt_rx);              /* core's bg_tick may have lent it to the monitor */
        if (!BT_IsConnected()) {
            s_bthead = s_bttail = 0;
            s_btover = false;
            kiss_reset();
            s_air = false;
            return APPS_STAY;
        }
        if (s_btover) {                  /* lost a byte: resync at the next FEND */
            s_bthead = s_bttail = 0;
            s_btover = false;
            kiss_reset();
        } else if (s_bthead != s_bttail) {
            uint16_t guard = BT_RING;
            while (s_bthead != s_bttail && guard--) {
                uint8_t b = s_btrx[s_bttail];
                s_bttail = (uint16_t)((s_bttail + 1u) & (BT_RING - 1u));
                kiss_byte(b);
            }
            s_last_rx = gAppsUptimeMs;
        }
    } else {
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
         "HOST RNS + KISS 224 MTU\n"
         "CABLE 115200 8N1 OR BLE\n"
         "* RX 1200/2200 / 2400\n"
         "4 CABLE <-> BLE LINK\n"
         "5 SEND READY TO HOST\n"
         "0 RESET COUNTERS\n"
         "BLE: PAIR ONCE WITH\n"
         "BLUETOOTH ON (CODE)\n"
         "EXIT BACK");

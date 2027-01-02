#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>


// === aprspos.h ===
/* APRS station, position, bearing and messages from AX.25 frames (1.93-1.97).
 *
 * The firmware's own APRS_Describe / APRS_Distance are not exported to apps, so the app
 * parses frames itself. Positions are kept as signed hundredths of a minute
 * (1/6000 degree): north and east positive. Integer arithmetic only.
 */
#ifndef APRSPOS_H
#define APRSPOS_H

#include <stdint.h>

/* Source callsign and SSID of an AX.25 frame as text ("N0CALL-7", "N0CALL"), capitals.
 * Returns the length, or 0 when the address field is not valid. out holds at least 10 bytes. */
unsigned aprspos_source(const uint8_t *frame, unsigned len, char *out);

/* Position report in the frame: uncompressed (! = / @), compressed, or Mic-E.
 * lat/lon in hundredths of a minute. Returns 1 when a position was found, else 0. */
int aprspos_position(const uint8_t *frame, unsigned len, int32_t *lat, int32_t *lon);

/* Distance between two positions in metres: equirectangular, cosine from a table, integer sqrt. */
uint32_t aprspos_distance_m(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2);

/* 8-point compass bearing from (lat1,lon1) to (lat2,lon2): 0=N, 1=NE, 2=E, 3=SE, 4=S, 5=SW, 6=W, 7=NW. */
unsigned aprspos_bearing(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2);

/* Short compass label for a bearing 0..7 ("N", "NE", ..., "NW"). */
const char *aprspos_bearing_str(unsigned dir);

/* Distance units (1.94): 0 metric, 1 imperial (statute miles), 2 nautical. */
#define APRSPOS_KM 0
#define APRSPOS_MI 1
#define APRSPOS_NM 2

/* units 0: "450M" under 1 km, "22.1KM" from 1 km.
 * units 1: "450FT" under 528 ft (0.1 mi), "13.7MI" with 1 decimal from 528 ft.
 * units 2: feet under 0.1 NM (185.2 m, about 608 ft), "11.9NM" with 1 decimal from 0.1 NM (1 NM = 1852 m).
 * Any other value is treated as metric. out holds at least 12 bytes. Returns the length. */
unsigned aprspos_format_distance(uint32_t m, int units, char *out);

/* Line 5: the source callsign, followed by distance and compass bearing when the frame has a position
 * and own_known is set ("N0CALL-7 22.1KM NE"). out holds at least 22 bytes. Returns the length, 0 if no source. */
unsigned aprspos_dist_bearing(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2, int units, char *out);

unsigned aprspos_line(const uint8_t *frame, unsigned len, int own_known, int32_t own_lat, int32_t own_lon,
		      int units, char *out);

/* Parse an APRS message frame (":ADDRESSEE:text{msgno").
 * Returns 1 for a user message, 2 for an ack/rej frame, 0 if not a valid message.
 * from and to hold at least 10 bytes; msgno holds at least 6 bytes (empty if none). */
int aprspos_msg_parse(const uint8_t *frame, unsigned len, char *from, char *to,
		      char *text, unsigned text_cap, char *msgno, unsigned msgno_cap);

/* 1 if addressee matches own_call: exact match, or base callsign match when addressee has no SSID. */
int aprspos_call_match(const char *addressee, const char *own_call);

/* Build APRS message info payload ":ADDRESSEE:text" (9-char space-padded addressee). Returns length or 0. */
unsigned aprspos_build_msg_info(const char *to, const char *text, uint8_t *out, unsigned max);

/* Build APRS ack info payload ":ADDRESSEE:ack<msgno>". Returns length or 0. */
unsigned aprspos_build_ack_info(const char *to, const char *msgno, uint8_t *out, unsigned max);

/* Build an AX.25 UI frame with FCS (for host tests; the radio app uses firmware AX25_BuildUi). */
unsigned aprspos_build_ui(uint8_t *out, unsigned max, const char *dst, const char *src, const char *path,
			  const uint8_t *info, unsigned info_len);

#endif


// === fcache.h ===
/* Store-and-forward cache for heard AX.25 frames.
 *
 * While no BLE client is subscribed, frames the modem hears are kept here in a small RAM ring
 * and handed to the client, oldest first, once it has connected and subscribed. When the ring
 * is full the oldest frames are dropped to make room. An exact copy of a frame already in the
 * ring that arrives within FCACHE_DUPE_MS is dropped (APRS digipeaters repeat the same packet).
 *
 * Each record is: length (2 bytes, little endian), heard time (4 bytes, gAppsUptimeMs, little
 * endian), then the FCS-less AX.25 frame. No radio and no Bluetooth in here: the app and the host
 * test both call it. Nothing survives a power cycle or leaving the mode.
 */
#ifndef APRS_KISS_FCACHE_H
#define APRS_KISS_FCACHE_H

#include <stdint.h>

#define FCACHE_BYTES   2048u                 /* about 25 typical APRS position frames */
#define FCACHE_HDR     6u
#define FCACHE_DUPE_MS 30000u                /* the usual APRS duplicate window */
#define FCACHE_FRAME_MAX 330u                /* KISS_PAYLOAD_MAX: matches TX/KISS max frame size */

typedef struct {
	uint16_t head;                           /* offset of the oldest record */
	uint16_t used;                           /* bytes in use, records are contiguous modulo FCACHE_BYTES */
	uint16_t count;                          /* records in the ring */
	uint16_t dropped;                        /* oldest records dropped for room */
	uint16_t dupes;                          /* exact duplicates not stored */
	uint8_t  buf[FCACHE_BYTES];
} FCache;

void     fcache_init(FCache *c);
/* Store a heard frame. 0: not stored (too long, or a duplicate), 1: stored. */
int      fcache_put(FCache *c, const uint8_t *frame, unsigned n, uint32_t now_ms);
/* The oldest record: copies the frame into out and returns its length, with its heard time in
 * *t_ms. 0 if the ring is empty or max is too short (that record is then dropped). Does not remove it. */
unsigned fcache_peek(FCache *c, uint8_t *out, unsigned max, uint32_t *t_ms);
/* Remove the oldest record. */
void     fcache_pop(FCache *c);

#endif


// === kiss.h ===
/* Shared KISS definitions for aprs_kiss.c and kiss.c. */
/* KISS (AX.25 TNC) codec for the UV-5R Mini APRS bridge.
 * No radio and no Bluetooth in here: the app and the host test both call it.
 *
 * A data frame on the air is the KISS payload plus the CRC-16/X.25 FCS, low byte
 * first, which is what RADIO_SendAfsk sends and what FSKRX_Poll has already
 * removed on receive. Commands use the low nibble; the port nibble is ignored.
 */
#ifndef APRS_KISS_KISS_H
#define APRS_KISS_KISS_H

#include <stdint.h>

#define KISS_FEND  0xC0u
#define KISS_FESC  0xDBu
#define KISS_TFEND 0xDCu
#define KISS_TFESC 0xDDu

#define KISS_DATA     0x00u
#define KISS_TXDELAY  0x01u
#define KISS_P        0x02u
#define KISS_SLOTTIME 0x03u
#define KISS_TXTAIL   0x04u
#define KISS_FULLDUP  0x05u
#define KISS_SETHW    0x06u
#define KISS_RETURN   0x0Fu

/* AX.25 v2.2 allows up to 330 bytes before FCS (10 addresses + 2-byte control + PID + 256-byte info).
 * TX (RADIO_SendAfsk) supports the full 330-byte payload; stock OpenUV RX (FSKRX_Poll / AX25_RxBit)
 * enforces AX25_MIN_FRAME=18 and AX25_MAX_FRAME=256 (16..254 bytes before FCS). */
#define KISS_PAYLOAD_MAX 330u                              /* bytes before the FCS (full AX.25 v2.2) */
#define KISS_PAYLOAD_MIN 15u                               /* two addresses + control (AX.25 S/U frames) */
#define KISS_AIR_MAX     (KISS_PAYLOAD_MAX + 2u)
#define KISS_AIR_SLOTS   4u
#define KISS_ENCODE_MAX  (KISS_PAYLOAD_MAX * 2u + 3u)

/* Radio-to-client extension, opt-in only: a client that writes SetHardware with the 3-byte payload
 * "AGE" gets, before every frame that was cached while nobody was subscribed, one SetHardware frame
 * C0 06 'A' 'G' 'E' <age in seconds, 16 bits big endian, capped at 65535> C0. The age is how long ago
 * the following data frame was heard. When the cache is empty (at once, if nothing was cached) the
 * client gets one C0 06 'E' 'N' 'D' C0 per subscription. Live frames heard while it stays connected
 * come after that without an AGE frame. Clients that never ask (aprs.fi, Radio Messenger, RadioMail) never see either. */
#define KISS_AGE_LEN 5u

/* Telemetry (1.92), opt-in the same way: a client that writes SetHardware "TEL" gets one frame at once and then one
 * every 30 s while it stays subscribed:
 *   C0 06 'T' 'E' 'L' <battery mV, 16 bits> <battery percent 0..100> <RSSI now, raw 16 bits>
 *                     <RSSI of the last frame heard, raw 16 bits, 0 = none yet> <seconds since that frame, 16 bits> C0
 * All 16-bit values big endian, then KISS-escaped. Raw RSSI is the radio's own: dBm = raw / 2 - 160. Writing "TEL"
 * again asks for a frame at once. Clients that never ask (aprs.fi, Radio Messenger, RadioMail, older watch apps) never see it. */
#define KISS_TEL_LEN 12u

typedef struct {
	uint16_t txdelay_ms;
	uint8_t  persist;
	uint16_t slot_ms;
	uint16_t txtail_ms;                                /* remembered; the radio's tail is fixed */
	uint8_t  fullduplex;
	uint16_t accepted;
	uint16_t drops;
	uint16_t ignored;                                  /* SetHardware, Return, anything else */
	uint8_t  in, got, esc, over, bad;
	uint8_t  cmd, param;
	uint8_t  hw[4];                                    /* first bytes of a SetHardware payload */
	uint8_t  age;                                      /* 1: the client asked for AGE frames (SetHardware "AGE") */
	uint8_t  tel;                                      /* 1: the client asked for TEL frames (SetHardware "TEL") */
	uint8_t  tel_ask;                                  /* 1: a TEL frame is due at once */
	uint16_t n;
	uint8_t  buf[KISS_AIR_MAX];                        /* payload + 2-byte FCS appended in finish() */
	uint8_t  qh, qn;
	uint16_t qlen[KISS_AIR_SLOTS];
	uint8_t  q[KISS_AIR_SLOTS][KISS_AIR_MAX];
} Kiss;

void     kiss_init(Kiss *k);
void     kiss_parser_reset(Kiss *k);
uint16_t kiss_fcs(const uint8_t *p, unsigned n);
/* Bytes from the phone. Newly queued air frames (payload + FCS) are counted. */
unsigned kiss_write(Kiss *k, const uint8_t *p, unsigned n);
int      kiss_pending(const Kiss *k);
/* Queue one air frame (payload + FCS), for frames this app builds itself. 0 if the queue is full. */
int      kiss_queue(Kiss *k, const uint8_t *frame, unsigned n);
/* One queued air frame, including FCS. 0 if the queue is empty or max is short. */
unsigned kiss_take(Kiss *k, uint8_t *out, unsigned max);
/* One KISS data frame around an FCS-less AX.25 frame. 0 if it does not fit. */
unsigned kiss_encode(const uint8_t *frame, unsigned n, uint8_t *out, unsigned max);
/* One KISS frame with any command byte (port 0). 0 if it does not fit. */
unsigned kiss_encode_cmd(uint8_t cmd, const uint8_t *p, unsigned n, uint8_t *out, unsigned max);
/* The AGE frame described above, for a frame heard age_s seconds ago. 0 if it does not fit. */
unsigned kiss_encode_age(uint32_t age_s, uint8_t *out, unsigned max);
/* The END frame described above. 0 if it does not fit. */
unsigned kiss_encode_end(uint8_t *out, unsigned max);
/* The TEL frame described above. 0 if it does not fit. */
unsigned kiss_encode_tel(uint16_t mv, uint8_t pct, uint16_t rssi, uint16_t rssi_last, uint32_t last_s,
                         uint8_t *out, unsigned max);
/* Flags before the frame. 1 flag is 8 bits at 1200 bit/s, about 6.7 ms. */
unsigned kiss_preamble_flags(uint16_t txdelay_ms);
/* 1: key the transmitter. roll is 0..255. *next is the following CSMA check. */
int      kiss_csma(const Kiss *k, int carrier, uint32_t now, uint32_t start,
                   uint32_t *next, int roll);

#endif


// === gatt_kiss.h ===
/* Shared definition of the BLE KISS service. */
/* BLE KISS GATT server, the service aprs.fi and Mobilinkd use.
 * https://github.com/hessu/aprs-specs/blob/master/BLE-KISS-API.md
 *
 *   service  00000001-ba2a-46c9-ae49-01b0961f68bb
 *   TX write 00000002-ba2a-46c9-ae49-01b0961f68bb   phone -> radio
 *   RX notify 00000003-ba2a-46c9-ae49-01b0961f68bb  radio -> phone
 *
 * UUIDs are stored little-endian, which is how they go on the air.
 * Known limitation: ATT MTU stays 23 (single 27-byte Link Layer ACL packet per PDU,
 * matching OpenUV BT_Raw without L2CAP TX fragmentation), so each write or notification
 * carries at most 20 KISS bytes. A KISS frame is a byte stream and may span packets.
 */
#ifndef APRS_KISS_GATT_KISS_H
#define APRS_KISS_GATT_KISS_H

#include <stdint.h>

#define KISS_ATT_MTU 23u
#define KISS_ATT_MAX (KISS_ATT_MTU - 3u)

enum {
	KISS_H_GAP = 1,
	KISS_H_NAME_DECL,
	KISS_H_NAME,
	KISS_H_SVC,
	KISS_H_TX_DECL,
	KISS_H_TX,
	KISS_H_RX_DECL,
	KISS_H_RX,
	KISS_H_CCCD,
	KISS_H_LAST = KISS_H_CCCD
};

extern const uint8_t KISS_UUID_SVC[16];
extern const uint8_t KISS_UUID_TX[16];
extern const uint8_t KISS_UUID_RX[16];

typedef struct {
	char    name[13];
	uint8_t name_len;
	uint8_t cccd;                                          /* bit 0: notifications on */
	uint8_t mtu;
} KissGatt;

typedef void (*KissGattWriteFn)(void *user, const uint8_t *data, unsigned n);

void kiss_gatt_init(KissGatt *g, const char *name);

/* One ATT PDU in, one response out. 0 means no response (a command, or nothing to say).
 * Writes to the TX characteristic are handed to on_write. */
int kiss_gatt_att(KissGatt *g, const uint8_t *req, unsigned req_n,
                  uint8_t *rsp, unsigned rsp_max,
                  KissGattWriteFn on_write, void *user);

/* One Handle Value Notification of the RX characteristic. Returns the ATT length,
 * of which the last length-3 bytes were taken from data. 0 if data is empty. */
unsigned kiss_gatt_notify(const uint8_t *data, unsigned n, uint8_t *att, unsigned att_max);

/* L2CAP header in front of an ATT or signalling payload. */
unsigned kiss_l2cap(uint16_t cid, const uint8_t *payload, unsigned n,
                    uint8_t *out, unsigned max);

/* Connectable advertising: flags, the KISS service UUID, and the name UV5RKISS.
 * Exactly 31 bytes, which is the legacy advertising limit. */
unsigned kiss_adv(uint8_t out[31]);

#endif


// === aprspos.c ===
/* APRS station, position, bearing and messages from AX.25 frames (1.93-1.97). See aprspos.h. */



#define H_PER_DEG 6000            /* hundredths of a minute in one degree */

static int digit(uint8_t c)
{
	return c >= '0' && c <= '9';
}

static char upcase(char c)
{
	return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
}

/* n decimal digits, spaces (position ambiguity) read as 0. -1 when a character is not allowed. */
static int digits(const uint8_t *p, unsigned n)
{
	int v = 0;
	unsigned i;

	for (i = 0; i < n; i++) {
		uint8_t c = p[i] == ' ' ? '0' : p[i];

		if (!digit(c))
			return -1;
		v = v * 10 + (c - '0');
	}
	return v;
}

/* Four base-91 characters. -1 when one is out of range. */
static int32_t base91(const uint8_t *p)
{
	int32_t v = 0;
	unsigned i;

	for (i = 0; i < 4u; i++) {
		if (p[i] < 33u || p[i] > 123u)
			return -1;
		v = v * 91 + (p[i] - 33);
	}
	return v;
}

/* Offset of the information field: past the addresses, control and PID. 0 when the frame is not UI. */
static unsigned info_at(const uint8_t *f, unsigned len)
{
	unsigned pos = 0;

	if (len < 16u)
		return 0;
	while (pos + 7u <= len && !(f[pos + 6u] & 1u)) {
		pos += 7u;
		if (pos > 7u * 10u)
			return 0;
	}
	pos += 7u;
	if (pos + 2u >= len || f[pos] != 0x03u || f[pos + 1u] != 0xF0u)
		return 0;
	return pos + 2u;
}

unsigned aprspos_source(const uint8_t *f, unsigned len, char *out)
{
	unsigned i, n = 0, ssid;

	out[0] = 0;
	if (len < 16u)
		return 0;
	for (i = 0; i < 6u; i++) {
		uint8_t c = (uint8_t)(f[7u + i] >> 1);

		if (c == ' ')
			break;
		if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
			return 0;
		out[n++] = (char)c;
	}
	if (!n)
		return 0;
	ssid = (f[13] >> 1) & 0x0Fu;
	if (ssid) {
		out[n++] = '-';
		if (ssid >= 10u)
			out[n++] = '1';
		out[n++] = (char)('0' + ssid % 10u);
	}
	out[n] = 0;
	return n;
}

/* "DDMM.hhN" + table + "DDDMM.hhW" + symbol */
static int plain(const uint8_t *p, unsigned n, int32_t *lat, int32_t *lon)
{
	int ld, lm, lh, od, om, oh;

	if (n < 19u || p[4] != '.' || p[14] != '.')
		return 0;
	ld = digits(p, 2); lm = digits(p + 2, 2); lh = digits(p + 5, 2);
	od = digits(p + 9, 3); om = digits(p + 12, 2); oh = digits(p + 15, 2);
	if (ld < 0 || lm < 0 || lh < 0 || od < 0 || om < 0 || oh < 0)
		return 0;
	if ((p[7] != 'N' && p[7] != 'S') || (p[17] != 'E' && p[17] != 'W'))
		return 0;
	if (ld > 90 || lm > 59 || od > 180 || om > 59)
		return 0;
	*lat = ld * H_PER_DEG + lm * 100 + lh;
	*lon = od * H_PER_DEG + om * 100 + oh;
	if (p[7] == 'S')
		*lat = -*lat;
	if (p[17] == 'W')
		*lon = -*lon;
	return 1;
}

/* table + YYYY + XXXX (base 91) + symbol + cs + T */
static int compressed(const uint8_t *p, unsigned n, int32_t *lat, int32_t *lon)
{
	int32_t y, x;

	if (n < 13u)
		return 0;
	if (!(p[0] == '/' || p[0] == '\\' || (p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'j')))
		return 0;
	y = base91(p + 1);
	x = base91(p + 5);
	if (y < 0 || x < 0)
		return 0;
	/* lat = 90 - y / 380926 degrees, lon = -180 + x / 190463 degrees */
	*lat = 90 * H_PER_DEG - (int32_t)(((int64_t)y * H_PER_DEG + 190463) / 380926);
	*lon = -180 * H_PER_DEG + (int32_t)(((int64_t)x * H_PER_DEG + 95231) / 190463);
	return 1;
}

/* Mic-E: latitude in the destination address, longitude in the information field. */
static int mice(const uint8_t *f, const uint8_t *p, unsigned n, int32_t *lat, int32_t *lon)
{
	int d[6], north = 0, offset = 0, west = 0, i;
	int lon_deg, lon_min, lon_hun;

	if (n < 8u)
		return 0;
	for (i = 0; i < 6; i++) {
		uint8_t c = (uint8_t)(f[i] >> 1);
		int high;

		if (c >= '0' && c <= '9') { d[i] = c - '0'; high = 0; }
		else if (c >= 'A' && c <= 'J') { d[i] = c - 'A'; high = 0; }
		else if (c >= 'P' && c <= 'Y') { d[i] = c - 'P'; high = 1; }
		else if (c == 'K' || c == 'L' || c == 'Z') { d[i] = 0; high = c == 'Z'; }
		else return 0;
		if (i == 3) north = high;
		if (i == 4) offset = high;
		if (i == 5) west = high;
	}
	lon_deg = p[0] - 28;
	if (offset)
		lon_deg += 100;
	if (lon_deg >= 180 && lon_deg <= 189)
		lon_deg -= 80;
	else if (lon_deg >= 190 && lon_deg <= 199)
		lon_deg -= 190;
	lon_min = p[1] - 28;
	if (lon_min >= 60)
		lon_min -= 60;
	lon_hun = p[2] - 28;
	if (lon_deg < 0 || lon_deg > 179 || lon_min < 0 || lon_min > 59 || lon_hun < 0 || lon_hun > 99)
		return 0;
	if (d[0] * 10 + d[1] > 90 || d[2] * 10 + d[3] > 59)
		return 0;
	*lat = (d[0] * 10 + d[1]) * H_PER_DEG + (d[2] * 10 + d[3]) * 100 + d[4] * 10 + d[5];
	*lon = lon_deg * H_PER_DEG + lon_min * 100 + lon_hun;
	if (!north)
		*lat = -*lat;
	if (west)
		*lon = -*lon;
	return 1;
}

int aprspos_position(const uint8_t *f, unsigned len, int32_t *lat, int32_t *lon)
{
	unsigned at = info_at(f, len), n;
	const uint8_t *info, *p;

	if (!at)
		return 0;
	info = f + at;
	n = len - at;
	p = info + 1;
	switch (info[0]) {
	case '!': case '=': case '/': case '@':
		if (info[0] == '/' || info[0] == '@') {
			if (n < 8u)
				return 0;
			p += 7;                    /* timestamp */
			n -= 7u;
		}
		n -= 1u;
		if (digit(*p) || *p == ' ')
			return plain(p, n, lat, lon);
		return compressed(p, n, lat, lon);
	case 0x60: case '\'': case 0x1C: case 0x1D:
		return mice(f, p, n - 1u, lat, lon);
	default:
		return 0;
	}
}

/* cos(2*i degrees) * 256, i = 0..45 (i == 0 uses 256). */
static const uint8_t COS256[46] = {
	255, 255, 255, 255, 254, 252, 250, 248, 246, 243, 241, 237, 234, 230, 226, 222,
	217, 212, 207, 202, 196, 190, 184, 178, 171, 165, 158, 150, 143, 136, 128, 120,
	112, 104, 96, 88, 79, 71, 62, 53, 44, 36, 27, 18, 9, 0
};

/* cos(mean latitude) * 1024, linear interpolation between 2-degree entries. */
static uint32_t cos_mid(int32_t lat1, int32_t lat2)
{
	int32_t mid = lat1 + lat2;
	uint32_t idx, frac, c0, c1;

	if (mid < 0)
		mid = -mid;
	idx = (uint32_t)mid / (4u * H_PER_DEG);
	if (idx >= 45u)
		return 0;
	frac = (uint32_t)mid - idx * 4u * H_PER_DEG;
	c0 = idx ? (uint32_t)COS256[idx] : 256u;
	c1 = (uint32_t)COS256[idx + 1u];
	return (c0 * 4u) - (uint32_t)(((c0 - c1) * 4u * frac) / (4u * H_PER_DEG));
}

static uint32_t isqrt64(uint64_t v)
{
	uint64_t r = 0, bit = (uint64_t)1 << 62;

	while (bit > v)
		bit >>= 2;
	while (bit) {
		if (v >= r + bit) {
			v -= r + bit;
			r = (r >> 1) + bit;
		} else
			r >>= 1;
		bit >>= 2;
	}
	return (uint32_t)r;
}

uint32_t aprspos_distance_m(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2)
{
	int32_t dy = lat2 - lat1, dx = lon2 - lon1;
	uint32_t c = cos_mid(lat1, lat2), ym, xm;

	if (dx < 0)
		dx = -dx;
	if (dx > 180 * H_PER_DEG)
		dx = 360 * H_PER_DEG - dx;     /* across the date line */
	if (dy < 0)
		dy = -dy;
	/* one hundredth of a minute is 1.852 m */
	ym = (uint32_t)(((uint64_t)dy * 1852u + 50u) / 100u);
	xm = (uint32_t)(((uint64_t)dx * 1852u * c + 51200u) / 102400u);
	return isqrt64((uint64_t)xm * xm + (uint64_t)ym * ym);
}

unsigned aprspos_bearing(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2)
{
	int32_t dy = lat2 - lat1, dx = lon2 - lon1, sx;
	uint32_t ax, ay;

	if (dx > 180 * H_PER_DEG)
		dx -= 360 * H_PER_DEG;
	else if (dx < -180 * H_PER_DEG)
		dx += 360 * H_PER_DEG;
	while (dx > 200000 || dx < -200000 || dy > 200000 || dy < -200000) {
		dx >>= 2;
		dy >>= 2;
	}
	sx = (dx * (int32_t)cos_mid(lat1, lat2)) >> 10;
	ax = (uint32_t)(sx < 0 ? -sx : sx);
	ay = (uint32_t)(dy < 0 ? -dy : dy);
	/* 29/12 = 2.4167 ~ tan(67.5 deg) = 2.4142 (0.02 deg error), pure 32-bit math */
	if (ay * 12u >= ax * 29u)
		return dy >= 0 ? 0u : 4u;
	if (ax * 12u >= ay * 29u)
		return sx >= 0 ? 2u : 6u;
	if (sx >= 0)
		return dy >= 0 ? 1u : 3u;
	return dy >= 0 ? 7u : 5u;
}

const char *aprspos_bearing_str(unsigned dir)
{
	static const char DIRS[8][3] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };

	return DIRS[dir & 7u];
}

static unsigned put_uint(char *out, uint32_t v)
{
	char t[10];
	unsigned n = 0, k = 0;

	do {
		t[n++] = (char)('0' + v % 10u);
		v /= 10u;
	} while (v);
	while (n)
		out[k++] = t[--n];
	return k;
}

unsigned aprspos_format_distance(uint32_t m, int units, char *out)
{
	unsigned n;
	uint32_t t;
	char s0, s1 = 0;

	if (units == APRSPOS_MI || units == APRSPOS_NM) {
		uint32_t lim = (units == APRSPOS_NM) ? 186u : 161u;

		if (m < lim) {
			n = put_uint(out, (m * 3281u + 500u) / 1000u);
			s0 = 'F'; s1 = 'T';
			goto done;
		}
		t = (units == APRSPOS_NM) ? ((m * 10u + 926u) / 1852u)
					   : ((m * 10u + 805u) / 1609u);
		s0 = (units == APRSPOS_NM) ? 'N' : 'M';
		s1 = (units == APRSPOS_NM) ? 'M' : 'I';
	} else if (m < 1000u) {
		n = put_uint(out, m);
		s0 = 'M';
		goto done;
	} else {
		t = (m + 50u) / 100u;
		s0 = 'K'; s1 = 'M';
	}
	n = put_uint(out, t / 10u);
	out[n++] = '.';
	out[n++] = (char)('0' + t % 10u);
done:
	out[n++] = s0;
	if (s1)
		out[n++] = s1;
	out[n] = 0;
	return n;
}

unsigned aprspos_dist_bearing(int32_t lat1, int32_t lon1, int32_t lat2, int32_t lon2, int units, char *out)
{
	uint32_t m = aprspos_distance_m(lat1, lon1, lat2, lon2);
	unsigned n = aprspos_format_distance(m, units, out);

	if (m > 0u) {
		const char *d = aprspos_bearing_str(aprspos_bearing(lat1, lon1, lat2, lon2));

		out[n++] = ' ';
		out[n++] = d[0];
		if (d[1])
			out[n++] = d[1];
		out[n] = 0;
	}
	return n;
}

unsigned aprspos_line(const uint8_t *f, unsigned len, int own_known, int32_t own_lat, int32_t own_lon,
		      int units, char *out)
{
	unsigned n = aprspos_source(f, len, out);
	int32_t lat, lon;

	if (!n)
		return 0;
	if (own_known && aprspos_position(f, len, &lat, &lon)) {
		char db[16];
		unsigned dn = aprspos_dist_bearing(own_lat, own_lon, lat, lon, units, db);
		unsigned i;

		if (n + 1u < 21u) {
			if (n + 1u + dn > 21u) {
				/* Drop trailing " <DIR>" if call + distance + bearing exceeds 21 chars. */
				while (dn > 0u && db[dn - 1u] != ' ')
					dn--;
				if (dn > 0u)
					dn--;
			}
			out[n++] = ' ';
			for (i = 0; i < dn && n < 21u; i++)
				out[n++] = db[i];
			out[n] = 0;
		}
	}
	return n;
}

int aprspos_msg_parse(const uint8_t *f, unsigned len, char *from, char *to,
		      char *text, unsigned text_cap, char *msgno, unsigned msgno_cap)
{
	unsigned at = info_at(f, len), n, i, tlen, k;
	const uint8_t *info, *body;

	from[0] = to[0] = 0;
	if (text_cap)
		text[0] = 0;
	if (msgno_cap)
		msgno[0] = 0;
	if (!at || !aprspos_source(f, len, from))
		return 0;
	info = f + at;
	n = len - at;
	if (n < 12u || info[0] != ':' || info[10] != ':')
		return 0;
	/* Addressee: 9 characters, trailing spaces trimmed. */
	k = 9u;
	while (k > 0u && info[k] == ' ')
		k--;
	if (!k)
		return 0;
	for (i = 0; i < k; i++)
		to[i] = upcase((char)info[1u + i]);
	to[k] = 0;
	body = info + 11u;
	tlen = n - 11u;
	while (tlen > 0u && (body[tlen - 1u] == '\r' || body[tlen - 1u] == '\n'))
		tlen--;
	/* Check for ack / rej before looking for {msgno. */
	if (tlen >= 4u) {
		char c0 = upcase((char)body[0]), c1 = upcase((char)body[1]), c2 = upcase((char)body[2]);

		if ((c0 == 'A' && c1 == 'C' && c2 == 'K') || (c0 == 'R' && c1 == 'E' && c2 == 'J'))
			return 2;
	}
	/* Optional trailing {msgno (1..5 characters). */
	for (i = tlen; i > 0u; i--) {
		if (body[i - 1u] == '{') {
			unsigned mlen = tlen - i;

			if (mlen >= 1u && mlen <= 5u) {
				for (k = 0; k < mlen && k + 1u < msgno_cap; k++)
					msgno[k] = (char)body[i + k];
				if (msgno_cap)
					msgno[k] = 0;
				tlen = i - 1u;
			}
			break;
		}
	}
	for (i = 0, k = 0; i < tlen && k + 1u < text_cap; i++) {
		uint8_t c = body[i];

		if (c >= 0x20u && c < 0x7Fu)
			text[k++] = (char)c;
	}
	if (text_cap)
		text[k] = 0;
	return 1;
}

int aprspos_call_match(const char *addressee, const char *own_call)
{
	unsigned i = 0;

	if (!addressee || !own_call || !addressee[0] || !own_call[0])
		return 0;
	while (addressee[i] && own_call[i]) {
		if (upcase(addressee[i]) != upcase(own_call[i]))
			return 0;
		i++;
	}
	if (!addressee[i] && !own_call[i])
		return 1;
	/* Addressee without SSID matches own callsign with SSID (e.g. N0CALL matches N0CALL-9). */
	if (!addressee[i] && own_call[i] == '-')
		return 1;
	return 0;
}

static unsigned put_msg_hdr(const char *to, uint8_t *out, unsigned max)
{
	unsigned i = 0;

	if (!to || !to[0] || max < 11u)
		return 0;
	out[0] = ':';
	for (i = 0; i < 9u; i++) {
		if (to[i])
			out[1u + i] = (uint8_t)upcase(to[i]);
		else
			break;
	}
	while (i < 9u)
		out[1u + i++] = ' ';
	out[10] = ':';
	return 11u;
}

unsigned aprspos_build_msg_info(const char *to, const char *text, uint8_t *out, unsigned max)
{
	unsigned n = put_msg_hdr(to, out, max), i = 0;

	if (!n || !text)
		return 0;
	while (text[i] && n < max)
		out[n++] = (uint8_t)text[i++];
	return n;
}

unsigned aprspos_build_ack_info(const char *to, const char *msgno, uint8_t *out, unsigned max)
{
	unsigned n = put_msg_hdr(to, out, max), i = 0;

	if (!n || !msgno || !msgno[0] || n + 4u > max)
		return 0;
	out[n++] = 'a';
	out[n++] = 'c';
	out[n++] = 'k';
	while (msgno[i] && i < 5u && n < max)
		out[n++] = (uint8_t)msgno[i++];
	return n;
}

static int put_ax25_addr(uint8_t *out, const char *s, int last, int cmd)
{
	unsigned i = 0, ssid = 0;

	while (i < 6u && s[i] && s[i] != '-' && s[i] != ',') {
		out[i] = (uint8_t)(upcase(s[i]) << 1);
		i++;
	}
	if (!i)
		return 0;
	while (i < 6u)
		out[i++] = (uint8_t)(' ' << 1);
	while (*s && *s != '-' && *s != ',')
		s++;
	if (*s == '-') {
		s++;
		while (*s >= '0' && *s <= '9') {
			ssid = ssid * 10u + (unsigned)(*s - '0');
			s++;
		}
		if (ssid > 15u)
			return 0;
	}
	out[6] = (uint8_t)(0x60u | (cmd ? 0x80u : 0u) | (ssid << 1) | (last ? 1u : 0u));
	return 1;
}

unsigned aprspos_build_ui(uint8_t *out, unsigned max, const char *dst, const char *src, const char *path,
			  const uint8_t *info, unsigned info_len)
{
	unsigned n = 14u, i;
	uint16_t fcs;
	int no_path = !path || !path[0];

	if (max < 18u + info_len)
		return 0;
	if (!put_ax25_addr(out, dst, 0, 1))
		return 0;
	if (!put_ax25_addr(out + 7, src, no_path, 0))
		return 0;
	while (!no_path) {
		const char *next = path;

		while (*next && *next != ',')
			next++;
		if (n + 11u + info_len > max || n >= 70u)
			return 0;
		if (!put_ax25_addr(out + n, path, !*next, 0))
			return 0;
		n += 7u;
		path = *next ? next + 1 : next;
		no_path = !*path;
	}
	out[n++] = 0x03u;
	out[n++] = 0xF0u;
	for (i = 0; i < info_len; i++)
		out[n++] = info[i];
	fcs = kiss_fcs(out, n);
	out[n++] = (uint8_t)fcs;
	out[n++] = (uint8_t)(fcs >> 8);
	return n;
}


// === fcache.c ===
/* Store-and-forward cache for heard AX.25 frames. See fcache.h. */


static uint8_t at(const FCache *c, unsigned off)
{
	return c->buf[off % FCACHE_BYTES];
}

static void put_at(FCache *c, unsigned off, uint8_t b)
{
	c->buf[off % FCACHE_BYTES] = b;
}

static unsigned rec_len(const FCache *c, unsigned off)
{
	return (unsigned)at(c, off) | (unsigned)at(c, off + 1u) << 8;
}

static uint32_t rec_time(const FCache *c, unsigned off)
{
	return (uint32_t)at(c, off + 2u) | (uint32_t)at(c, off + 3u) << 8 |
	       (uint32_t)at(c, off + 4u) << 16 | (uint32_t)at(c, off + 5u) << 24;
}

void fcache_init(FCache *c)
{
	c->head = c->used = c->count = c->dropped = c->dupes = 0;
}

/* 1 if the record at off holds exactly this frame */
static int same(const FCache *c, unsigned off, const uint8_t *frame, unsigned n)
{
	unsigned i;

	if (rec_len(c, off) != n)
		return 0;
	for (i = 0; i < n; i++)
		if (at(c, off + FCACHE_HDR + i) != frame[i])
			return 0;
	return 1;
}

int fcache_put(FCache *c, const uint8_t *frame, unsigned n, uint32_t now_ms)
{
	unsigned need = FCACHE_HDR + n, off, i;

	if (!n || n > FCACHE_FRAME_MAX || need > FCACHE_BYTES)
		return 0;
	/* exact duplicate heard within the window: keep the first one */
	off = c->head;
	for (i = 0; i < c->count; i++) {
		unsigned len = rec_len(c, off);

		if (same(c, off, frame, n) && (uint32_t)(now_ms - rec_time(c, off)) < FCACHE_DUPE_MS) {
			c->dupes++;
			return 0;
		}
		off += FCACHE_HDR + len;
	}
	while (c->used + need > FCACHE_BYTES && c->count) {
		fcache_pop(c);
		c->dropped++;
	}
	off = (unsigned)c->head + c->used;
	put_at(c, off, (uint8_t)n);
	put_at(c, off + 1u, (uint8_t)(n >> 8));
	put_at(c, off + 2u, (uint8_t)now_ms);
	put_at(c, off + 3u, (uint8_t)(now_ms >> 8));
	put_at(c, off + 4u, (uint8_t)(now_ms >> 16));
	put_at(c, off + 5u, (uint8_t)(now_ms >> 24));
	for (i = 0; i < n; i++)
		put_at(c, off + FCACHE_HDR + i, frame[i]);
	c->used = (uint16_t)(c->used + need);
	c->count++;
	return 1;
}

unsigned fcache_peek(FCache *c, uint8_t *out, unsigned max, uint32_t *t_ms)
{
	unsigned n, i;

	if (!c->count)
		return 0;
	n = rec_len(c, c->head);
	if (n > max) {
		fcache_pop(c);
		c->dropped++;
		return 0;
	}
	if (t_ms)
		*t_ms = rec_time(c, c->head);
	for (i = 0; i < n; i++)
		out[i] = at(c, c->head + FCACHE_HDR + i);
	return n;
}

void fcache_pop(FCache *c)
{
	unsigned len;

	if (!c->count)
		return;
	len = FCACHE_HDR + rec_len(c, c->head);
	c->head = (uint16_t)((c->head + len) % FCACHE_BYTES);
	c->used = (uint16_t)(c->used - len);
	c->count--;
	if (!c->count)
		c->head = c->used = 0;
}


// === kiss.c ===
/* KISS encoder and decoder.
 * Frames start and end with 0xC0. 0xC0 and 0xDB inside a frame are escaped.
 * Command 0x00 is data. The phone sends AX.25 without FCS, and the app adds the FCS before transmit.
 */


#include <stddef.h>

void *memcpy(void *to, const void *from, size_t n);

void kiss_init(Kiss *k)
{
	unsigned i;

	for (i = 0; i < sizeof *k; i++)
		((uint8_t *)k)[i] = 0;
	k->txdelay_ms = 300;                                   /* KISS 30 x 10 ms, as in aprs-pro */
	k->persist = 63;
	k->slot_ms = 100;                                      /* KISS 10 x 10 ms */
}

void kiss_parser_reset(Kiss *k)
{
	k->in = k->got = k->esc = k->over = k->bad = 0;
	k->n = 0;
}

uint16_t kiss_fcs(const uint8_t *p, unsigned n)
{
	uint16_t crc = 0xFFFFu;

	while (n--) {
		crc ^= *p++;
		for (int b = 0; b < 8; b++)
			crc = (crc & 1u) ? (uint16_t)((crc >> 1) ^ 0x8408u) : (uint16_t)(crc >> 1);
	}
	return (uint16_t)~crc;
}

static void finish(Kiss *k)
{
	uint16_t f;

	if (!k->got)
		return;
	if (k->cmd != KISS_DATA) {
		if (k->bad || k->esc)
			return;
		/* Return has no argument. A setting with no byte is left as it was. */
		switch (k->cmd) {
		case KISS_TXDELAY:  if (k->n >= 1u) k->txdelay_ms = (uint16_t)k->param * 10u; break;
		case KISS_P:        if (k->n >= 1u) k->persist = k->param; break;
		case KISS_SLOTTIME: if (k->n >= 1u) k->slot_ms = (uint16_t)k->param * 10u; break;
		case KISS_TXTAIL:   if (k->n >= 1u) k->txtail_ms = (uint16_t)k->param * 10u; break;
		case KISS_FULLDUP:  if (k->n >= 1u) k->fullduplex = k->param ? 1u : 0u; break;
		case KISS_SETHW:
			/* "AGE": the client understands AGE frames before cached data (see kiss.h) */
			if (k->n == 3u && k->hw[0] == 'A' && k->hw[1] == 'G' && k->hw[2] == 'E')
				k->age = 1;
			/* "TEL": the client wants battery and RSSI frames, and one now (see kiss.h) */
			else if (k->n == 3u && k->hw[0] == 'T' && k->hw[1] == 'E' && k->hw[2] == 'L') {
				k->tel = 1;
				k->tel_ask = 1;
			} else
				k->ignored++;
			break;
		default:            k->ignored++; break;
		}
		return;
	}
	if (k->bad || k->esc || k->over || k->n < KISS_PAYLOAD_MIN) {
		k->drops++;
		return;
	}
	f = kiss_fcs(k->buf, k->n);
	k->buf[k->n] = (uint8_t)f;
	k->buf[k->n + 1u] = (uint8_t)(f >> 8);
	if (kiss_queue(k, k->buf, k->n + 2u))
		k->accepted++;
}

/* Queue one air frame (payload + FCS). Returns 0 and counts a drop when the queue is full. */
int kiss_queue(Kiss *k, const uint8_t *frame, unsigned n)
{
	uint8_t slot;

	if (k->qn >= KISS_AIR_SLOTS || n > KISS_AIR_MAX) {
		k->drops++;
		return 0;
	}
	slot = (uint8_t)((k->qh + k->qn) % KISS_AIR_SLOTS);
	memcpy(k->q[slot], frame, n);
	k->qlen[slot] = (uint16_t)n;
	k->qn++;
	return 1;
}

static void byte_in(Kiss *k, uint8_t b)
{
	if (b == KISS_FEND) {
		if (k->in)
			finish(k);
		k->in = 1;
		k->got = k->esc = k->over = k->bad = 0;
		k->n = 0;
		return;
	}
	if (!k->in)
		return;
	if (!k->got) {
		k->cmd = (uint8_t)(b & 0x0Fu);
		k->got = 1;
		return;
	}
	if (b == KISS_FESC) {
		k->esc = 1;
		return;
	}
	if (k->esc) {
		if (b == KISS_TFEND)
			b = KISS_FEND;
		else if (b == KISS_TFESC)
			b = KISS_FESC;
		else
			k->bad = 1;
		k->esc = 0;
	}
	if (k->cmd == KISS_DATA) {
		if (k->n >= KISS_PAYLOAD_MAX)
			k->over = 1;
		else
			k->buf[k->n++] = b;
	} else {
		if (k->n < sizeof k->hw)
			k->hw[k->n] = b;
		if (k->n == 0u)
			k->param = b;
		if (k->n < 255u)
			k->n++;
	}
}

unsigned kiss_write(Kiss *k, const uint8_t *p, unsigned n)
{
	unsigned before = k->accepted;

	while (n--)
		byte_in(k, *p++);
	return k->accepted - before;
}

int kiss_pending(const Kiss *k)
{
	return k->qn;
}

unsigned kiss_take(Kiss *k, uint8_t *out, unsigned max)
{
	unsigned n;

	if (!k->qn)
		return 0;
	n = k->qlen[k->qh];
	if (n > max)
		return 0;
	memcpy(out, k->q[k->qh], n);
	k->qh = (uint8_t)((k->qh + 1u) % KISS_AIR_SLOTS);
	k->qn--;
	return n;
}

unsigned kiss_encode(const uint8_t *frame, unsigned n, uint8_t *out, unsigned max)
{
	unsigned k = 0, i;

	if (max < 3u)
		return 0;
	out[k++] = KISS_FEND;
	out[k++] = KISS_DATA;
	for (i = 0; i < n; i++) {
		uint8_t c = frame[i];
		unsigned need = (c == KISS_FEND || c == KISS_FESC) ? 2u : 1u;

		if (k + need + 1u > max)
			return 0;
		if (c == KISS_FEND) {
			out[k++] = KISS_FESC;
			out[k++] = KISS_TFEND;
		} else if (c == KISS_FESC) {
			out[k++] = KISS_FESC;
			out[k++] = KISS_TFESC;
		} else
			out[k++] = c;
	}
	out[k++] = KISS_FEND;
	return k;
}

unsigned kiss_preamble_flags(uint16_t txdelay_ms)
{
	unsigned pre = ((uint32_t)txdelay_ms * 3u + 19u) / 20u;

	if (pre < 8u)
		pre = 8u;
	if (pre > 150u)
		pre = 150u;
	return pre;
}

int kiss_csma(const Kiss *k, int carrier, uint32_t now, uint32_t start,
              uint32_t *next, int roll)
{
	uint16_t slot = k->slot_ms ? k->slot_ms : 10u;

	if (k->fullduplex)
		return 1;
	if (carrier) {
		/* Busy: the slot timer starts again when the channel goes idle (aprs-pro kiss_ready). */
		*next = now + slot;
		return 0;
	}
	if ((int32_t)(now - *next) < 0)
		return 0;                          /* idle, but this slot has not passed yet */
	*next = now + slot;
	/* KISS: P(transmit) = (p + 1) / 256, so p = 255 always sends and p = 0 sends on 1 roll in 256 */
	if ((unsigned)(roll & 255) <= k->persist)
		return 1;
	/* Safety net: a clear channel for 10 s sends anyway, so persistence 0 cannot hold a frame. */
	return (uint32_t)(now - start) >= 10000u;
}

unsigned kiss_encode_cmd(uint8_t cmd, const uint8_t *p, unsigned n, uint8_t *out, unsigned max)
{
	unsigned o = 0, i;

	if (max < 3u)
		return 0;
	out[o++] = KISS_FEND;
	out[o++] = (uint8_t)(cmd & 0x0Fu);
	for (i = 0; i < n; i++) {
		uint8_t b = p[i];

		if (b == KISS_FEND || b == KISS_FESC) {
			if (o + 3u > max)
				return 0;
			out[o++] = KISS_FESC;
			out[o++] = b == KISS_FEND ? KISS_TFEND : KISS_TFESC;
		} else {
			if (o + 2u > max)
				return 0;
			out[o++] = b;
		}
	}
	out[o++] = KISS_FEND;
	return o;
}

unsigned kiss_encode_age(uint32_t age_s, uint8_t *out, unsigned max)
{
	uint8_t p[KISS_AGE_LEN];

	if (age_s > 65535u)
		age_s = 65535u;
	p[0] = 'A';
	p[1] = 'G';
	p[2] = 'E';
	p[3] = (uint8_t)(age_s >> 8);
	p[4] = (uint8_t)age_s;
	return kiss_encode_cmd(KISS_SETHW, p, KISS_AGE_LEN, out, max);
}

unsigned kiss_encode_end(uint8_t *out, unsigned max)
{
	static const uint8_t p[3] = { 'E', 'N', 'D' };

	return kiss_encode_cmd(KISS_SETHW, p, 3u, out, max);
}

unsigned kiss_encode_tel(uint16_t mv, uint8_t pct, uint16_t rssi, uint16_t rssi_last, uint32_t last_s,
                         uint8_t *out, unsigned max)
{
	uint8_t p[KISS_TEL_LEN];

	if (last_s > 65535u)
		last_s = 65535u;
	p[0] = 'T';
	p[1] = 'E';
	p[2] = 'L';
	p[3] = (uint8_t)(mv >> 8);
	p[4] = (uint8_t)mv;
	p[5] = pct;
	p[6] = (uint8_t)(rssi >> 8);
	p[7] = (uint8_t)rssi;
	p[8] = (uint8_t)(rssi_last >> 8);
	p[9] = (uint8_t)rssi_last;
	p[10] = (uint8_t)(last_s >> 8);
	p[11] = (uint8_t)last_s;
	return kiss_encode_cmd(KISS_SETHW, p, KISS_TEL_LEN, out, max);
}


// === gatt_kiss.c ===
/* Bluetooth Low Energy service for KISS.
 * Service 00000001-ba2a-46c9-ae49-01b0961f68bb.
 * The phone writes to 00000002 (to the radio) and listens on 00000003 (from the radio).
 * Each notification is at most 20 bytes, so the phone joins a frame that is split up.
 */


#include <stddef.h>

void *memcpy(void *to, const void *from, size_t n);

/* 00000001-ba2a-46c9-ae49-01b0961f68bb, then TX ...0002 and RX ...0003. */
const uint8_t KISS_UUID_SVC[16] = {
	0xBB, 0x68, 0x1F, 0x96, 0xB0, 0x01, 0x49, 0xAE,
	0xC9, 0x46, 0x2A, 0xBA, 0x01, 0x00, 0x00, 0x00
};
const uint8_t KISS_UUID_TX[16] = {
	0xBB, 0x68, 0x1F, 0x96, 0xB0, 0x01, 0x49, 0xAE,
	0xC9, 0x46, 0x2A, 0xBA, 0x02, 0x00, 0x00, 0x00
};
const uint8_t KISS_UUID_RX[16] = {
	0xBB, 0x68, 0x1F, 0x96, 0xB0, 0x01, 0x49, 0xAE,
	0xC9, 0x46, 0x2A, 0xBA, 0x03, 0x00, 0x00, 0x00
};

void kiss_gatt_init(KissGatt *g, const char *name)
{
	unsigned n = 0;

	g->cccd = 0;
	g->mtu = KISS_ATT_MTU;
	if (!name)
		name = "";
	while (name[n] && n < 12u) {
		g->name[n] = name[n];
		n++;
	}
	g->name[n] = 0;
	g->name_len = (uint8_t)n;
}

static int err(uint8_t *rsp, unsigned rsp_max, uint8_t op, uint16_t h, uint8_t why)
{
	if (rsp_max < 5u || (op & 0x40u))
		return 0;
	rsp[0] = 0x01;
	rsp[1] = op;
	rsp[2] = (uint8_t)h;
	rsp[3] = (uint8_t)(h >> 8);
	rsp[4] = why;
	return 5;
}

static uint16_t u16(const uint8_t *p)
{
	return (uint16_t)(p[0] | p[1] << 8);
}

static void put16(uint8_t *p, uint16_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
}

/* Attribute type: 2 for a 16-bit UUID in *u, or 16 and the bytes in uuid. */
static unsigned attr_type(int h, uint16_t *u, const uint8_t **uuid)
{
	*uuid = 0;
	switch (h) {
	case KISS_H_GAP:
	case KISS_H_SVC:       *u = 0x2800; return 2;
	case KISS_H_NAME_DECL:
	case KISS_H_TX_DECL:
	case KISS_H_RX_DECL:   *u = 0x2803; return 2;
	case KISS_H_NAME:      *u = 0x2A00; return 2;
	case KISS_H_TX:        *uuid = KISS_UUID_TX; return 16;
	case KISS_H_RX:        *uuid = KISS_UUID_RX; return 16;
	case KISS_H_CCCD:      *u = 0x2902; return 2;
	default:               return 0;
	}
}

static unsigned decl(int h, uint8_t *out, unsigned max)
{
	if (h == KISS_H_NAME_DECL) {
		if (max < 5u)
			return 0;
		out[0] = 0x02;
		put16(out + 1, KISS_H_NAME);
		put16(out + 3, 0x2A00);
		return 5;
	}
	if (h != KISS_H_TX_DECL && h != KISS_H_RX_DECL)
		return 0;
	if (max < 19u)
		return 0;
	out[0] = (uint8_t)(h == KISS_H_TX_DECL ? 0x0C : 0x12);   /* TX write + write cmd; RX read + notify */
	put16(out + 1, (uint16_t)(h == KISS_H_TX_DECL ? KISS_H_TX : KISS_H_RX));
	memcpy(out + 3, h == KISS_H_TX_DECL ? KISS_UUID_TX : KISS_UUID_RX, 16);
	return 19;
}

static unsigned value_at(const KissGatt *g, int h, unsigned offset, uint8_t *out, unsigned max)
{
	uint8_t tmp[20];
	unsigned n = 0;

	switch (h) {
	case KISS_H_GAP:
		put16(tmp, 0x1800);
		n = 2;
		break;
	case KISS_H_SVC:
		memcpy(tmp, KISS_UUID_SVC, 16);
		n = 16;
		break;
	case KISS_H_NAME_DECL:
	case KISS_H_TX_DECL:
	case KISS_H_RX_DECL:
		n = decl(h, tmp, sizeof tmp);
		break;
	case KISS_H_NAME:
		n = g->name_len;
		memcpy(tmp, g->name, n);
		break;
	case KISS_H_RX:
		n = 0;
		break;
	case KISS_H_CCCD:
		tmp[0] = (uint8_t)(g->cccd ? 1 : 0);
		tmp[1] = 0;
		n = 2;
		break;
	default:
		return 0xFFFFu;
	}
	if (offset > n)
		return 0xFFFEu;
	n -= offset;
	if (n > max)
		n = max;
	if (n)
		memcpy(out, tmp + offset, n);
	return n;
}

static int read_rsp(const KissGatt *g, uint8_t op, uint16_t h, unsigned offset,
                    uint8_t *rsp, unsigned rsp_max)
{
	unsigned n;
	uint8_t body[20];

	if (!h || h > KISS_H_LAST)
		return err(rsp, rsp_max, op, h, 0x01);
	if (h == KISS_H_TX)
		return err(rsp, rsp_max, op, h, 0x02);
	if (rsp_max < 1u)
		return 0;
	n = value_at(g, (int)h, offset, body, sizeof body);
	if (n == 0xFFFEu)
		return err(rsp, rsp_max, op, h, 0x07);
	if (n == 0xFFFFu)
		return err(rsp, rsp_max, op, h, 0x01);
	if (1u + n > rsp_max)
		n = rsp_max - 1u;
	rsp[0] = (uint8_t)(op + 1u);
	if (n)
		memcpy(rsp + 1, body, n);
	return (int)(1u + n);
}

int kiss_gatt_att(KissGatt *g, const uint8_t *req, unsigned req_n,
                  uint8_t *rsp, unsigned rsp_max,
                  KissGattWriteFn on_write, void *user)
{
	uint8_t op;
	uint16_t a, b;

	if (!g || !req || !req_n)
		return 0;
	op = req[0];
	a = req_n >= 3u ? u16(req + 1) : 0;
	b = req_n >= 5u ? u16(req + 3) : 0;

	if (op == 0x02 && req_n >= 3u) {                       /* exchange MTU */
		if (rsp_max < 3u)
			return 0;
		g->mtu = KISS_ATT_MTU;
		rsp[0] = 0x03;
		put16(rsp + 1, KISS_ATT_MTU);
		return 3;
	}
	if (op == 0x10 && req_n >= 7u) {                       /* read by group type */
		uint16_t type = u16(req + 5);
		if (type != 0x2800 || a > b)
			return err(rsp, rsp_max, op, a, 0x0A);
		if (a <= KISS_H_GAP && b >= KISS_H_GAP) {
			if (rsp_max < 8u)
				return 0;
			rsp[0] = 0x11;
			rsp[1] = 6;
			put16(rsp + 2, KISS_H_GAP);
			put16(rsp + 4, KISS_H_NAME);
			put16(rsp + 6, 0x1800);
			return 8;
		}
		if (a <= KISS_H_SVC && b >= KISS_H_SVC) {
			if (rsp_max < 22u)
				return 0;
			rsp[0] = 0x11;
			rsp[1] = 20;
			put16(rsp + 2, KISS_H_SVC);
			put16(rsp + 4, KISS_H_CCCD);
			memcpy(rsp + 6, KISS_UUID_SVC, 16);
			return 22;
		}
		return err(rsp, rsp_max, op, a, 0x0A);
	}
	if (op == 0x06 && req_n >= 7u) {                       /* find by type value */
		unsigned vlen = req_n - 7u;
		int match = u16(req + 5) == 0x2800 && vlen == 16u;
		unsigned i = 0;
		if (match) {
			while (i < 16u && req[7u + i] == KISS_UUID_SVC[i])
				i++;
			match = i == 16u && a <= KISS_H_SVC && b >= KISS_H_SVC;
		}
		if (!match)
			return err(rsp, rsp_max, op, a, 0x0A);
		if (rsp_max < 5u)
			return 0;
		rsp[0] = 0x07;
		put16(rsp + 1, KISS_H_SVC);
		put16(rsp + 3, KISS_H_CCCD);
		return 5;
	}
	if (op == 0x08 && req_n >= 7u) {                       /* read by type */
		uint16_t type = u16(req + 5);
		int h;
		if (a < 1u || a > b)
			return err(rsp, rsp_max, op, a, 0x0A);
		for (h = a; h <= b && h <= KISS_H_LAST; h++) {
			uint16_t u = 0;
			const uint8_t *uuid = 0;
			unsigned tn = attr_type(h, &u, &uuid);
			if (tn == 2 && u == type)
				break;
		}
		if (h > b || h > KISS_H_LAST)
			return err(rsp, rsp_max, op, a, 0x0A);
		if (type == 0x2803) {
			uint8_t d[19];
			unsigned n = decl(h, d, sizeof d);
			if (!n || rsp_max < 4u + n)
				return err(rsp, rsp_max, op, (uint16_t)h, 0x0A);
			rsp[0] = 0x09;
			rsp[1] = (uint8_t)(2u + n);
			put16(rsp + 2, (uint16_t)h);
			memcpy(rsp + 4, d, n);
			return (int)(4u + n);
		}
		if (type == 0x2902 && h == KISS_H_CCCD) {
			if (rsp_max < 6u)
				return 0;
			rsp[0] = 0x09;
			rsp[1] = 4;
			put16(rsp + 2, KISS_H_CCCD);
			rsp[4] = (uint8_t)(g->cccd ? 1 : 0);
			rsp[5] = 0;
			return 6;
		}
		if (type == 0x2A00 && h == KISS_H_NAME) {
			if (rsp_max < 4u + g->name_len)
				return 0;
			rsp[0] = 0x09;
			rsp[1] = (uint8_t)(2u + g->name_len);
			put16(rsp + 2, KISS_H_NAME);
			if (g->name_len)
				memcpy(rsp + 4, g->name, g->name_len);
			return (int)(4u + g->name_len);
		}
		return err(rsp, rsp_max, op, a, 0x0A);
	}
	if (op == 0x04 && req_n >= 5u) {                       /* find information */
		int h, fmt = 0, count = 0;
		unsigned used = 2;
		if (a < 1u || a > b)
			return err(rsp, rsp_max, op, a, 0x0A);
		for (h = a; h <= b && h <= KISS_H_LAST; h++) {
			uint16_t u = 0;
			const uint8_t *uuid = 0;
			unsigned tn = attr_type(h, &u, &uuid);
			unsigned entry = tn == 16u ? 18u : 4u;
			int this = tn == 16u ? 2 : 1;
			if (!tn)
				continue;
			if (!fmt)
				fmt = this;
			if (this != fmt || used + entry > rsp_max || used + entry > KISS_ATT_MTU)
				break;
			if (fmt == 1) {
				put16(rsp + used, (uint16_t)h);
				put16(rsp + used + 2, u);
			} else {
				put16(rsp + used, (uint16_t)h);
				memcpy(rsp + used + 2, uuid, 16);
			}
			used += entry;
			count++;
			if (fmt == 2)
				break;
		}
		if (!count)
			return err(rsp, rsp_max, op, a, 0x0A);
		rsp[0] = 0x05;
		rsp[1] = (uint8_t)fmt;
		return (int)used;
	}
	if (op == 0x0A && req_n >= 3u)
		return read_rsp(g, op, a, 0, rsp, rsp_max);
	if (op == 0x0C && req_n >= 5u)
		return read_rsp(g, op, a, b, rsp, rsp_max);
	if ((op == 0x12 || op == 0x52) && req_n >= 3u) {
		unsigned vn = req_n - 3u;
		if (a == KISS_H_CCCD && vn >= 2u) {
			g->cccd = (uint8_t)(req[3] & 1u);
		} else if (a == KISS_H_TX) {
			if (on_write && vn)
				on_write(user, req + 3, vn);
		} else if (op == 0x52) {
			return 0;
		} else
			return err(rsp, rsp_max, op, a, 0x03);
		if (op == 0x52)
			return 0;
		if (rsp_max < 1u)
			return 0;
		rsp[0] = 0x13;
		return 1;
	}
	if (op & 0x40u)
		return 0;
	return err(rsp, rsp_max, op, 0, 0x06);
}

unsigned kiss_gatt_notify(const uint8_t *data, unsigned n, uint8_t *att, unsigned att_max)
{
	unsigned room;

	if (!data || !n || att_max < 4u)
		return 0;
	room = att_max - 3u;
	if (room > KISS_ATT_MAX)
		room = KISS_ATT_MAX;
	if (room > n)
		room = n;
	att[0] = 0x1B;
	att[1] = (uint8_t)KISS_H_RX;
	att[2] = (uint8_t)(KISS_H_RX >> 8);
	memcpy(att + 3, data, room);
	return room + 3u;
}

unsigned kiss_l2cap(uint16_t cid, const uint8_t *payload, unsigned n,
                    uint8_t *out, unsigned max)
{
	if (!out || 4u + n > max)
		return 0;
	out[0] = (uint8_t)n;
	out[1] = (uint8_t)(n >> 8);
	out[2] = (uint8_t)cid;
	out[3] = (uint8_t)(cid >> 8);
	if (n && payload)
		memcpy(out + 4, payload, n);
	return 4u + n;
}

unsigned kiss_adv(uint8_t out[31])
{
	static const char name[] = "UV5RKISS";

	out[0] = 2;
	out[1] = 0x01;
	out[2] = 0x06;
	out[3] = 17;
	out[4] = 0x07;
	memcpy(out + 5, KISS_UUID_SVC, 16);
	out[21] = 9;
	out[22] = 0x09;
	memcpy(out + 23, name, 8);
	return 31;
}


// === aprs_kiss.c ===
// APRS KISS: KISS over Bluetooth LE, both ways. Heard packets go to the phone, and the phone can transmit.
/*
 *
 * What the app does:
 * Heard AX.25 frames are sent to the phone as KISS over Bluetooth Low Energy.
 * KISS from the phone is transmitted by the radio, after the radio's own transmit checks.
 * The system firmware is not replaced. The app is installed like any other OpenUV app.
 *
 * Using it on the radio:
 * MENU -> APPS -> APRS KISS.
 * Set MODULATION to APRS KISS, otherwise the built-in APRS app takes the modem.
 * 2 tunes 144.800 MHz. 3 tunes 144.390 MHz.
 * UP / DOWN steps through the official APRS frequencies (1.96).
 * * switches receive tones between 1200/1800 and 1200/2400.
 * 0 clears the counters. 5 drops the link and starts advertising again.
 * 8 cycles the BLE advertising address (gBtRaw.addr, OpenUV 1.0.26+):
 * PUBLIC (2, default), STATIC (1, static random) or PRIVATE (0, rotating).
 * EXIT leaves the app running if MODULATION is APRS KISS.
 *
 * The phone:
 * The radio shows up as UV5RKISS. The service is the same BLE KISS that aprs.fi uses.
 * Standard APRSdroid uses Classic Bluetooth SPP or TCP KISS rather than BLE KISS
 * directly (use a local BLE-to-TCP KISS bridge if connecting APRSdroid or ATAK).
 * A connected phone can key the transmitter when the radio's checks allow it.
 */
/* APRS KISS: a UV-5R Mini app that is a KISS TNC over Bluetooth LE.
 *
 * Radio to phone: a frame FSKRX_Poll accepts (FCS already removed) is wrapped as one KISS data
 * frame and notified on the RX characteristic. The phone concatenates notifications.
 * Phone to radio: a KISS data frame written to the TX characteristic is sent with send_afsk
 * after RADIO_TxRefusal and RADIO_StartTx, so the radio's own TX lock still applies. The FCS is
 * added here. The phone supplies the AX.25 header; this app does not insert a call sign.
 *
 * The service is the one aprs.fi documents (hessu/aprs-specs BLE-KISS-API):
 *   00000001-ba2a-46c9-ae49-01b0961f68bb  service
 *   00000002-ba2a-46c9-ae49-01b0961f68bb  TX, phone writes
 *   00000003-ba2a-46c9-ae49-01b0961f68bb  RX, phone subscribes
 * ATT MTU stays 23. The name in the advertising packet is UV5RKISS.
 *
 * KISS commands that stick: data, TX delay, persistence, slot time, full duplex.
 * TX tail is stored and shown. The firmware always ends a frame with 3 flags, and that call is
 * not something an app can change. SetHardware and Return are counted and ignored.
 *
 * A phone that connects can key the transmitter whenever the tuned channel passes the TX lock.
 * Pairing is rejected so aprs.fi can connect without the radio's passkey.
 *
 * Store and forward (1.1): while no client is subscribed, heard frames go into a 2 KB RAM ring
 * (fcache.c), oldest dropped when full, exact duplicates within 30 s dropped. When a client
 * subscribes they are notified oldest first. A client that writes KISS SetHardware "AGE" gets an
 * AGE frame (SetHardware, "AGE" + seconds) before each cached frame, so it can date them; other
 * clients just receive the frames. An AGE client also gets one SetHardware "END" frame once the
 * cache is empty, so a client with a short time budget (a watch background task) can disconnect. The ring lives in Work, on the FM heap, and is lost when the
 * mode ends or the radio is switched off.
 *
 * Telemetry (1.92): a client that writes SetHardware "TEL" gets battery and RSSI frames, at once and every 30 s
 * (kiss.h). Opt-in like AGE, so other clients never see them.
 *
 * Station and distance (1.93): line 5 shows the source callsign of the last heard frame and, when the
 * frame carries a position and the radio's own position is known, the distance ("N0CALL-7 22.1KM").
 * Own position is learned from a position report the connected client (the watch) transmits, and kept
 * in the app's storage together with the RX mode.
 *
 * Clean receive setup (1.93): enter(), also when the app is opened again from the background, sets FM, wide, no tones and no
 * PTT-ID, applies them and restarts the FSK receiver, as OpenUV's built-in APRS app does. The restart also
 * empties the modem's RX FIFO. Line 4 shows FSKRX_Stat(): syncs found, good frames, bad FCS.
 *
 * Distance units (1.94): 9 cycles the units of the distance on line 5: km (M/KM), mi (FT/MI), NM (FT/NM).
 * Line 5 is drawn again from the last heard frame, and the status line says UNITS KM, UNITS MI or UNITS NM.
 * The choice is kept in the app's storage with the RX mode and own position.
 *
 * Help screen (1.95): A/B switches between the status screen and a help screen with the keys. A/B or EXIT
 * returns to the status screen. Only the drawing changes; receiving, KISS and Bluetooth go on. The status
 * screen says "PRESS A/B FOR HELP" on its bottom row.
 *
 * Standalone APRS (1.97): compass bearing on line 5; key 1 sends the last learned position frame as a
 * manual beacon; key 4 opens the last 8 heard stations; key 6 opens the last 4 incoming messages to our
 * callsign with 1-5 quick replies and automatic ACK while no BLE client is subscribed; key 7 cycles the
 * auto-beacon interval (OFF, 10M, 15M, 30M), also skipped while a BLE client is subscribed.
 */
/* Known Limitations / Known Bugs (stock OpenUV 1.0.26 + BLE KISS):
 * 1. RX frame length (OpenUV firmware): FSKRX_Poll / AX25_RxBit hard-limits received frames to
 *    AX25_MIN_FRAME=18..AX25_MAX_FRAME=256 bytes including 2-byte FCS (16..254 bytes KISS payload).
 *    Incoming 15-byte AX.25 S/U control frames without digipeaters (SABM/UA/RR/DISC) and incoming
 *    frames > 254 bytes payload (e.g. long Enhanced Messaging / 256-byte info + path) are dropped by
 *    the firmware modem on RX, even though TX supports 15..330 bytes via send_afsk.
 * 2. TX queue depth: KISS_AIR_SLOTS = 4 frames. Bursts larger than 4 frames while transmitting at
 *    1200 bps drop excess frames (counted in D).
 * 3. BLE ATT MTU = 23: single 27-byte Link Layer ACL packet per PDU (max 20 KISS bytes per write or
 *    notification); clients stream-reassemble across packets. No L2CAP TX fragmentation.
 * 4. No CAT / frequency control over BLE KISS: clients like Radio Messenger cannot auto-switch
 *    between APRS and Enhanced frequencies; tune manually on the radio (keys 2/3 or UP/DOWN).
 * 5. Fixed TX tail: KISS TXTAIL is stored and displayed, but send_afsk always sends 3 post-flags
 *    (~20 ms at 1200 bps) and blocks the main loop for the full transmit duration.
 * 6. Half-duplex 1200 bps Bell 202 AFSK only: KISS Full Duplex skips CSMA but the BK4819 cannot
 *    receive while transmitting; no 9600 bps G3RUH or FX.25 FEC.
 * 7. No BLE pairing / encryption: SMP pairing is rejected so iOS/Android/watch KISS clients connect
 *    without a passkey; any connected client can key PTT when radio TX checks pass.
 */
#include "app/userapp.h"
#include "bt/bt.h"
#include "driver/bk4819.h"
#include "radio/ax25.h"
#include "radio/fskrx.h"

#include "store/name.h"




#define APP_MODE 1
#define APP_BT 1
#define APP_VERSION "2.1"
#define APP_SYSTEM "1.0.26"
#define APP_NEEDS "BT_Raw"
#define APP_WARN "A connected BLE client can key the transmitter on the current frequency when the radio's own TX checks allow it."

#define RING 1024u
/* After a client subscribes, cached frames wait this long for a SetHardware "AGE" request before they
 * are sent without AGE frames. A client that writes "AGE" before it subscribes gets them at once. */
#define CACHE_HOLD_MS 1500u
/* A client that asked for TEL frames gets one this often (kiss.h). */
#define TEL_EVERY_MS 30000u
#define MODE_KEY 0x41504B31u
#define FREQ_EU 14480000u
#define FREQ_US 14439000u

/* Official 2 m / 70 cm APRS frequencies (1200 baud), in frequency order, with a short region tag (1.96).
 * Sources: Wikipedia "Automatic Packet Reporting System" frequency list, aprs.world country table (July 2026),
 * ARISS current status (ISS APRS on 437.825 MHz). Frequencies are in 10 Hz units, as gVfo.freq. */
typedef struct {
	uint32_t hz;
	char     tag[8];
} AprsFreq_t;

static const AprsFreq_t APRS_FREQS[] = {
	{ 14439000u, "NA/SEA" },   /* North America, Colombia, Chile, Indonesia, Malaysia, Singapore, Thailand */
	{ 14457500u, "NZ" },       /* New Zealand */
	{ 14462000u, "KR" },       /* South Korea */
	{ 14464000u, "CN/TW" },    /* China, Taiwan, Hong Kong (1200 baud); Japan uses it for 9600 baud */
	{ 14466000u, "JP" },       /* Japan, 1200 baud */
	{ 14480000u, "EU/AF" },    /* Europe, Africa, Russia, Middle East */
	{ 14493000u, "AR/UY" },    /* Argentina, Uruguay, Paraguay, Panama */
	{ 14517500u, "AU" },       /* Australia */
	{ 14552500u, "TH" },       /* Thailand, also in use beside 144.390 */
	{ 14557000u, "BR" },       /* Brazil */
	{ 14582500u, "SAT" },      /* APRS satellites, formerly the ISS */
	{ 43782500u, "ISS" },      /* ISS APRS, 70 cm */
};
#define APRS_NFREQ (sizeof APRS_FREQS / sizeof APRS_FREQS[0])

/* Index of the preset the radio is on, or -1. */
static int preset_of(uint32_t hz)
{
	unsigned i;

	for (i = 0; i < APRS_NFREQ; i++)
		if (APRS_FREQS[i].hz == hz)
			return (int)i;
	return -1;
}

enum { RK_ACL = 1, RK_UP = 2, RK_DOWN = 3 };
enum { VIEW_MAIN = 0, VIEW_HELP = 1, VIEW_STA = 2, VIEW_MSG = 3 };
#define BCN_MAX 128u
#define STA_MAX 8u
#define MSG_MAX 4u

typedef struct {
	char     call[10];
	uint32_t ms;
	int32_t  lat, lon;
	uint8_t  has_pos;
} Station;

typedef struct {
	char     from[10];
	char     text[44];
	char     msgno[6];
	uint32_t ms;
	uint8_t  unread;
} InMsg;

typedef struct {
	Kiss     kiss;
	KissGatt gatt;
	uint8_t  adv[31];
	uint8_t  adv_len;
	volatile uint32_t rr, rw;
	uint8_t  ring[RING];
	volatile uint8_t lost;
	volatile uint8_t down_pending;
	volatile uint16_t down_handle;
	volatile uint8_t done;
	uint8_t  sent, slack, up, modem, bt_ok, rxmode, warn;
	uint16_t handle;
	uint8_t  l2[64];
	uint8_t  l2n;
	uint8_t  pend[27];
	uint8_t  pend_n;
	uint16_t pend_cid;
	uint8_t  ob[768];
	uint16_t ob_n;
	uint8_t  enc[KISS_ENCODE_MAX];
	uint8_t  scratch[KISS_AIR_MAX];    /* shared off-stack frame buffer for pump_cache() and try_tx() */
	char     last[22];
	char     why[22];
	uint16_t nrx, ntx, ndeny, nmiss;
	uint32_t csma_next, csma_start, tx_ms;
	char     shown[8][22];
	char     shown_right[8];
	FCache   cache;                    /* heard while no client was subscribed (fcache.h) */
	uint32_t sub_ms;                   /* when the client subscribed */
	uint8_t  sub_seen;
	uint8_t  end_sent;                 /* the END frame went to this AGE client */
	uint16_t nfwd;                     /* cached frames handed to a client */
	uint8_t  addrmode;                 /* gBtRaw.addr: 0 private, 1 static random, 2 public (static-addr branch) */
	uint16_t rssi_last;                /* raw RSSI right after the last frame was heard, 0 none yet (1.92) */
	uint32_t rssi_ms;                  /* when that was */
	uint32_t tel_ms;                   /* when the last TEL frame was queued */
	uint16_t ntel;                     /* TEL frames queued */
	uint8_t  own_known;                /* own position known (1.93) */
	int32_t  own_lat, own_lon;          /* own position, hundredths of a minute */
	uint8_t  own_dirty;                /* own position, RX mode or units not saved yet */
	uint8_t  units;                    /* distance units: 0 km, 1 mi, 2 NM (1.94) */
	uint8_t  last_frame[KISS_PAYLOAD_MAX]; /* last heard frame shown on line 5, to draw it again in other units */
	uint16_t last_len;                 /* its length, 0 none or not shown as station and distance */
	uint8_t  view;                     /* active view: main, help, stations, messages (1.97) */
	uint8_t  view_drawn;               /* which view is currently on screen */
	uint8_t  view_dirty;               /* redraw active sub-view */
	uint32_t view_ms;                  /* last time a sub-view was drawn */
	char     own_call[10];             /* learned from transmitted AX.25 frames (1.97) */
	uint8_t  bcn_frame[BCN_MAX];       /* last transmitted position frame, without FCS */
	uint8_t  bcn_len;                  /* length of bcn_frame, 0 none yet */
	uint8_t  bcn_mode;                 /* auto-beacon: 0 OFF, 1 10M, 2 15M, 3 30M */
	uint32_t magic;
	uint32_t bcn_ms;                   /* last auto-beacon timestamp */
	uint32_t ack_ms;                   /* last auto-ACK timestamp */
	Station  sta[STA_MAX];             /* last 8 unique heard stations */
	uint8_t  nsta;
	InMsg    msgs[MSG_MAX];            /* last 4 incoming messages to own callsign */
	uint8_t  nmsg;
	uint8_t  msg_sel;                  /* selected message in VIEW_MSG */
	char     msg_stat[22];             /* last quick-reply status shown in VIEW_MSG */
} Work;

static Work   *s_w;
static uint8_t s_mode;

_Static_assert(sizeof(Work) > 1024, "Work must be larger than the Bluetooth-heap filler");

/* BTRAM is 0x3000..0xC000 (src/firmware.ld). A block there is wiped the next time Bluetooth starts.
 * The block we keep has to land on the FM heap, which outlives that. */
static int in_btram(const void *p)
{
	uintptr_t a = (uintptr_t)p;

	return a >= 0x3000u && a < 0xC000u;
}

static Work *alloc_work(void)
{
	void *pad[40];
	int n = 0, i;
	Work *w;

	for (i = 0; i < 40; i++) {
		void *p = malloc(1024);

		if (!p)
			break;
		if (!in_btram(p)) {
			free(p);
			break;
		}
		pad[n++] = p;
	}
	w = malloc(sizeof *w);
	for (i = 0; i < n; i++)
		free(pad[i]);
	if (w && in_btram(w)) {
		free(w);
		return 0;
	}
	return w;
}

static __attribute__((noinline)) char *ps(char *o, const char *s)
{
	return Put(o, s);
}

static __attribute__((noinline)) char *pi(char *o, int v)
{
	return PutInt(o, v);
}

static __attribute__((noinline)) void clr(const char *l, const char *r)
{
	Clear(l, r);
}

static void set_text(char *dst, unsigned cap, const char *src)
{
	unsigned i = 0;

	if (!src)
		src = "";
	while (src[i] && i + 1u < cap) {
		dst[i] = src[i];
		i++;
	}
	while (i < cap)
		dst[i++] = 0;
}

static __attribute__((noinline)) void say(Work *w, const char *s, uint8_t warn)
{
	w->warn = warn;
	set_text(w->why, sizeof w->why, s);
}

static __attribute__((noinline)) char *kv(char *o, char k, int v)
{
	*o++ = ' ';
	*o++ = k;
	return pi(o, v);
}

static __attribute__((noinline)) void upstr(char *s)
{
	while (*s) {
		if (*s >= 'a' && *s <= 'z')
			*s = (char)(*s - 32);
		s++;
	}
}

static const char ADDR_TAG[3][8] = { "PRIVATE", "STATIC", "PUBLIC" };
static const char UNIT_TAG[3][3] = { "KM", "MI", "NM" };

static int ring_put(Work *w, uint8_t kind, const uint8_t *p, unsigned n)
{
	uint32_t rw = w->rw, rr = w->rr;
	unsigned i;

	if (n > 31u || (uint32_t)(rw - rr) + 2u + n > RING) {
		w->lost = 1;
		return 0;
	}
	w->ring[rw++ & (RING - 1u)] = kind;
	w->ring[rw++ & (RING - 1u)] = (uint8_t)n;
	for (i = 0; i < n; i++)
		w->ring[rw++ & (RING - 1u)] = p[i];
	w->rw = rw;
	return 1;
}

/* The stored length, or 0 when the ring is empty. A record that does not fit sets kind to 0. */
static unsigned ring_get(Work *w, uint8_t *kind, uint8_t *buf, unsigned max)
{
	uint32_t rr = w->rr, rw = w->rw;
	unsigned n, i;

	if (rr == rw)
		return 0;
	*kind = w->ring[rr++ & (RING - 1u)];
	n = w->ring[rr++ & (RING - 1u)];
	for (i = 0; i < n; i++) {
		uint8_t b = w->ring[rr++ & (RING - 1u)];

		if (i < max)
			buf[i] = b;
	}
	w->rr = rr;
	if (n > max) {
		w->lost = 1;
		*kind = 0;
		return 1;
	}
	return n;
}

static bool on_acl(const uint8_t *p, uint16_t size)
{
	Work *w = gBtRaw.own;

	if (!w)
		return true;
	if (size < 4u || size > 31u) {
		w->lost = 1;
		return true;
	}
	ring_put(w, RK_ACL, p, size);
	return true;
}

static bool on_evt(const uint8_t *p, uint16_t n)
{
	Work *w = gBtRaw.own;

	if (!w || !n)
		return false;
	if (p[0] == 0x13 && n >= 3u) {
		unsigned i, c = p[2];

		for (i = 0; i < c && 7u + 4u * i <= n; i++) {
			const uint8_t *e = p + 3 + 4 * i;
			uint16_t h = (uint16_t)((e[0] | (e[1] & 0x0Fu) << 8));

			if (w->up && h == w->handle)
				w->done = (uint8_t)(w->done + e[2]);
		}
		return true;
	}
	if (p[0] == 0x05 && n >= 6u) {
		uint8_t b[2];

		b[0] = p[3];
		b[1] = p[4];
		if (!ring_put(w, RK_DOWN, b, 2)) {
			w->down_handle = (uint16_t)((p[3] | (p[4] << 8)) & 0x0FFFu);
			w->down_pending = 1;
		}
		return true;
	}
	if (p[0] == 0x3E && n >= 7u && p[2] == 0x01) {
		uint8_t b[4];

		if (p[3])
			return true;                                 /* the link was not made */
		b[0] = p[3];
		b[1] = p[4];
		b[2] = p[5];
		b[3] = p[6];
		ring_put(w, RK_UP, b, 4);
		return true;
	}
	return false;
}

static const char *link_name(const Work *w)
{
	if (!w->bt_ok)
		return "NO BT";
	if (w->up && w->gatt.cccd)
		return "LIVE";
	if (w->up)
		return "LINK";
	return "ADV";
}

static int room(Work *w)
{
	uint8_t out = (uint8_t)(w->sent - w->done);

	if (w->slack > out)
		w->slack = out;
	if ((uint8_t)(out - w->slack) < 4u)
		return 1;
	if ((uint32_t)(gAppsUptimeMs - w->tx_ms) <= 1000u)
		return 0;
	w->slack++;
	w->tx_ms = gAppsUptimeMs;
	return 1;
}

static int send_l2(Work *w, uint16_t cid, const uint8_t *payload, unsigned n)
{
	uint8_t pkt[31];
	unsigned total = 4u + n;

	if (!w->up || n > 23u || total > 27u || !room(w))
		return 0;
	pkt[0] = (uint8_t)w->handle;
	pkt[1] = (uint8_t)((w->handle >> 8) & 0x0Fu);          /* first packet, not flushable, as the firmware sends */
	pkt[2] = (uint8_t)total;
	pkt[3] = 0;
	pkt[4] = (uint8_t)n;
	pkt[5] = (uint8_t)(n >> 8);
	pkt[6] = (uint8_t)cid;
	pkt[7] = (uint8_t)(cid >> 8);
	if (n)
		memcpy(pkt + 8, payload, n);
	le_hci_send_acl_packet(pkt, (uint16_t)(4u + total));
	w->sent++;
	w->tx_ms = gAppsUptimeMs;
	return 1;
}

static void queue_or_send(Work *w, uint16_t cid, const uint8_t *p, unsigned n)
{
	if (!n || n > sizeof w->pend || w->pend_n)
		return;
	if (send_l2(w, cid, p, n))
		return;
	memcpy(w->pend, p, n);
	w->pend_n = (uint8_t)n;
	w->pend_cid = cid;
}

static int flush_pend(Work *w)
{
	if (!w->pend_n)
		return 1;
	if (!send_l2(w, w->pend_cid, w->pend, w->pend_n))
		return 0;
	w->pend_n = 0;
	return 1;
}

static void on_phone(void *user, const uint8_t *p, unsigned n)
{
	Work *w = user;

	if (w && n)
		kiss_write(&w->kiss, p, n);
}

static void l2_in(Work *w, const uint8_t *f, unsigned n)
{
	uint16_t cid, len;
	uint8_t rsp[23];
	int rn;

	if (n < 4u)
		return;
	len = (uint16_t)(f[0] | f[1] << 8);
	cid = (uint16_t)(f[2] | f[3] << 8);
	if (4u + len > n || len > 60u)
		return;
	f += 4;
	if (cid == 4u) {
		rn = kiss_gatt_att(&w->gatt, f, len, rsp, sizeof rsp, on_phone, w);
		if (rn > 0)
			queue_or_send(w, 4, rsp, (unsigned)rn);
	} else if (cid == 6u) {
		uint8_t fail[2] = { 5, 5 };

		queue_or_send(w, 6, fail, 2);
	} else if (cid == 5u && len >= 1u && !(f[0] & 1u)) {
		uint8_t rej[6] = { 1, len >= 2u ? f[1] : 0, 2, 0, 0, 0 };

		queue_or_send(w, 5, rej, 6);
	}
}

static void acl_in(Work *w, const uint8_t *p, unsigned n)
{
	uint16_t handle = (uint16_t)((p[0] | p[1] << 8) & 0x0FFFu);
	uint16_t flags = (uint16_t)(p[1] & 0x30u);
	uint16_t len = (uint16_t)(p[2] | p[3] << 8);
	const uint8_t *pl = p + 4;

	if (!w->up || handle != w->handle)
		return;
	if (4u + len > n) {
		w->l2n = 0;
		return;
	}
	if (flags == 0x10u) {
		if (!w->l2n || (unsigned)w->l2n + len > sizeof w->l2) {
			w->l2n = 0;
			return;
		}
		memcpy(w->l2 + w->l2n, pl, len);
		w->l2n = (uint8_t)(w->l2n + len);
	} else {
		if (len > sizeof w->l2) {
			w->l2n = 0;
			return;
		}
		memcpy(w->l2, pl, len);
		w->l2n = (uint8_t)len;
	}
	if (w->l2n >= 4u) {
		unsigned want = 4u + (w->l2[0] | (w->l2[1] << 8));

		if (w->l2n >= want) {
			l2_in(w, w->l2, w->l2n);
			w->l2n = 0;
		}
	}
}

static void link_down(Work *w, uint16_t handle)
{
	handle = (uint16_t)(handle & 0x0FFFu);
	if (w->up && handle != w->handle)
		return;
	w->up = 0;
	w->gatt.cccd = 0;
	w->pend_n = 0;
	w->l2n = 0;
	gBtRaw.links = 0;
	if (gBtRaw.acl == on_acl)
		BT_Raw(true);
}

static void link_up(Work *w, uint16_t handle, uint8_t role)
{
	static const uint8_t ask[12] = { 0x12, 1, 8, 0, 24, 0, 40, 0, 0, 0, 0x90, 0x01 };

	handle = (uint16_t)(handle & 0x0FFFu);
	if (role != 1u) {
		ll_hci_disconnect(handle, 0x13);
		return;
	}
	if (w->up) {
		/* Replace a stale handle instead of rejecting the new connection. */
		if (w->handle != handle)
			ll_hci_disconnect(w->handle, 0x13);
		w->up = 0;
		w->gatt.cccd = 0;
		w->pend_n = 0;
		w->l2n = 0;
		gBtRaw.links = 0;
	}
	w->handle = handle;
	w->sent = w->done = w->slack = 0;
	w->l2n = 0;
	w->pend_n = 0;
	w->ob_n = 0;
	w->gatt.cccd = 0;
	w->gatt.mtu = KISS_ATT_MTU;
	kiss_parser_reset(&w->kiss);
	w->kiss.age = 0;                       /* each client asks for AGE frames itself */
	w->kiss.tel = 0;                       /* and for TEL frames */
	w->kiss.tel_ask = 0;
	w->sub_seen = 0;
	w->end_sent = 0;
	w->up = 1;
	gBtRaw.links = 1;
	w->tx_ms = gAppsUptimeMs;
	queue_or_send(w, 5, ask, sizeof ask);
}

static void pump_in(Work *w)
{
	if (w->down_pending) {
		uint16_t h = w->down_handle;

		w->down_pending = 0;
		link_down(w, h);
	}
	if (w->lost) {
		w->lost = 0;
		w->l2n = 0;
	}
	if (!flush_pend(w))
		return;
	for (;;) {
		uint8_t kind, buf[31];
		unsigned n;

		if (w->pend_n)
			break;
		n = ring_get(w, &kind, buf, sizeof buf);
		if (!n)
			break;
		if (kind == RK_ACL)
			acl_in(w, buf, n);
		else if (kind == RK_UP)
			link_up(w, (uint16_t)(buf[1] | buf[2] << 8), buf[3]);
		else if (kind == RK_DOWN)
			link_down(w, (uint16_t)(buf[0] | buf[1] << 8));
	}
}

static void pump_out(Work *w)
{
	while (w->up && w->gatt.cccd && w->ob_n && !w->pend_n && room(w)) {
		uint8_t att[23];
		unsigned pn = kiss_gatt_notify(w->ob, w->ob_n, att, sizeof att);
		unsigned took;

		if (pn < 4u || pn - 3u > w->ob_n || !send_l2(w, 4, att, pn))
			break;
		took = pn - 3u;
		{
			unsigned i, left = w->ob_n - took;

			for (i = 0; i < left; i++)
				w->ob[i] = w->ob[took + i];
			w->ob_n = (uint16_t)left;
		}
	}
}

static int tx_frame(Work *w, const uint8_t *frame, unsigned n, const char *ok_msg);

static __attribute__((noinline)) int queue_tx(Work *w, const uint8_t *frame, unsigned n, const char *ok_msg)
{
	if (!kiss_queue(&w->kiss, frame, n)) {
		say(w, "TX QUEUE FULL", 1);
		return 0;
	}
	if (ok_msg)
		say(w, ok_msg, 0);
	return 1;
}

/* 1.98: frames this app builds itself (beacon, auto-ACK, quick reply) join the KISS TX queue, so they
 * wait for a clear channel and use the KISS persistence and slot time like frames from the phone. */
static __attribute__((noinline)) int tx_ui(Work *w, const uint8_t *info, unsigned ilen, const char *ok_msg)
{
	uint8_t txf[128];
	unsigned tlen = ilen ? AX25_BuildUi(txf, sizeof txf, "APZUV5", w->own_call, "WIDE1-1,WIDE2-1", info, ilen) : 0u;

	return tlen ? queue_tx(w, txf, tlen, ok_msg) : 0;
}

static __attribute__((noinline)) void record_station(Work *w, const uint8_t *frame, unsigned len)
{
	char call[10];
	int32_t lat = 0, lon = 0;
	int has_pos;
	unsigned idx;
	Station s;

	if (!aprspos_source(frame, len, call))
		return;
	has_pos = aprspos_position(frame, len, &lat, &lon);
	for (idx = 0; idx < w->nsta; idx++) {
		unsigned k = 0;
		while (w->sta[idx].call[k] == call[k] && call[k])
			k++;
		if (w->sta[idx].call[k] == call[k])
			break;
	}
	if (idx == w->nsta) {
		if (w->nsta < STA_MAX)
			w->nsta++;
		idx = w->nsta - 1u;
		memset(&s, 0, sizeof s);
	} else {
		s = w->sta[idx];
	}
	while (idx > 0u) {
		w->sta[idx] = w->sta[idx - 1u];
		idx--;
	}
	set_text(s.call, sizeof s.call, call);
	s.ms = gAppsUptimeMs;
	if (has_pos) {
		s.lat = lat;
		s.lon = lon;
		s.has_pos = 1;
	}
	w->sta[0] = s;
	if (w->view == VIEW_STA)
		w->view_dirty = 1;
}

static __attribute__((noinline)) void handle_msg(Work *w, const uint8_t *frame, unsigned len)
{
	char from[10], to[10], text[44], msgno[6];
	unsigned i;

	if (!w->own_call[0])
		return;
	if (aprspos_msg_parse(frame, len, from, to, text, sizeof text, msgno, sizeof msgno) != 1)
		return;
	if (!aprspos_call_match(to, w->own_call))
		return;
	upstr(text);
	if (w->nmsg < MSG_MAX)
		w->nmsg++;
	APP_Notify();
	for (i = w->nmsg - 1u; i > 0u; i--)
		w->msgs[i] = w->msgs[i - 1u];
	memset(&w->msgs[0], 0, sizeof w->msgs[0]);
	set_text(w->msgs[0].from, sizeof w->msgs[0].from, from);
	set_text(w->msgs[0].text, sizeof w->msgs[0].text, text);
	set_text(w->msgs[0].msgno, sizeof w->msgs[0].msgno, msgno);
	w->msgs[0].ms = gAppsUptimeMs;
	w->msgs[0].unread = 1;
	{
		char b[22];

		ps(ps(b, "MSG FROM "), from);
		say(w, b, 0);
	}
	if (w->view == VIEW_MSG)
		w->view_dirty = 1;
	/* Auto-ACK only when no BLE client is subscribed, so we do not collide with the watch. */
	if (msgno[0] && !(w->up && w->gatt.cccd) &&
	    (uint32_t)(gAppsUptimeMs - w->ack_ms) >= 3000u) {
		uint8_t info[24];
		unsigned ilen = aprspos_build_ack_info(from, msgno, info, sizeof info);

		if (ilen) {
			w->ack_ms = gAppsUptimeMs;
			tx_ui(w, info, ilen, 0);
		}
	}
}

static uint32_t s_led_until = 0;
static void led_tick(void)
{
	static uint8_t was_on = 0;
	if (!s_led_until && !was_on)
		return;
	const LightFeature_t *lf = (const LightFeature_t *)SYS_Feature(SYS_FEATURE_LIGHT, LIGHT_FEATURE_REV);
	if (!lf || !lf->led)
		return;
	if (gAppsUptimeMs < s_led_until) {
		bool on = (((s_led_until - gAppsUptimeMs) / 200u) & 1u) != 0;
		lf->led(false, on);
		was_on = 1;
	} else if (was_on) {
		lf->led(false, false);
		was_on = 0;
	}
}

static void heard(Work *w, const uint8_t *frame, unsigned len)
{
	char text[80];
	unsigned n;

	w->nrx++;
	w->view_dirty = 1;
	RADIO_Beep(1200, 60);
	s_led_until = gAppsUptimeMs + 1200u;
	/* The carrier is normally still there right after the frame: its level is the frame's signal strength. */
	w->rssi_last = RADIO_Rssi();
	if (!w->rssi_last)
		w->rssi_last = 1;
	w->rssi_ms = gAppsUptimeMs;
	/* Line 5: source callsign and distance. A frame without a valid source keeps the old TNC2 text. */
	record_station(w, frame, len);
	handle_msg(w, frame, len);
	w->last_len = 0;
	if (aprspos_line(frame, len, w->own_known, w->own_lat, w->own_lon, w->units, text)) {
		if (len <= sizeof w->last_frame) {
			memcpy(w->last_frame, frame, len);
			w->last_len = (uint16_t)len;
		}
		set_text(w->last, sizeof w->last, text);
	} else {
		set_text(w->last, sizeof w->last, "AX.25 FRAME");
	}
	if (s_mode)
		APP_ModeSay(w->last, COLOR_RX);
	/* Nobody subscribed, or older frames are still waiting: keep it, so the order stays as heard. */
	if (!w->up || !w->gatt.cccd || w->cache.count) {
		fcache_put(&w->cache, frame, len, gAppsUptimeMs);
		return;
	}
	n = kiss_encode(frame, len, w->enc, sizeof w->enc);
	if (!n || (unsigned)w->ob_n + n > sizeof w->ob) {
		w->nmiss++;
		return;
	}
	memcpy(w->ob + w->ob_n, w->enc, n);
	w->ob_n = (uint16_t)(w->ob_n + n);
}

/* Hand cached frames to a subscribed client, oldest first, as far as the outgoing buffer has room.
 * A client that asked for AGE frames gets one before each cached frame (kiss.h). */
static void pump_cache(Work *w)
{
	uint8_t age[KISS_AGE_LEN * 2u + 3u];

	if (!w->up || !w->gatt.cccd) {
		w->sub_seen = 0;
		return;
	}
	if (!w->sub_seen) {
		w->sub_seen = 1;
		w->sub_ms = gAppsUptimeMs;
	}
	if (!w->cache.count) {
		/* An AGE client is told once per subscription that the cache is empty, so it can disconnect. */
		if (w->kiss.age && !w->end_sent) {
			unsigned an = kiss_encode_end(age, sizeof age);

			if (an && (unsigned)w->ob_n + an <= sizeof w->ob) {
				memcpy(w->ob + w->ob_n, age, an);
				w->ob_n = (uint16_t)(w->ob_n + an);
				w->end_sent = 1;
			}
		}
		return;
	}
	if (!w->kiss.age && (uint32_t)(gAppsUptimeMs - w->sub_ms) < CACHE_HOLD_MS)
		return;
	while (w->cache.count) {
		uint32_t t = 0;
		unsigned n = fcache_peek(&w->cache, w->scratch, KISS_PAYLOAD_MAX, &t), an = 0, en;

		if (!n)
			continue;                  /* too long: fcache_peek dropped it */
		en = kiss_encode(w->scratch, n, w->enc, sizeof w->enc);
		if (!en) {
			fcache_pop(&w->cache);
			continue;
		}
		if (w->kiss.age)
			an = kiss_encode_age((uint32_t)(gAppsUptimeMs - t) / 1000u, age, sizeof age);
		if ((unsigned)w->ob_n + an + en > sizeof w->ob)
			break;                     /* the rest goes as notifications drain the buffer */
		memcpy(w->ob + w->ob_n, age, an);
		w->ob_n = (uint16_t)(w->ob_n + an);
		memcpy(w->ob + w->ob_n, w->enc, en);
		w->ob_n = (uint16_t)(w->ob_n + en);
		fcache_pop(&w->cache);
		w->nfwd++;
	}
}

/* Battery and RSSI for a client that asked for TEL frames: at once after the request, then every TEL_EVERY_MS. */
static void pump_tel(Work *w)
{
	uint8_t t[KISS_TEL_LEN * 2u + 3u];
	uint32_t last_s = 65535u;
	unsigned n;

	if (!w->up || !w->gatt.cccd || !w->kiss.tel)
		return;
	if (!w->kiss.tel_ask && (uint32_t)(gAppsUptimeMs - w->tel_ms) < TEL_EVERY_MS)
		return;
	if (w->rssi_last)
		last_s = (uint32_t)(gAppsUptimeMs - w->rssi_ms) / 1000u;
	n = kiss_encode_tel(BATTERY_Millivolts(), BATTERY_Percent(), RADIO_Rssi(), w->rssi_last, last_s, t, sizeof t);
	if (!n || (unsigned)w->ob_n + n > sizeof w->ob)
		return;                            /* the buffer is full: try again on the next pass */
	memcpy(w->ob + w->ob_n, t, n);
	w->ob_n = (uint16_t)(w->ob_n + n);
	w->tel_ms = gAppsUptimeMs;
	w->kiss.tel_ask = 0;
	w->ntel++;
}

static uint16_t ax25_fcs(const uint8_t *p, unsigned n)
{
    uint16_t crc = 0xFFFFu;
    while (n--) {
        crc ^= *p++;
        for (int b = 0; b < 8; b++)
            crc = (crc & 1u) ? (uint16_t)((crc >> 1) ^ 0x8408u) : (uint16_t)(crc >> 1);
    }
    return (uint16_t)~crc;
}
static uint16_t s_fxfix = 0;

/* The firmware writes its own REG_72 (1200 bit clock) and REG_5D (250-byte window) at every arm: put ours in then and
 * restart the receive FIFO. Never mid-window: once our long window is set this is a no-op until the next arm. */
static Work *s_work_ptr = 0;
static uint8_t s_os = 1;
static uint8_t s_rxmode = 0;
#define SY_FLAGS 0xFFFCu
static void rx_patch(void)
{
    uint16_t r = BK4819_ReadRegister(0x58), r59;
    uint16_t d = BK4819_ReadRegister(0x5D), c = BK4819_ReadRegister(0x72);

    if (!s_os || !(r & 1u))
        return;                          /* not ours, or FSK receive not on */
    if ((d & 0x00E0u) == 0x00E0u && c == 24778u)
        return;
    r59 = (uint16_t)(BK4819_ReadRegister(0x59) & 0x00FFu);
    BK4819_WriteRegister(0x72, 24778u);  /* 2400: two samples a bit */
    BK4819_WriteRegister(0x5D, (uint16_t)(d | 0x00E0u));
    BK4819_WriteRegister(0x59, (uint16_t)(0x4000u | r59));
    BK4819_WriteRegister(0x59, (uint16_t)(0x1000u | r59));
}

/* ---- 2 samples a bit: the chip's bit clock runs free from the sync it found in noise, so at 1200 its samples
 * land anywhere in our bits. At 2400 one of the two sample streams is always near the middle of the bits: both are
 * decoded here (NRZI, flags, bit stuffing, FCS), the first good copy of a frame goes to the host. */
#define DX_MAX   332u                    /* longest frame kept, FCS included */
#define DX_AT    8192u                   /* in the scratch RAM, past the BLE link's buffers */
typedef struct {
    uint8_t  lvl, ones, ok;
    uint16_t nb;                         /* bits collected since the last flag */
    uint8_t  buf[DX_MAX];
} Dx_t;
static Dx_t    *s_dx;                    /* [4] in the scratch RAM, 0 if there is no room */
static uint8_t  s_dxph;                  /* which stream the next sample goes to */
static uint16_t s_dxlast;                /* FCS of the last frame sent, and when */
static uint32_t s_dxms;
static uint32_t s_flagms;                /* last time two flags came back to back: a transmission is on */

/* ---- FX.25 (direwolf's): after the flags a 64-bit tag names the Reed-Solomon code, then n bytes (the bit-stuffed
 * AX.25 frame and flags, then n-k check bytes), each low bit first, NRZI like the rest. The check bytes mend up to
 * (n-k)/2 bad bytes; the mended bytes go through a frame decoder of their own. GF(256), 0x11d, fcr 1, prim 1. */
#define FX_AT    ((DX_AT + 5u * sizeof(Dx_t) + 3u) & ~3u)
#define FX_NT    11u
static const uint32_t FX_TLO[FX_NT] = { 0x8A532F3Eu, 0x00CC8FDEu, 0xF3D9B09Eu, 0x369660EEu, 0xC5835FAEu, 0x4F1CFF4Eu,
                                        0xBC09C00Eu, 0x2DBB1776u, 0xDEAE2836u, 0x543188D6u, 0xA724B796u };
static const uint32_t FX_THI[FX_NT] = { 0xB74DB7DFu, 0x26FF60A6u, 0xC7DC0508u, 0x8F056EB4u, 0x6E260B1Au, 0xFF94DC63u,
                                        0x1EB7B9CDu, 0xDBF869BDu, 0x3ADB0C13u, 0xAB69DB6Au, 0x4A4ABEC4u };
static const uint8_t  FX_N[FX_NT] = { 255, 144, 80, 48, 255, 160, 96, 64, 255, 192, 128 };
static const uint8_t  FX_K[FX_NT] = { 239, 128, 64, 32, 223, 128, 64, 32, 191, 128, 64 };
typedef struct {
    uint32_t lo, hi;                     /* the last 64 bits, the newest at the top of hi */
    uint8_t  cnt, n, k, on;
    uint16_t got;                        /* bits of the block so far */
    uint8_t  blk[256];
} Fx_t;
typedef struct {
    uint8_t alpha[256], index[256];
    uint8_t lambda[65], s[64], b[65], t[65], omega[65], reg[65], root[64], loc[64];
} Rs_t;
static Fx_t    *s_fx;                    /* [4] */
static Rs_t    *s_rs;
static Dx_t    *s_fxdx;                  /* the frame decoder for mended blocks */

static unsigned pop32(uint32_t v)
{
    v = v - ((v >> 1) & 0x55555555u);
    v = (v & 0x33333333u) + ((v >> 2) & 0x33333333u);
    return (((v + (v >> 4)) & 0x0F0F0F0Fu) * 0x01010101u) >> 24;
}

static int rs_mod(int x)
{
    while (x >= 255) {
        x -= 255;
        x = (x >> 8) + (x & 255);
    }
    return x;
}

static void rs_init(Rs_t *r)
{
    unsigned sr = 1;
    r->index[0] = 255;                   /* A0: log of zero */
    for (unsigned i = 0; i < 255u; i++) {
        r->index[sr] = (uint8_t)i;
        r->alpha[i] = (uint8_t)sr;
        sr <<= 1;
        if (sr & 0x100u)
            sr ^= 0x11Du;
    }
    r->alpha[255] = 0;
}

/* Karn's decode_rs on a full 255-byte block with nr check bytes at the end: mends it in place; bytes mended, or -1.
 * Bytes zlo..zhi-1 are padding the sender left as zeros: a "mend" there means the block is beyond repair. */
static int rs_decode(uint8_t *data, unsigned nr, unsigned zlo, unsigned zhi)
{
    Rs_t *R = s_rs;
    const unsigned n = 255u;
    int i, j, r, k, el, deg_lambda, deg_omega, count, syn = 0;
    unsigned q, tmp, num1, num2, den, discr;

    for (i = 0; i < (int)nr; i++)
        R->s[i] = data[0];
    for (j = 1; j < (int)n; j++)
        for (i = 0; i < (int)nr; i++)
            R->s[i] = R->s[i] == 0 ? data[j]
                    : (uint8_t)(data[j] ^ R->alpha[rs_mod(R->index[R->s[i]] + (1 + i))]);
    for (i = 0; i < (int)nr; i++) {
        syn |= R->s[i];
        R->s[i] = R->index[R->s[i]];
    }
    if (!syn)
        return 0;
    memset(&R->lambda[1], 0, nr);
    R->lambda[0] = 1;
    for (i = 0; i <= (int)nr; i++)
        R->b[i] = R->index[R->lambda[i]];
    r = 0;
    el = 0;
    while (++r <= (int)nr) {
        discr = 0;
        for (i = 0; i < r; i++)
            if (R->lambda[i] != 0 && R->s[r - i - 1] != 255)
                discr ^= R->alpha[rs_mod(R->index[R->lambda[i]] + R->s[r - i - 1])];
        discr = R->index[discr];
        if (discr == 255) {
            for (i = (int)nr; i > 0; i--)
                R->b[i] = R->b[i - 1];
            R->b[0] = 255;
        } else {
            R->t[0] = R->lambda[0];
            for (i = 0; i < (int)nr; i++)
                R->t[i + 1] = R->b[i] != 255 ? (uint8_t)(R->lambda[i + 1] ^ R->alpha[rs_mod((int)discr + R->b[i])])
                                             : R->lambda[i + 1];
            if (2 * el <= r - 1) {
                el = r - el;
                for (i = 0; i <= (int)nr; i++)
                    R->b[i] = R->lambda[i] == 0 ? 255
                            : (uint8_t)rs_mod(R->index[R->lambda[i]] - (int)discr + 255);
            } else {
                for (i = (int)nr; i > 0; i--)
                    R->b[i] = R->b[i - 1];
                R->b[0] = 255;
            }
            memcpy(R->lambda, R->t, nr + 1u);
        }
    }
    deg_lambda = 0;
    for (i = 0; i <= (int)nr; i++) {
        R->lambda[i] = R->index[R->lambda[i]];
        if (R->lambda[i] != 255)
            deg_lambda = i;
    }
    memcpy(&R->reg[1], &R->lambda[1], nr);
    count = 0;
    for (i = 1, k = 0; i <= 255; i++, k = rs_mod(k + 1)) {
        q = 1;
        for (j = deg_lambda; j > 0; j--)
            if (R->reg[j] != 255) {
                R->reg[j] = (uint8_t)rs_mod(R->reg[j] + j);
                q ^= R->alpha[R->reg[j]];
            }
        if (q)
            continue;
        R->root[count] = (uint8_t)i;
        R->loc[count] = (uint8_t)k;
        if (++count == deg_lambda)
            break;
    }
    if (deg_lambda != count)
        return -1;
    deg_omega = deg_lambda - 1;
    for (i = 0; i <= deg_omega; i++) {
        tmp = 0;
        for (j = i; j >= 0; j--)
            if (R->s[i - j] != 255 && R->lambda[j] != 255)
                tmp ^= R->alpha[rs_mod(R->s[i - j] + R->lambda[j])];
        R->omega[i] = R->index[tmp];
    }
    for (j = count - 1; j >= 0; j--) {
        num1 = 0;
        for (i = deg_omega; i >= 0; i--)
            if (R->omega[i] != 255)
                num1 ^= R->alpha[rs_mod(R->omega[i] + i * R->root[j])];
        num2 = R->alpha[rs_mod(R->root[j] * 0 + 255)];          /* fcr 1: root^(fcr-1) = 1 */
        den = 0;
        for (i = (deg_lambda < (int)nr - 1 ? deg_lambda : (int)nr - 1) & ~1; i >= 0; i -= 2)
            if (R->lambda[i + 1] != 255)
                den ^= R->alpha[rs_mod(R->lambda[i + 1] + i * R->root[j])];
        if (!den)
            return -1;
        if (R->loc[j] >= zlo && R->loc[j] < zhi)
            return -1;
        if (num1)
            data[R->loc[j]] ^= R->alpha[rs_mod(R->index[num1] + R->index[num2] + 255 - R->index[den])];
    }
    return count;
}

static void dx_bit(Dx_t *x, uint8_t bit);

static void fx_block(Fx_t *f)
{
    /* direwolf's layout: k bytes, then zeros up to 255 - (n - k), then the n - k check bytes */
    const unsigned nr = (unsigned)(f->n - f->k), zhi = 255u - nr;
    for (unsigned i = nr; i-- > 0u; )
        f->blk[zhi + i] = f->blk[f->k + i];
    for (unsigned i = f->k; i < zhi; i++)
        f->blk[i] = 0;
    int fixed = rs_decode(f->blk, nr, f->k, zhi);
    if (fixed > 0)
        s_fxfix = (uint16_t)(s_fxfix + (unsigned)fixed);
    s_fxdx->ok = 0;
    s_fxdx->ones = 0;
    s_fxdx->nb = 0;
    for (unsigned i = 0; i < f->k; i++)
        for (unsigned b = 0; b < 8u; b++)
            dx_bit(s_fxdx, (uint8_t)((f->blk[i] >> b) & 1u));
}

static void fx_bit(Fx_t *f, uint8_t bit)
{
    if (f->on) {
        if (!(f->got & 7u))
            f->blk[f->got >> 3] = 0;
        f->blk[f->got >> 3] |= (uint8_t)(bit << (f->got & 7u));
        if (++f->got >= (uint16_t)f->n * 8u) {
            f->on = 0;
            f->cnt = 0;
            fx_block(f);
        }
        return;
    }
    f->lo = (f->lo >> 1) | (f->hi << 31);
    f->hi = (f->hi >> 1) | ((uint32_t)bit << 31);
    if (f->cnt < 64u) {
        f->cnt++;
        return;
    }
    for (unsigned i = 0; i < FX_NT; i++) {
        unsigned d = pop32(f->lo ^ FX_TLO[i]);
        if (d > 8u)
            continue;
        d += pop32(f->hi ^ FX_THI[i]);
        if (d > 8u)
            continue;
        f->n = FX_N[i];
        f->k = FX_K[i];
        f->got = 0;
        f->on = 1;
        return;
    }
}

static void dx_reset(void)
{
    if (!s_dx) {
        s_dx = (Dx_t *)malloc(2u * sizeof(Dx_t));
        if (!s_dx) return;
        memset(s_dx, 0, 2u * sizeof(Dx_t));
    }
    for (unsigned k = 0; k < 2u; k++) {
        s_dx[k].ones = 0;
        s_dx[k].ok = 0;
        s_dx[k].nb = 0;
    }
    s_dxph = 0;
}

static void dx_frame(Dx_t *x, unsigned nbytes)
{
    uint16_t f;
    uint32_t now;

    if (nbytes < 18u)
        return;
    f = ax25_fcs(x->buf, nbytes - 2u);
    if (f != (uint16_t)(x->buf[nbytes - 2u] | (x->buf[nbytes - 1u] << 8)))
        return;
    now = SYSTEM_Ms();
    if (f == s_dxlast && now - s_dxms < 1000u)
        return;                          /* the other stream's copy */
    s_dxlast = f;
    s_dxms = now;
    if (s_work_ptr) heard(s_work_ptr, x->buf, nbytes - 2u);
}

static void dx_bit(Dx_t *x, uint8_t bit)
{
    if (bit) {
        if (x->ones < 7u)
            x->ones++;
        if (x->ones >= 7u) {
            x->ok = 0;                   /* 7 ones: not a frame, wait for a flag */
            return;
        }
        if (x->ok) {
            if (x->nb >= DX_MAX * 8u) {
                x->ok = 0;
                return;
            }
            if (!(x->nb & 7u))
                x->buf[x->nb >> 3] = 0;
            x->buf[x->nb >> 3] |= (uint8_t)(1u << (x->nb & 7u));
            x->nb++;
        }
        return;
    }
    if (x->ones == 5u) {                 /* a stuffed 0 */
        x->ones = 0;
        return;
    }
    if (x->ones == 6u) {                 /* a flag: what came before it is a frame, if it fits */
        if (x->ok && x->nb == 7u)
            s_flagms = SYSTEM_Ms();      /* flag right after flag: a preamble or a frame's end */
        if (x->ok && x->nb >= 7u && !((x->nb - 7u) & 7u))
            dx_frame(x, (x->nb - 7u) >> 3);
        x->ok = 1;
        x->nb = 0;
        x->ones = 0;
        return;
    }
    x->ones = 0;
    if (x->ok) {
        if (x->nb >= DX_MAX * 8u) {
            x->ok = 0;
            return;
        }
        if (!(x->nb & 7u))
            x->buf[x->nb >> 3] = 0;
        x->nb++;
    }
}

static void dx_sample(uint8_t lv)
{
    unsigned p = s_dxph;
    Dx_t *x = &s_dx[p];
    uint8_t bit = (uint8_t)(lv == x->lvl);   /* NRZI: no change = 1 */

    if (++s_dxph > s_os)
        s_dxph = 0;
    x->lvl = lv;
    dx_bit(x, bit);
}

static void dx_word(uint16_t w)
{
    uint8_t b[2] = { (uint8_t)w, (uint8_t)(w >> 8) };   /* low byte first on air, its high bit first */
    for (unsigned i = 0; i < 2u; i++)
        for (int k = 7; k >= 0; k--)
            dx_sample((uint8_t)((b[i] >> k) & 1u));
}

/* A window ends after its 2042 bytes (6.8 s) wherever it is, maybe in a frame; the next one starts at the next sync, and
 * the chip finds none while a strong signal is on. So a window over 5 s old is restarted early in a quiet moment: no
 * squelch for 300 ms and no flag pair in the decoder for 1 s (RADIO_Carrier alone missed our transmissions). */
static uint32_t s_wstart, s_quiet;
static void win_tick(void)
{
    uint32_t now = SYSTEM_Ms();

    if (RADIO_Carrier())
        s_quiet = now;
    if (!s_os || now - s_wstart < 5000u || now - s_quiet < 500u || now - s_flagms < 1000u)
        return;
    s_wstart = now;
    s_quiet = now;
    FSKRX_Start(s_rxmode & 1u);
    FSKRX_SetSync(s_os ? SY_FLAGS : 0u, s_os ? SY_FLAGS : 0u);               /* rx_patch (REG_5D, REG_72) follows on this tick */
}

/* feed the app's decoder with the words the chip took since the last tick */
static void raw_stream(void)
{
    static uint16_t lw, ls;
    if (!s_dx) dx_reset();
    if (!s_dx) return;
    const FskRxStat_t *st = FSKRX_Stat();
    uint16_t w[FSKRX_RAW];
    unsigned n, d, i;

    if (!st)
        return;
    if (st->syncs != ls) {
        ls = st->syncs;
        s_wstart = SYSTEM_Ms();
        dx_reset();                      /* a new window: the samples start over */
    }
    if (st->words < lw) lw = 0;
    d = (uint16_t)(st->words - lw);
    if (!d)
        return;
    lw = st->words;
    n = FSKRX_Raw(w);
    if (d > n) { d = n; }
    if (s_os && s_dx)
        for (i = n - d; i < n; i++)
            dx_word(w[i]);
}

static void poll_rx(Work *w)
{
	int i;
	static uint8_t sync_armed = 0;

	if (!w->modem)
		return;
	s_work_ptr = w;
	s_os = (w->rxmode == 0) ? 1u : 0u;
	s_rxmode = w->rxmode & 1u;
	if (s_os) {
		if (!sync_armed) { sync_armed = 1; dx_reset(); FSKRX_Stop(); FSKRX_Start(0); FSKRX_SetSync(SY_FLAGS, SY_FLAGS); }
		{ const uint8_t *f = 0; (void)FSKRX_Poll(&f); }
		win_tick(); rx_patch(); raw_stream();
		return;
	}
	for (i = 0; i < 2; i++) {
		const uint8_t *f = 0;
		unsigned n = FSKRX_Poll(&f);

		if (!n || !f)
			break;
		heard(w, f, n);
	}
}

/* Own callsign and position frame: learned from a report sent by the client through KISS. */
static void learn_own(Work *w, const uint8_t *frame, unsigned len)
{
	char call[10];
	int32_t lat, lon;

	if (!len)
		return;
	if (aprspos_source(frame, len, call))
		set_text(w->own_call, sizeof w->own_call, call);
	if (!aprspos_position(frame, len, &lat, &lon))
		return;
	w->own_lat = lat;
	w->own_lon = lon;
	w->own_known = 1;
	if (len <= BCN_MAX) {
		memcpy(w->bcn_frame, frame, len);
		w->bcn_len = (uint8_t)len;
	}
	w->own_dirty = 1;
}

/* Workaround for NRFB (BK4819 REG_00 = 0x4829), as in RNS TNC, TNC BLE and APRS: RADIO_SendAfsk turns on the local
 * monitor (BK4819_TxMonitor), whose REG_48 = 0xB8A2 write kills the tone modulation, so only a bare carrier goes out.
 * RADIO_TxTone(17, false) starts the same single-tone generator with the monitor off; Bell 202 (1200/2200 Hz,
 * 1200 baud) is then keyed on REG_71/REG_72 with the core's HDLC, NRZI and timing rules. Nothing is heard locally. */
#define AFSK_MARK_HZ    1200u
#define AFSK_SPACE_HZ   2200u
#define AFSK_POST_FLAGS 3u

typedef struct {
	uint32_t t0, tps, bits;            /* start, timer ticks per second, bits sent so far */
	uint16_t mark, space;
	uint8_t  level;                    /* NRZI line level: 1 mark, 0 space */
} Afsk;

static uint16_t afsk_word(uint32_t hz)
{
	return (uint16_t)((hz * 1032444u + 50000u) / 100000u);
}

/* One data bit: a 0 changes the tone, a 1 keeps it. Returns when its 1/1200 s is over. */
static void afsk_bit(Afsk *a, unsigned bit)
{
	if (!bit)
		a->level ^= 1u;
	BK4819_WriteRegister(BK4819_REG_71, a->level ? a->mark : a->space);
	a->bits++;
	while (SYSTEM_Raw() - a->t0 < a->bits * (a->tps / 8u) / 150u)
		;
	if (!(a->bits & 63u))
		SYSTEM_WatchdogClear();
}

static void afsk_flags(Afsk *a, unsigned n)
{
	unsigned i;

	while (n--)
		for (i = 0; i < 8u; i++)
			afsk_bit(a, (0x7Eu >> i) & 1u);
}

static __attribute__((noinline)) int send_afsk(const uint8_t *frame, unsigned len, unsigned pre)
{
	Afsk a;
	unsigned i, k, ones = 0;

	if (!RADIO_TxTone(17, false))
		return 0;
	a.mark = afsk_word(AFSK_MARK_HZ);
	a.space = afsk_word(AFSK_SPACE_HZ);
	a.tps = SYSTEM_TicksPerSec();
	a.bits = 0;
	a.level = 1;
	BK4819_WriteRegister(BK4819_REG_72, 0);
	a.t0 = SYSTEM_Raw();
	afsk_flags(&a, pre ? pre : 1u);
	for (i = 0; i < len; i++) {
		for (k = 0; k < 8u; k++) {
			unsigned bit = (frame[i] >> k) & 1u;

			afsk_bit(&a, bit);
			ones = bit ? ones + 1u : 0u;
			if (ones == 5u) {          /* bit stuffing */
				afsk_bit(&a, 0);
				ones = 0;
			}
		}
	}
	afsk_flags(&a, AFSK_POST_FLAGS);
	RADIO_TxToneOff();
	return 1;
}

/* Transmit one AX.25 frame (FCS already appended) through the radio's own TX checks. */
static int tx_frame(Work *w, const uint8_t *frame, unsigned n, const char *ok_msg)
{
	const char *why;
	unsigned pre;
	uint16_t tone;
	uint8_t pid;
	int ok;

	APP_OwnSide();
	why = RADIO_TxRefusal();
	if (why) {
		w->ndeny++;
		say(w, why, 1);
		return 0;
	}
	pre = kiss_preamble_flags(w->kiss.txdelay_ms);
	tone = gVfo.tx_tone;
	pid = gVfo.ptt_id;
	if (w->modem) {
		FSKRX_Stop();
		w->modem = 0;
	}
	gVfo.tx_tone = 0;
	gVfo.ptt_id = 0;
	ok = RADIO_StartTx();
	if (ok) {
		ok = send_afsk(frame, n, pre);
		RADIO_EndTx();
	}
	gVfo.tx_tone = tone;
	gVfo.ptt_id = pid;
	FSKRX_Start(w->rxmode & 1u);
	FSKRX_SetSync((w->rxmode == 0) ? SY_FLAGS : 0u, (w->rxmode == 0) ? SY_FLAGS : 0u);
    FSKRX_SetSync((w->rxmode == 0) ? SY_FLAGS : 0u, (w->rxmode == 0) ? SY_FLAGS : 0u);
	w->modem = 1;
	if (ok) {
		w->ntx++;
	w->view_dirty = 1;
		w->warn = 0;
		if (ok_msg)
			set_text(w->why, sizeof w->why, ok_msg);
	} else {
		w->ndeny++;
		why = RADIO_TxRefusal();
		say(w, why ? why : "TX REFUSED", 1);
	}
	return ok;
}

static void send_beacon(Work *w, const char *ok_msg)
{
	uint8_t frame[BCN_MAX + 2u];
	uint16_t fcs;

	if (!w->bcn_len) {
		say(w, "NO POS YET", 1);
		return;
	}
	memcpy(frame, w->bcn_frame, w->bcn_len);
	fcs = kiss_fcs(frame, w->bcn_len);
	frame[w->bcn_len] = (uint8_t)fcs;
	frame[w->bcn_len + 1u] = (uint8_t)(fcs >> 8);
	queue_tx(w, frame, (unsigned)w->bcn_len + 2u, ok_msg);
}

static const uint8_t BCN_MIN[4] = { 0u, 10u, 15u, 30u };

/* Auto-beacon while enabled and no BLE client is subscribed (avoids colliding with the watch). */
static void try_beacon(Work *w)
{
	if (!w->bcn_mode || !w->bcn_len || (w->up && w->gatt.cccd))
		return;
	if ((uint32_t)(gAppsUptimeMs - w->bcn_ms) < (uint32_t)BCN_MIN[w->bcn_mode & 3u] * 60000u)
		return;
	w->bcn_ms = gAppsUptimeMs;
	send_beacon(w, "AUTO BEACON");
}

static void try_tx(Work *w)
{
	unsigned n;

	if (!kiss_pending(&w->kiss)) {
		w->csma_start = 0;
		return;
	}
	if (!w->csma_start) {
		w->csma_start = gAppsUptimeMs ? gAppsUptimeMs : 1u;
		w->csma_next = w->csma_start;
	}
	APP_OwnSide();
	if (!kiss_csma(&w->kiss, RADIO_Carrier() ? 1 : 0, gAppsUptimeMs, w->csma_start, &w->csma_next, Random(256)))
		return;
	n = kiss_take(&w->kiss, w->scratch, sizeof w->scratch);
	w->csma_start = 0;
	if (!n)
		return;
	learn_own(w, w->scratch, n >= 2u ? n - 2u : 0u);   /* the watch's own position report, FCS left off */
	pump_in(w);
	tx_frame(w, w->scratch, n, "SENT");
	pump_in(w);
}

static void work(Work *w)
{
	pump_in(w);
	led_tick();
	poll_rx(w);
	try_tx(w);
	try_beacon(w);
	pump_cache(w);
	pump_tel(w);
	if (flush_pend(w))
		pump_out(w);
}

static void disarm(Work *w)
{
	gBtRaw.acl = 0;
	gBtRaw.evt = 0;
	gBtRaw.adv = 0;
	gBtRaw.adv_len = 0;
	gBtRaw.ver = 0;
	gBtRaw.links = 0;
	gBtRaw.own = 0;
	w->down_pending = 0;
	if (w->up) {
		ll_hci_disconnect(w->handle, 0x13);
		w->up = 0;
		w->gatt.cccd = 0;
	}
	BT_Raw(false);
	w->bt_ok = 0;
	if (w->modem) {
		FSKRX_Stop();
		w->modem = 0;
	}
}

static int arm(Work *w)
{
	gBtRaw.adv = w->adv;
	gBtRaw.adv_len = w->adv_len;
	gBtRaw.addr = w->addrmode;
	gBtRaw.ver = 1;
	gBtRaw.acl = on_acl;
	gBtRaw.evt = on_evt;
	gBtRaw.own = w;
	gBtRaw.links = w->up ? 1u : 0u;
	if (!(BT_Caps() & BT_CAP_LE_DATA)) {
		w->bt_ok = 0;
		say(w, "NO BLE", 1);
		return 0;
	}
	w->bt_ok = BT_Raw(true) ? 1u : 0u;
	if (!w->bt_ok)
		say(w, "BT FAILED", 1);
	return w->bt_ok;
}

static void ensure(Work *w)
{
	if (gBtRaw.acl != on_acl || gBtRaw.own != w)
		arm(w);
	if (!w->modem) {
		FSKRX_Start(w->rxmode & 1u);
	FSKRX_SetSync((w->rxmode == 0) ? SY_FLAGS : 0u, (w->rxmode == 0) ? SY_FLAGS : 0u);
    FSKRX_SetSync((w->rxmode == 0) ? SY_FLAGS : 0u, (w->rxmode == 0) ? SY_FLAGS : 0u);
		w->modem = 1;
	}
}

static const StorageFeature_t *store(void)
{
	const StorageFeature_t *s = (const StorageFeature_t *)SYS_Feature(SYS_FEATURE_STORE, APPDATA_FEATURE_REV);

	if (!s || s->size < sizeof *s || !s->load || !s->save)
		return 0;
	return s;
}

/* Stored record under MODE_KEY, one record per app (APPDATA_MAX = 256):
 *   1 byte      RX mode (as before 1.93)
 *   10 bytes    RX mode, own_known, own lat/lon (1.93, little endian)
 *   11 bytes    the same plus distance units, 0 km, 1 mi, 2 NM (1.94)
 *   13+len      the same plus bcn_mode, bcn_len and saved position frame without FCS (1.97)
 * Shorter records from older versions load cleanly with defaults for newer fields. */
static void put32(uint8_t *p, int32_t v)
{
	memcpy(p, &v, 4);
}

static int32_t get32(const uint8_t *p)
{
	int32_t v;

	memcpy(&v, p, 4);
	return v;
}

static void load_mode(Work *w)
{
	const StorageFeature_t *s = store();
	uint8_t m[13u + BCN_MAX];
	uint32_t n;

	if (!s)
		return;
	n = s->load(MODE_KEY, m, sizeof m);
	if ((n == 1u || n >= 10u) && m[0] < 2u)
		w->rxmode = m[0];
	if (n >= 10u && m[1] == 1u) {
		w->own_lat = get32(m + 2);
		w->own_lon = get32(m + 6);
		if (w->own_lat >= -90 * 6000 && w->own_lat <= 90 * 6000 && w->own_lon >= -180 * 6000 && w->own_lon <= 180 * 6000)
			w->own_known = 1;
	}
	if (n >= 11u && m[10] < 3u)
		w->units = m[10];
	if (n >= 13u) {
		if (m[11] < 4u)
			w->bcn_mode = m[11];
		if (m[12] <= BCN_MAX && n >= 13u + (uint32_t)m[12]) {
			w->bcn_len = m[12];
			if (w->bcn_len) {
				memcpy(w->bcn_frame, m + 13, w->bcn_len);
				aprspos_source(w->bcn_frame, w->bcn_len, w->own_call);
			}
		}
	}
}

/* Returns 1 when saved. A save can be refused by the 5 s gap between saves; then it is tried later. */
static int save_mode(Work *w)
{
	const StorageFeature_t *s = store();
	uint8_t m[13u + BCN_MAX];
	uint32_t len = 13u + (uint32_t)w->bcn_len;

	if (!s)
		return 1;
	m[0] = w->rxmode;
	m[1] = w->own_known;
	put32(m + 2, w->own_lat);
	put32(m + 6, w->own_lon);
	m[10] = w->units;
	m[11] = w->bcn_mode;
	m[12] = w->bcn_len;
	if (w->bcn_len)
		memcpy(m + 13, w->bcn_frame, w->bcn_len);
	return s->save(MODE_KEY, m, len) == len;
}

/* Save a changed own position, RX mode or units once the storage allows it. Only in the foreground:
 * the storage refuses writes from a background tick. */
static void save_later(Work *w)
{
	if (w->own_dirty && save_mode(w))
		w->own_dirty = 0;
}

static void line_put(char dst[22], const char *src)
{
	int i = 0;

	while (src[i] && i < 21) {
		dst[i] = src[i];
		i++;
	}
	while (i < 22)
		dst[i++] = 0;
}

static int same_bytes(const void *a, const void *b, unsigned n)
{
	const uint8_t *x = a, *y = b;

	while (n--)
		if (*x++ != *y++)
			return 0;
	return 1;
}

static int same_screen(const Work *w, char lines[8][22], const char *right)
{
	char tag[8];

	set_text(tag, sizeof tag, right);
	return same_bytes(w->shown_right, tag, sizeof tag) &&
	       same_bytes(w->shown, lines, sizeof w->shown);
}

static __attribute__((noinline)) char *put_age(char *o, uint32_t ms)
{
	uint32_t s = (uint32_t)(gAppsUptimeMs - ms) / 1000u;
	char u = 'S';

	if (s >= 3600u) {
		s /= 3600u;
		u = 'H';
	} else if (s >= 60u) {
		s /= 60u;
		u = 'M';
	}
	o = pi(o, (int)s);
	*o++ = u;
	*o = 0;
	return o;
}

static unsigned unread_count(const Work *w)
{
	unsigned i, c = 0;

	for (i = 0; i < w->nmsg; i++)
		if (w->msgs[i].unread)
			c++;
	return c;
}

static __attribute__((noinline)) void pr(int r, const char *t, uint16_t c)
{
	Print(r, t, c);
}

static const char BCN_TAG[4][4] = { "OFF", "10M", "15M", "30M" };

/* The help screen (1.97): all active keys, fitting rows 0-8, back hint on row 9. */
static __attribute__((noinline)) void draw_help(Work *w)
{
	static const char rows[] =
		"UP/DN APRS FREQ\0"
		"1 BCN  2 EU  3 NA\0"
		"4 STATIONS  5 ADV\0"
		"6 MSGS+REPLY\0"
		"7 AUTO BEACON\0"
		"8 BT ADDR  9 UNITS\0"
		"* RX 1200/1800-2400\0"
		"0 CLEAR COUNTERS\0"
		"EXIT LEAVE, APP ON\0";
	const char *p = rows;
	unsigned r;

	clr("APRS KISS HELP", link_name(w));
	for (r = 0; r < 9u; r++) {
		pr((int)r, p, COLOR_TEXT);
		while (*p++)
			;
	}
	pr(9, "EXIT OR A/B: BACK", COLOR_DIM);
}

static __attribute__((noinline)) void draw_stations(Work *w)
{
	unsigned r;

	clr("STATIONS", link_name(w));
	if (!w->nsta) {
		pr(3, "NO STATIONS YET", COLOR_DIM);
	} else {
		for (r = 0; r < w->nsta; r++) {
			const Station *st = &w->sta[r];
			char b[40], line[22];
			char *o = ps(b, st->call);

			if (w->own_known && st->has_pos) {
				*o++ = ' ';
				o += aprspos_dist_bearing(w->own_lat, w->own_lon, st->lat, st->lon, w->units, o);
			}
			*o++ = ' ';
			put_age(o, st->ms);
			line_put(line, b);
			pr((int)r, line, r == 0u ? COLOR_RX : COLOR_TEXT);
		}
	}
	pr(9, "EXIT OR A/B: BACK", COLOR_DIM);
}

static __attribute__((noinline)) void draw_messages(Work *w)
{
	clr("MESSAGES", link_name(w));
	if (!w->nmsg) {
		pr(3, "NO MESSAGES YET", COLOR_DIM);
	} else {
		InMsg *m;
		char b[40], line[22];
		char *o;
		unsigned r;

		if (w->msg_sel >= w->nmsg)
			w->msg_sel = 0;
		m = &w->msgs[w->msg_sel];
		m->unread = 0;
		o = pi(b, (int)w->msg_sel + 1);
		*o++ = '/';
		o = pi(o, (int)w->nmsg);
		*o++ = ' ';
		o = ps(o, m->from);
		*o++ = ' ';
		put_age(o, m->ms);
		line_put(line, b);
		pr(0, line, COLOR_RX);
		/* Message text wrapped across rows 1 and 2 (up to 42 characters). */
		line_put(line, m->text);
		pr(1, line, COLOR_TEXT);
		for (r = 0; r < 21u && m->text[r]; r++)
			;
		if (r == 21u && m->text[21]) {
			line_put(line, m->text + 21u);
			pr(2, line, COLOR_TEXT);
		}
		pr(4, "1:OK  2:QSL  3:73", COLOR_TEXT);
		pr(5, "4:ON MY WAY  5:WAIT", COLOR_TEXT);
		if (w->msg_stat[0])
			pr(7, w->msg_stat, w->warn ? COLOR_WARN : COLOR_RX);
		if (w->nmsg > 1u)
			pr(8, "UP/DN: SELECT MSG", COLOR_DIM);
	}
	pr(9, "EXIT OR A/B: BACK", COLOR_DIM);
}

static char *fmt_mhz5(char *o, uint32_t hz10) {
	uint32_t mhz = hz10 / 100000u, rem = hz10 % 100000u;
	o = pi(o, (int)mhz); *o++ = '.';
	o[0] = (char)('0' + (rem / 10000u) % 10u);
	o[1] = (char)('0' + (rem / 1000u) % 10u);
	o[2] = (char)('0' + (rem / 100u) % 10u);
	o[3] = (char)('0' + (rem / 10u) % 10u);
	o[4] = (char)('0' + rem % 10u);
	o[5] = 0; return o + 5;
}
static void draw(Work *w, int force)
{
	char b[40], lines[8][22];
	char *o;
	const char *right = link_name(w);
	int r;

	if (w->view != VIEW_MAIN) {
		int aged = (w->view == VIEW_STA || w->view == VIEW_MSG) &&
			   (uint32_t)(gAppsUptimeMs - w->view_ms) >= 5000u;

		if (force || w->view_drawn != w->view || w->view_dirty || aged) {
			if (w->view == VIEW_HELP)
				draw_help(w);
			else if (w->view == VIEW_STA)
				draw_stations(w);
			else
				draw_messages(w);
			w->view_drawn = w->view;
			w->view_dirty = 0;
			w->view_ms = gAppsUptimeMs;
		}
		return;
	}
	if (w->view_drawn != VIEW_MAIN) {  /* back from a sub-view: draw the status screen anew */
		w->view_drawn = VIEW_MAIN;
		force = 1;
	}
	memset(lines, 0, sizeof lines);
	o = fmt_mhz5(b, gVfo.freq);
	o = ps(o, gVfo.narrow ? " N" : " W");
	{
		int p = preset_of(gVfo.freq);

		if (p >= 0) {
			*o++ = ' ';
			ps(o, APRS_FREQS[p].tag);
		}
	}
	line_put(lines[0], b);
	o = ps(ps(b, "RX "), w->rxmode ? "1200/2400" : "1200/2200");
	if (w->bcn_mode)
		ps(ps(o, " BCN "), BCN_TAG[w->bcn_mode & 3u]);
	line_put(lines[1], b);
	o = ps(b, "TD");
	o = pi(o, w->kiss.txdelay_ms);
	o = kv(o, 'P', w->kiss.persist);
	o = ps(o, " SL");
	o = pi(o, w->kiss.slot_ms);
	if (w->kiss.fullduplex)
		o = ps(o, " FD");
	if (w->kiss.txtail_ms) {
		o = ps(o, " TL");
		pi(o, w->kiss.txtail_ms);
	}
	line_put(lines[2], b);
	b[0] = 'R';
	o = pi(b + 1, w->nrx);
	o = kv(o, 'T', w->ntx);
	o = kv(o, 'Y', w->ndeny);
	kv(o, 'C', w->cache.count);
	line_put(lines[3], b);
	b[0] = 'D';
	o = pi(b + 1, w->kiss.drops);
	o = kv(o, 'M', w->nmiss);
	o = kv(o, 'I', w->kiss.ignored);
	if (w->rxmode == 0) {
		ps(o, " B202-2X");
	} else {
		const FskRxStat_t *st = FSKRX_Stat();
		o = kv(o, 'S', st ? st->syncs : 0);
		o = kv(o, 'G', st ? st->frames : 0);
		kv(o, 'B', st ? st->bad : 0);
	}
	line_put(lines[4], b);
	line_put(lines[5], w->last[0] ? w->last : "NO STATION YET");
	{
		unsigned u = unread_count(w);

		if (u && (!w->why[0] || (w->why[0] == 'R' && w->why[1] == 'E' && w->why[2] == 'A'))) {
			o = ps(b, "MSG ");
			o = pi(o, (int)u);
			ps(o, " (6 TO READ)");
			line_put(lines[6], b);
		} else {
			line_put(lines[6], w->why[0] ? w->why : "READY");
		}
	}
	ps(ps(b, "8 ADDR "), ADDR_TAG[w->addrmode % 3u]); line_put(lines[7], b);
	if (!force && same_screen(w, lines, right))
		return;
	clr("KISS BELL202", right);
	for (r = 0; r < 8; r++) {
		uint16_t color = COLOR_TEXT;

		if (r == 5)
			color = COLOR_RX;
		else if (r == 6 && w->warn)
			color = COLOR_WARN;
		else if (r == 7)
			color = COLOR_DIM;
		pr(r, lines[r], color);
	}
	pr(9, "PRESS A/B FOR HELP", COLOR_DIM);
	w->view_dirty = 0;
	memcpy(w->shown, lines, sizeof w->shown);
	set_text(w->shown_right, sizeof w->shown_right, right);
}

static __attribute__((noinline)) void rx_setup(Work *w)
{
	if (w->rxmode != 0) gVfo.mod = MOD_FM;
	gVfo.rx_tone = 0;
	gVfo.tx_tone = 0;
	gVfo.ptt_id = 0;
	RADIO_Apply();
	if (w->modem)
		FSKRX_Stop();
	FSKRX_Start(w->rxmode & 1u);
	FSKRX_SetSync((w->rxmode == 0) ? SY_FLAGS : 0u, (w->rxmode == 0) ? SY_FLAGS : 0u);
    FSKRX_SetSync((w->rxmode == 0) ? SY_FLAGS : 0u, (w->rxmode == 0) ? SY_FLAGS : 0u);
	w->modem = 1;
}

static void tune(Work *w, uint32_t hz)
{
	if (!APP_TuneFreq(hz)) {
		say(w, "OUT OF RANGE", 1);
		return;
	}
	gVfo.rx_only = false;
	gVfo.wfm = false;
	gVfo.tx_freq = 0;
	rx_setup(w);
	w->warn = 0;
	{
		char b[22];
		int p = preset_of(hz);
		char *q = APPS_FormatMhz(b, hz);

		if (p >= 0) {
			*q++ = ' ';
			ps(q, APRS_FREQS[p].tag);
		}
		set_text(w->why, sizeof w->why, b);
	}
}

/* UP / DOWN: the next preset above / below the current frequency, wrapping around. A frequency that is
 * not a preset steps to the nearest preset in that direction. */
static void step_preset(Work *w, int up)
{
	uint32_t f = gVfo.freq;
	unsigned i, n = APRS_NFREQ;

	if (up) {
		for (i = 0; i < n && APRS_FREQS[i].hz <= f; i++)
			;
		tune(w, APRS_FREQS[i < n ? i : 0].hz);
	} else {
		for (i = n; i > 0 && APRS_FREQS[i - 1].hz >= f; i--)
			;
		tune(w, APRS_FREQS[i > 0 ? i - 1 : n - 1].hz);
	}
}

/* FM, wide, no tones, no PTT-ID, as OpenUV's built-in APRS app sets them when it opens, then the FSK
 * receiver is started again. Starting it programs the modem anew and empties its RX FIFO, so a narrow
 * channel, a CTCSS/DCS tone or a half-read packet cannot keep it from receiving. */


static void behind(bool run)
{
	if (!s_w)
		return;
	if (!run) {
		disarm(s_w);
		return;
	}
	ensure(s_w);
	work(s_w);
}

static void enter(void)
{
	s_mode = gAppMode ? 1u : 0u;
	if (!s_w) {
		Work *w = alloc_work();

		if (!w)
			return;
		if (w->magic != 0xB2021234u) {
			memset(w, 0, sizeof *w);
			w->magic = 0xB2021234u;
			kiss_init(&w->kiss);
			kiss_gatt_init(&w->gatt, gRadioName);
			w->adv_len = (uint8_t)kiss_adv(w->adv);
			w->addrmode = 2;
			set_text(w->why, sizeof w->why, "READY");
			load_mode(w);
		}
		w->bcn_ms = gAppsUptimeMs;
		w->view_dirty = 1;
		s_w = w;
		arm(w);
	}
	if (s_w && (s_w->nmsg > 0 && s_w->msgs[0].unread)) {
		s_w->view = VIEW_MSG;
		s_w->msg_sel = 0;
		s_w->view_dirty = 1;
	}
	if (s_w)
		rx_setup(s_w);
}

static __attribute__((noinline)) void send_quick_reply(Work *w, unsigned idx)
{
	static const char QREPLY[5][10] = { "OK", "QSL", "73", "ON MY WAY", "WAIT" };
	uint8_t info[32];
	unsigned ilen;
	char okm[22];

	if (!w->nmsg || idx >= 5u)
		return;
	if (!w->own_call[0]) {
		w->warn = 1;
		set_text(w->msg_stat, sizeof w->msg_stat, "NO CALLSIGN YET");
		w->view_dirty = 1;
		return;
	}
	ilen = aprspos_build_msg_info(w->msgs[w->msg_sel].from, QREPLY[idx], info, sizeof info);
	if (!ilen)
		return;
	ps(ps(okm, "SENT "), QREPLY[idx]);
	tx_ui(w, info, ilen, okm);
	set_text(w->msg_stat, sizeof w->msg_stat, w->why);
	w->view_dirty = 1;
}

static __attribute__((noinline)) void drop_link(Work *w)
{
	if (w->up) {
		uint16_t h = w->handle;

		w->up = 0;
		w->gatt.cccd = 0;
		gBtRaw.links = 0;
		ll_hci_disconnect(h, 0x13);
	}
}

static AppsResult_t key(KEY_Code_t k)
{
	if (s_w && s_w->view != VIEW_MAIN && !KEY_IS_LONG(k)) {
		if (k == KEY_EXIT || k == KEY_AB ||
		    (s_w->view == VIEW_STA && k == KEY_4) ||
		    (s_w->view == VIEW_MSG && k == KEY_6)) {
			s_w->view = VIEW_MAIN;     /* EXIT closes the sub-view, not the app */
			return APPS_STAY;
		}
		if (s_w->view == VIEW_MSG && s_w->nmsg) {
			if (k == KEY_UP || k == KEY_DOWN) {
				s_w->msg_sel = (uint8_t)((s_w->msg_sel + (k == KEY_UP ? s_w->nmsg - 1u : 1u)) % s_w->nmsg);
				s_w->msg_stat[0] = 0;
				s_w->view_dirty = 1;
			} else {
				static const uint8_t QKEY[5] = { KEY_1, KEY_2, KEY_3, KEY_4, KEY_5 };
				unsigned qi;

				for (qi = 0; qi < 5u; qi++)
					if (k == QKEY[qi])
						send_quick_reply(s_w, qi);
			}
		}
		return APPS_STAY;
	}
	if (k == KEY_EXIT)
		return APPS_EXIT;
	if (!s_w || KEY_IS_LONG(k))
		return APPS_STAY;
	switch (k) {
	case KEY_AB:
		s_w->view = VIEW_HELP;
		break;
	case KEY_1:
		send_beacon(s_w, "BEACON QUEUED");
		break;
	case KEY_2:
		tune(s_w, FREQ_EU);
		break;
	case KEY_3:
		tune(s_w, FREQ_US);
		break;
	case KEY_4:
		s_w->view = VIEW_STA;
		s_w->view_dirty = 1;
		break;
	case KEY_5:
		drop_link(s_w);
		if (arm(s_w))
			say(s_w, "ADVERTISE", 0);
		break;
	case KEY_6:
		s_w->view = VIEW_MSG;
		s_w->msg_sel = 0;
		s_w->msg_stat[0] = 0;
		s_w->view_dirty = 1;
		break;
	case KEY_7: {
		char b[16];

		s_w->bcn_mode = (uint8_t)((s_w->bcn_mode + 1u) % 4u);
		s_w->bcn_ms = gAppsUptimeMs;
		s_w->own_dirty = 1;
		ps(ps(b, "BEACON "), BCN_TAG[s_w->bcn_mode]);
		say(s_w, b, 0);
		break;
	}
	case KEY_8: {
		char b[16];

		s_w->addrmode = (uint8_t)((s_w->addrmode + 2u) % 3u);
		drop_link(s_w);
		BT_Raw(false);
		if (arm(s_w)) {
			ps(ps(b, "ADDR "), ADDR_TAG[s_w->addrmode % 3u]);
			say(s_w, b, 0);
		}
		break;
	}
	case KEY_9: {
		char text[22], b[16];

		s_w->units = (uint8_t)((s_w->units + 1u) % 3u);
		s_w->own_dirty = 1;
		if (s_w->last_len && aprspos_line(s_w->last_frame, s_w->last_len, s_w->own_known, s_w->own_lat,
						  s_w->own_lon, s_w->units, text))
			set_text(s_w->last, sizeof s_w->last, text);
		ps(ps(b, "UNITS "), UNIT_TAG[s_w->units % 3u]);
		say(s_w, b, 0);
		break;
	}
	case KEY_0:
		s_w->nrx = s_w->ntx = s_w->ndeny = s_w->nmiss = 0;
		s_w->kiss.drops = s_w->kiss.ignored = 0;
		say(s_w, "CLEARED", 0);
		break;
	case KEY_STAR:
		s_w->rxmode ^= 1u;
		s_w->own_dirty = 1;
		if (s_w->modem) {
			FSKRX_Stop();
			FSKRX_Start(s_w->rxmode & 1u);
		}
		say(s_w, s_w->rxmode ? "1200/2400" : "1200/2200", 0);
		break;
	case KEY_UP:
		step_preset(s_w, 1);
		break;
	case KEY_DOWN:
		step_preset(s_w, 0);
		break;
	default:
		break;
	}
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	if (!s_w) {
		if (full) {
			clr("KISS BELL202", "");
			pr(3, "NO MEMORY", COLOR_WARN);
		}
		return APPS_STAY;
	}
	ensure(s_w);
	work(s_w);
	save_later(s_w);
	draw(s_w, full);
	return APPS_STAY;
}

static void leave(void)
{
	if (!s_w || !APP_Background(behind)) {
		if (s_w)
			disarm(s_w);
	}
}

USER_APP_RX("KISS BELL202", enter, key, tick, leave,
	"UP/DN APRS FREQ\n1 BCN  2 EU  3 NA\n4 STATIONS  5 ADV\n6 MSGS+REPLY\n7 AUTO BEACON\n8 ADDR  9 UNITS\n* RX  0 CLEAR\nA/B HELP  EXIT ON");

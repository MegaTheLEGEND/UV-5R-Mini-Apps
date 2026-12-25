#include "a2dp.h"

#define CID_SIG   1u
#define PSM_AVDTP 0x19u
#define LCID_SIG  0x40u
#define LCID_MED  0x41u
#define LCID_SDP  0x42u
#define PSM_SDP   1u
#define OUR_SEID  1u

static const SppHost_t *s_h;
static uint16_t s_handle;
static bool     s_up, s_secure, s_go;
static uint8_t  s_state, s_err, s_rej;
static uint8_t  s_wanted = 12, s_bitpool, s_freq;
static bool     s_joint;
static bool     s_stereo_want = true, s_stereo;      /* stereo (the same sound twice) when the sink has it: Windows plays mono at half pitch */
static uint8_t  s_ident, s_label, s_seid;
static uint8_t  s_sink[12], s_nsink, s_isink;        /* the sink's free audio end points: a headset has one for each codec */
static uint8_t  s_conf[4];
static uint16_t s_seq;
static uint32_t s_ts;

typedef struct { uint16_t lcid, rcid, mtu; uint8_t st; bool our_ack, peer_cfg; } Ch_t;   /* st: 0 free, 1 connecting, 2 configuring, 3 open */
static Ch_t s_sig = { .lcid = LCID_SIG }, s_med = { .lcid = LCID_MED }, s_sdp = { .lcid = LCID_SDP };

static uint8_t  s_rx[200];
static uint16_t s_rx_n, s_rx_need;
static uint8_t  s_tx[200];
static uint8_t *s_media;                 /* where media packets are put together: the caller's, larger than s_tx */
static uint16_t s_media_size;

void A2DP_SetMediaBuffer(uint8_t *p, uint16_t size) { s_media = p; s_media_size = size; }

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static void mcopy(uint8_t *d, const uint8_t *s, uint16_t n) { while (n--) *d++ = *s++; }

static int l2send(uint16_t cid, uint16_t n)
{
	put16(s_tx, n);
	put16(s_tx + 2, cid);
	if (s_up && s_h && s_h->send)
		return s_h->send(s_handle, s_tx, (uint16_t)(n + 4u));
	return -1;
}

static void sig(uint8_t code, uint8_t ident, const uint8_t *d, uint16_t n)
{
	s_tx[4] = code;
	s_tx[5] = ident;
	put16(s_tx + 6, n);
	mcopy(s_tx + 8, d, n);
	(void)l2send(CID_SIG, (uint16_t)(n + 4u));
}

static void fail(uint8_t err, uint8_t rej)
{
	s_err = err;
	s_rej = rej;
	s_state = A2DP_FAILED;
}

static void l2_connect(Ch_t *c)
{
	uint8_t b[4];

	put16(b, PSM_AVDTP);
	put16(b + 2, c->lcid);
	c->st = 1;
	c->our_ack = c->peer_cfg = false;
	c->mtu = 672;
	sig(0x02, ++s_ident ? s_ident : ++s_ident, b, 4);
}

static void l2_config_req(Ch_t *c)
{
	uint8_t b[8];

	put16(b, c->rcid);
	put16(b + 2, 0);
	b[4] = 1; b[5] = 2;                  /* the biggest frame we take */
	put16(b + 6, 255);
	sig(0x04, ++s_ident ? s_ident : ++s_ident, b, 8);
	c->st = 2;
}

/* ------------------------------------------------------------------------------------------------- AVDTP */
static void avdtp(uint8_t cmd, const uint8_t *p, uint8_t n)
{
	s_tx[4] = (uint8_t)(((++s_label) & 0x0Fu) << 4);   /* single packet, command */
	s_tx[5] = cmd;
	mcopy(s_tx + 6, p, n);
	(void)l2send(s_sig.rcid, (uint16_t)(n + 2u));
}

static void avdtp_reply(uint8_t label, uint8_t cmd, uint8_t type)
{
	s_tx[4] = (uint8_t)(label << 4 | type);
	s_tx[5] = cmd;
	(void)l2send(s_sig.rcid, 2);
}

static void avdtp_answer(uint8_t label, uint8_t cmd, const uint8_t *p, uint8_t n)   /* accept, with its data */
{
	mcopy(s_tx + 6, p, n);
	s_tx[4] = (uint8_t)(label << 4 | 2u);
	s_tx[5] = cmd;
	(void)l2send(s_sig.rcid, (uint16_t)(n + 2u));
}

/* ask the next end point what it can do; none left: no SBC there */
static void next_sink(void)
{
	uint8_t p;

	if (s_isink >= s_nsink) {
		fail(3, 0);
		return;
	}
	s_seid = s_sink[s_isink++];
	p = (uint8_t)(s_seid << 2);
	s_state = A2DP_CAPS;
	avdtp(0x02, &p, 1);
}

static void sig_open(void)
{
	s_state = A2DP_DISCOVER;
	avdtp(0x01, 0, 0);
}

static void choose(const uint8_t *caps, uint16_t n)
{
	bool sbc = false;
	uint8_t b0 = 0, b1 = 0, lo = 2, hi = 53;

	for (uint16_t i = 0; i + 2u <= n;) {
		uint8_t cat = caps[i], len = caps[i + 1];

		if (i + 2u + len > n)
			break;
		if (cat == 7 && len >= 6u && caps[i + 2] == 0 && caps[i + 3] == 0) {     /* media codec: audio, SBC */
			sbc = true;
			b0 = caps[i + 4]; b1 = caps[i + 5]; lo = caps[i + 6]; hi = caps[i + 7];
		}
		i = (uint16_t)(i + 2u + len);
	}
	if (sbc && s_stereo_want && !(b0 & 2u) && (b0 & 8u))
		s_stereo_want = false;                   /* only mono: take it */
	if (!sbc || !(b0 & (s_stereo_want ? 2u : 8u)) || !(b1 & 0x10u) || !(b1 & 4u) || !(b1 & 1u) || !(b0 & 0x30u))   /* mono, 16 blocks, 8 subbands, loudness, 44.1 or 48 kHz */
		return next_sink();                      /* this end point is another codec (aptX, AAC): the next one */
	s_freq = (b0 & 0x20u) ? 2u : 3u;
	s_bitpool = s_wanted < lo ? lo : (s_wanted > hi ? hi : s_wanted);
	s_stereo = s_stereo_want;
	s_joint = s_stereo && (b0 & 1u) != 0;                 /* joint stereo when it has it: the same sound costs half */
	s_conf[0] = (uint8_t)((s_freq == 2u ? 0x20u : 0x10u) | (s_joint ? 0x01u : s_stereo ? 0x02u : 0x08u));
	s_conf[1] = 0x10 | 0x04 | 0x01;
	s_conf[2] = s_conf[3] = s_bitpool;
	{
		uint8_t p[14] = { (uint8_t)(s_seid << 2), (uint8_t)(OUR_SEID << 2), 1, 0, 7, 6, 0, 0, 0, 0, 0, 0 };

		p[8] = s_conf[0]; p[9] = s_conf[1]; p[10] = s_conf[2]; p[11] = s_conf[3];
		s_state = A2DP_CONFIG;
		avdtp(0x03, p, 12);
	}
}

static void avdtp_rx(const uint8_t *d, uint16_t n)
{
	uint8_t label, type, id;

	if (n < 2u)
		return;
	label = d[0] >> 4;
	type = d[0] & 3u;
	id = d[1] & 0x3Fu;
	if (type == 0) {                     /* a command from the sink: a headset may ask what we are before it goes on */
		static const uint8_t SEP[2] = { OUR_SEID << 2, 0x00 };                       /* audio, source */
		static const uint8_t CAPS[10] = { 1, 0, 7, 6, 0, 0, 0x3F, 0xFF, 2, 53 };    /* media transport; SBC, all of it */

		if (id == 0x01u)
			avdtp_answer(label, id, SEP, sizeof SEP);
		else if (id == 0x02u || id == 0x0Cu)
			avdtp_answer(label, id, CAPS, sizeof CAPS);
		else
			avdtp_reply(label, id, id == 0x0Du || id == 0x0Au ? 2u : 1u);   /* delay report, abort: fine; the rest is not ours */
		return;
	}
	if (type == 3) {                     /* reject: the error code follows. Only of a step of ours counts */
		if (s_state == A2DP_CAPS && id == 0x02u)
			next_sink();
		else if ((s_state == A2DP_DISCOVER && id == 0x01u) || (s_state == A2DP_CONFIG && id == 0x03u) ||
		         (s_state == A2DP_OPEN && id == 0x06u) || (s_state == A2DP_START && id == 0x07u))
			fail(4, n > 2u ? d[2] : 0);
		return;
	}
	switch (id) {
	case 0x01:                           /* discover: SEID, then media type and role, two bytes each */
		if (s_state != A2DP_DISCOVER)
			break;
		s_nsink = s_isink = 0;
		for (uint16_t i = 2; i + 2u <= n; i = (uint16_t)(i + 2u))
			if (!(d[i] & 2u) && (d[i + 1] >> 4) == 0 && (d[i + 1] & 8u) && s_nsink < sizeof s_sink)      /* free, audio, sink */
				s_sink[s_nsink++] = d[i] >> 2;
		if (!s_nsink)
			fail(2, 0);
		else
			next_sink();
		break;
	case 0x02:
		if (s_state == A2DP_CAPS)
			choose(d + 2, (uint16_t)(n - 2u));
		break;
	case 0x03:
		if (s_state == A2DP_CONFIG) {
			uint8_t p = (uint8_t)(s_seid << 2);

			s_state = A2DP_OPEN;
			avdtp(0x06, &p, 1);
		}
		break;
	case 0x06:
		if (s_state == A2DP_OPEN) {
			s_state = A2DP_MEDIA;
			l2_connect(&s_med);          /* the media channel */
		}
		break;
	case 0x07:
		if (s_state == A2DP_START) {
			s_state = A2DP_STREAM;
			s_seq = 0;
			s_ts = 0;
		}
		break;
	default:
		break;
	}
}

static void chan_open(Ch_t *c)
{
	c->st = 3;
	if (c == &s_sdp)
		return;
	if (c == &s_sig)
		sig_open();
	else {
		uint8_t p = (uint8_t)(s_seid << 2);

		s_state = A2DP_START;
		avdtp(0x07, &p, 1);
	}
}


/* ------------------------------------------------------------------------------------------------- SDP: one record, "audio source" */
/* handle, class AudioSource, protocols L2CAP(AVDTP psm) and AVDTP 1.3, browse group, profile A2DP 1.3, supported features: player. Every request is
 * answered with the whole record: clients take what they asked for. */
static const uint8_t REC[] = {
	0x09, 0x00, 0x00, 0x0A, 0x00, 0x01, 0x00, 0x01,
	0x09, 0x00, 0x01, 0x35, 0x03, 0x19, 0x11, 0x0A,
	0x09, 0x00, 0x04, 0x35, 0x10, 0x35, 0x06, 0x19, 0x01, 0x00, 0x09, 0x00, 0x19, 0x35, 0x06, 0x19, 0x00, 0x19, 0x09, 0x01, 0x03,
	0x09, 0x00, 0x05, 0x35, 0x03, 0x19, 0x10, 0x02,
	0x09, 0x00, 0x09, 0x35, 0x08, 0x35, 0x06, 0x19, 0x11, 0x0D, 0x09, 0x01, 0x03,
	0x09, 0x03, 0x11, 0x09, 0x00, 0x01,
};

/* does the search ask for something the record holds? (16 bit UUIDs; anything longer is taken as yes) */
static bool sdp_wanted(const uint8_t *p, uint16_t n)
{
	static const uint16_t OURS[] = { 0x110Au, 0x0100u, 0x0019u, 0x1002u, 0x110Du };

	for (uint16_t i = 2; i < n; i = (uint16_t)(i + 3u)) {
		if (p[i] != 0x19u || i + 3u > n)
			return true;
		for (unsigned k = 0; k < sizeof OURS / sizeof OURS[0]; k++)
			if ((uint16_t)(p[i + 1] << 8 | p[i + 2]) == OURS[k])
				return true;
	}
	return false;
}

/* The answer keeps to the frame the other side takes (48 bytes for some headsets) and to the byte count it asked for; what is left is
 * fetched with the continuation state (our offset). A longer answer is thrown away, and the headset waits 30 seconds for another. */
static void sdp_pdu(const uint8_t *d, uint16_t n)
{
	static uint8_t all[sizeof REC + 4];
	uint16_t total, max, off = 0, room, chunk, m, at, pl;
	uint8_t pid;

	if (n < 8u || d[5] != 0x35u)
		return;
	pid = d[0];
	s_tx[5] = d[1];
	s_tx[6] = d[2];
	pl = (uint16_t)(d[6] + 2u);                /* the search pattern, or the start of the record handle */
	if (pid == 0x02u) {                        /* service search: one record, its handle, or none */
		bool ours = sdp_wanted(d + 5, pl <= n - 5u ? pl : (uint16_t)(n - 5u));

		s_tx[4] = 0x03;
		s_tx[9] = 0; s_tx[10] = ours; s_tx[11] = 0; s_tx[12] = ours;
		at = 13;
		if (ours) {
			s_tx[13] = 0; s_tx[14] = 1; s_tx[15] = 0; s_tx[16] = 1;
			at = 17;
		}
		s_tx[at++] = 0;
		m = (uint16_t)(at - 9u);
	} else if (pid == 0x04u || pid == 0x06u) { /* service attributes, or search and attributes (a list of lists) */
		if (pid == 0x06u) {
			bool ours = sdp_wanted(d + 5, pl <= n - 5u ? pl : (uint16_t)(n - 5u));

			at = (uint16_t)(5u + pl);
			all[0] = 0x35;
			all[1] = ours ? (uint8_t)(sizeof REC + 2u) : 0;
			all[2] = 0x35;
			all[3] = (uint8_t)sizeof REC;
			mcopy(all + 4, REC, sizeof REC);
			total = ours ? (uint16_t)(sizeof REC + 4u) : 2u;
		} else {
			at = 9;                            /* after the record handle */
			all[0] = 0x35;
			all[1] = (uint8_t)sizeof REC;
			mcopy(all + 2, REC, sizeof REC);
			total = (uint16_t)(sizeof REC + 2u);
		}
		if (at + 4u > n)
			return;
		max = (uint16_t)(d[at] << 8 | d[at + 1]);
		at = (uint16_t)(at + 2u);
		at = (uint16_t)(at + 2u + d[at + 1]);  /* the attribute list: all of the record is given whatever it names */
		if (at + 3u <= n && d[at] == 2u)
			off = (uint16_t)(d[at + 1] << 8 | d[at + 2]);
		if (off > total)
			off = total;
		room = s_sdp.mtu > 58u ? 58u - 10u : (uint16_t)(s_sdp.mtu - 10u);   /* header 5, count 2, continuation 3 */
		chunk = (uint16_t)(total - off);
		if (chunk > room)
			chunk = room;
		if (chunk > max)
			chunk = max;
		s_tx[4] = (uint8_t)(pid + 1u);
		s_tx[9] = 0; s_tx[10] = (uint8_t)chunk;
		mcopy(s_tx + 11, all + off, chunk);
		at = (uint16_t)(11u + chunk);
		off = (uint16_t)(off + chunk);
		if (off < total) {
			s_tx[at++] = 2;
			s_tx[at++] = (uint8_t)(off >> 8);
			s_tx[at++] = (uint8_t)off;
		} else
			s_tx[at++] = 0;
		m = (uint16_t)(at - 9u);
	} else {
		s_tx[4] = 0x01;
		s_tx[9] = 0; s_tx[10] = 3;
		m = 2;
	}
	s_tx[7] = (uint8_t)(m >> 8);
	s_tx[8] = (uint8_t)m;
	(void)l2send(s_sdp.rcid, (uint16_t)(5u + m));
}

/* ------------------------------------------------------------------------------------------------- L2CAP */
static Ch_t *by_lcid(uint16_t cid) { return cid == LCID_SIG ? &s_sig : cid == LCID_MED ? &s_med : cid == LCID_SDP ? &s_sdp : 0; }

static void l2_sig(const uint8_t *d, uint16_t n)
{
	while (n >= 4u) {
		uint8_t code = d[0], id = d[1];
		uint16_t len = get16(d + 2);
		const uint8_t *p = d + 4;
		Ch_t *c;

		if ((uint32_t)len + 4u > n)
			return;
		switch (code) {
		case 0x03:                       /* connection response: dcid, scid, result, status */
			c = len >= 8u ? by_lcid(get16(p + 2)) : 0;
			if (!c || c->st != 1)
				break;
			if (get16(p + 4) == 1u)      /* pending */
				break;
			if (get16(p + 4) != 0u) {
				c->st = 0;
				fail(1, (uint8_t)get16(p + 4));
				break;
			}
			c->rcid = get16(p);
			l2_config_req(c);
			break;
		case 0x04:                       /* configuration request: dcid, flags, options */
			c = len >= 4u ? by_lcid(get16(p)) : 0;
			if (!c || !c->st)
				break;
			for (uint16_t i = 4; i + 2u <= len;) {
				if (p[i] == 1u && p[i + 1] == 2u && i + 4u <= len)
					c->mtu = get16(p + i + 2);
				i = (uint16_t)(i + 2u + p[i + 1]);
			}
			{
				uint8_t b[6];

				put16(b, c->rcid);
				put16(b + 2, 0);
				put16(b + 4, 0);
				sig(0x05, id, b, 6);
			}
			c->peer_cfg = true;
			if (c->our_ack && c->st == 2)
				chan_open(c);
			break;
		case 0x05:                       /* configuration response: scid, flags, result */
			c = len >= 6u ? by_lcid(get16(p)) : 0;
			if (!c || c->st != 2)
				break;
			if (get16(p + 4) != 0u) {
				fail(1, (uint8_t)get16(p + 4));
				break;
			}
			c->our_ack = true;
			if (c->peer_cfg)
				chan_open(c);
			break;
		case 0x06: {                     /* disconnection request: dcid, scid */
			c = len >= 4u ? by_lcid(get16(p)) : 0;
			if (c) {
				sig(0x07, id, p, 4);
				c->st = 0;
			}
			break;
		}
		case 0x08:                       /* echo */
			sig(0x09, id, p, len);
			break;
		case 0x0A: {                     /* information request: not supported */
			uint8_t b[4];

			put16(b, len >= 2u ? get16(p) : 0);
			put16(b + 2, 1);
			sig(0x0B, id, b, 4);
			break;
		}
		case 0x02: {                     /* the sink opens a channel to us: only SDP, so it can find our audio source record */
			uint8_t b[8];
			bool ok = len >= 4u && get16(p) == PSM_SDP && !s_sdp.st;

			if (ok) {
				s_sdp.rcid = get16(p + 2);
				s_sdp.st = 2;
				s_sdp.our_ack = s_sdp.peer_cfg = false;
				s_sdp.mtu = 48;
			}
			put16(b, ok ? LCID_SDP : 0);
			put16(b + 2, len >= 4u ? get16(p + 2) : 0);
			put16(b + 4, ok ? 0u : 2u);
			put16(b + 6, 0);
			sig(0x03, id, b, 8);
			if (ok)
				l2_config_req(&s_sdp);
			break;
		}
		default:
			break;
		}
		n = (uint16_t)(n - 4u - len);
		d += 4u + len;
	}
}

static void l2_frame(const uint8_t *f)
{
	uint16_t n = get16(f), cid = get16(f + 2);

	if (cid == CID_SIG)
		l2_sig(f + 4, n);
	else if (cid == LCID_SIG && s_sig.st == 3)
		avdtp_rx(f + 4, n);
	else if (cid == LCID_SDP && s_sdp.st == 3)
		sdp_pdu(f + 4, n);
	/* media packets from the sink: none expected */
}

/* ------------------------------------------------------------------------------------------------- the SPP_ interface that btc.c uses */
void SPP_Init(const SppHost_t *host) { s_h = host; s_up = false; s_secure = false; s_state = A2DP_IDLE; }

void A2DP_Go(void) { s_go = true; s_state = A2DP_LINK; s_err = s_rej = 0; }

static void go_if_ready(void)
{
	if (s_go && s_up && s_secure && s_state == A2DP_LINK) {
		s_ident = s_label = 0;
		s_sig.st = s_med.st = 0;
		s_state = A2DP_L2CAP;
		l2_connect(&s_sig);
	}
}

void SPP_Secure(bool on)
{
	s_secure = on;
	if (on)
		go_if_ready();
}

void SPP_LinkUp(uint16_t handle)
{
	s_handle = handle;
	s_up = true;
	s_secure = false;
	s_sig.st = s_med.st = s_sdp.st = 0;
	s_rx_n = s_rx_need = 0;
	if (s_go)
		s_state = A2DP_LINK;
}

void SPP_LinkDown(void)
{
	s_up = false;
	s_secure = false;
	s_sig.st = s_med.st = s_sdp.st = 0;
	s_rx_n = s_rx_need = 0;
	if (s_state != A2DP_FAILED)
		s_state = A2DP_IDLE;
}

void SPP_Acl(uint16_t handle, uint8_t flags, const uint8_t *data, uint16_t len)
{
	if (!s_up || handle != s_handle)
		return;
	if ((flags & 3u) != 1u) {
		s_rx_n = s_rx_need = 0;
		if (len < 4u || (uint32_t)get16(data) + 4u > sizeof s_rx)
			return;
		s_rx_need = (uint16_t)(get16(data) + 4u);
	} else if (!s_rx_need)
		return;
	if ((uint32_t)s_rx_n + len > s_rx_need)
		len = (uint16_t)(s_rx_need - s_rx_n);
	mcopy(s_rx + s_rx_n, data, len);
	s_rx_n = (uint16_t)(s_rx_n + len);
	if (s_rx_n == s_rx_need) {
		s_rx_n = s_rx_need = 0;
		l2_frame(s_rx);
	}
}

bool SPP_Open(void) { return false; }
int  SPP_Write(const uint8_t *data, uint16_t len) { (void)data; (void)len; return 0; }

/* ------------------------------------------------------------------------------------------------- for the app */
uint8_t A2DP_State(void) { return s_state; }
uint8_t A2DP_Error(void) { return s_err; }
uint8_t A2DP_Reject(void) { return s_rej; }
uint8_t A2DP_Freq(void) { return s_freq; }
uint8_t A2DP_Bitpool(void) { return s_bitpool; }
void    A2DP_SetWanted(uint8_t bitpool) { s_wanted = bitpool; }
void    A2DP_SetStereo(bool on) { s_stereo_want = on; }
bool    A2DP_Stereo(void) { return s_stereo; }
bool    A2DP_Joint(void) { return s_joint; }
bool    A2DP_CanSend(void) { return s_up && s_state == A2DP_STREAM && s_med.st == 3; }

int A2DP_Send(const uint8_t *frames, uint8_t count, uint16_t each)
{
	uint8_t *tx = s_media ? s_media : s_tx;
	uint16_t size = s_media ? s_media_size : (uint16_t)sizeof s_tx;
	uint16_t n = (uint16_t)(13u + (uint32_t)count * each);

	if (!A2DP_CanSend() || !count || n + 4u > size || n > s_med.mtu)
		return -1;
	tx[4] = 0x80;                      /* RTP version 2 */
	tx[5] = 0x60;                      /* payload type */
	tx[6] = (uint8_t)(s_seq >> 8); tx[7] = (uint8_t)s_seq;
	tx[8] = (uint8_t)(s_ts >> 24); tx[9] = (uint8_t)(s_ts >> 16); tx[10] = (uint8_t)(s_ts >> 8); tx[11] = (uint8_t)s_ts;
	tx[12] = tx[13] = tx[14] = 0; tx[15] = 1;   /* a fixed source id */
	tx[16] = count & 0x0Fu;            /* SBC payload header: not fragmented, the number of frames */
	mcopy(tx + 17, frames, (uint16_t)(count * each));
	put16(tx, n);                        /* the L2CAP header */
	put16(tx + 2, s_med.rcid);
	if (s_h->send(s_handle, tx, (uint16_t)(n + 4u)) != 0)
		return -1;
	s_seq++;
	s_ts += 128u * count;
	return 0;
}

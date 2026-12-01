// BITCHAT: what its files share.
#pragma once
#include "app/userapp.h"
extern "C" {
#include "app/monitor.h"
#include "app/scratch.h"
#include "bt/bt.h"
#include "driver/crypt.h"
#include "platform/jl_sdk/bt_le.h"
#include "store/name.h"
}

using u32 = uint32_t;
using u64 = uint64_t;

constexpr int TYPED = 60;                   // characters in a message of ours. A payload of 100 bytes may be compressed by the phone
                                      // before it checks our signature, which would then not fit: ours stay below
constexpr int NICK = NAME_LEN;
constexpr int SAY = 160;                  // of others', shown
constexpr int MSGS = 14;
constexpr int PEERS = 10;
constexpr int LINKS = 3;
constexpr int OUT = 512;                  // one of ours
constexpr int CHATS = 6;                    // private ones at once
constexpr int HANDS = 2;                    // about to be
constexpr int REF = 36;                   // a message's own id, as the phones have it
constexpr int FRAGS = 2;                    // packets in pieces
constexpr int FRAG = 700;
constexpr int PKT = 1280;                 // a packet with its padding
constexpr int MTU = 517;
constexpr u32 RING = 4096u;
constexpr int TXQ = 1536;
constexpr int IN = 1024;                 // the longest packet taken
constexpr u32 FAST = 24u;                  // a connection interval (1.25 ms) below this is too quick for the radio
constexpr u32 ANN_MS = 30000u;

enum { OWN = 7 };                    // the colour of what the radio says; the others' are below it
enum { T_ANNOUNCE = 1, T_MESSAGE = 2, T_LEAVE = 3, T_HANDS = 0x10, T_SECRET = 0x11, T_PIECE = 0x20, T_PING = 0x26, T_PONG = 0x27 };
enum { P_TEXT = 1, P_READ = 2, P_GOT = 3, P_FILE_OLD = 9, P_FILE = 0x20 };            // in a private chat
enum { M_ALL, M_IN, M_NEW, M_WAIT, M_SENT, M_GOT, M_READ, M_FAILED };                 // a message: public; private from others; ours
enum { F_TO = 1, F_SIGNED = 2, F_PACKED = 4, F_ROUTE = 8, F_RSR = 16 };

struct Peer { uint8_t id[8], key[32]; char nick[NICK + 1]; u32 ms; };
// id: with whom, if private. ref: what the receipts name
struct Msg { char who[NICK + 1]; uint8_t color, kind, tries, id[8]; char ref[REF], text[SAY + 1]; };
// when last used; whether it is (a handshake: its step, 1 we began, 2 they did; a packet in pieces: how many); whose
struct Slot { u32 ms; uint8_t on, id[8]; };
struct Chat : Slot {
	// kind, then up to two values with their types and lengths (a 0: just the bytes) into the chat
	bool send(uint8_t kind, const char *a, unsigned an, const char *b, unsigned bn);

	uint8_t tx[32], rx[32], print[32];
	u32     tx_n, rx_n, rx_seen;
};
// e: our key for this one, re: theirs
struct Handshake : Slot {
	void mix(const uint8_t *p, unsigned n);
	bool dh(const uint8_t *mine, const uint8_t *theirs);
	void seal(uint8_t *p, unsigned len);
	bool unseal(uint8_t *p, unsigned len);
	void clear() { memset(static_cast<void *>(this), 0, sizeof *this); }

	uint8_t h[32], ck[32], k[32], e[32], ep[32], re[32];
	u32     n;
};
struct Fragment : Slot { uint8_t who[8]; uint16_t got, size, last; uint8_t b[FRAG]; };

// one link. out: we connected to it, and use its GATT server; else it connected to us and uses ours
struct Link {
	uint8_t *frame(uint16_t cid, unsigned n);              // room for one to go out; 0: none
	void slower();                                         // the side that connected sets the rate: ask it
	void answer(const uint8_t *p, unsigned n);
	void refuse(uint8_t op, uint16_t h, uint8_t why);
	void written(const uint8_t *p, unsigned n);            // to the characteristic: packets, whole or in pieces
	void ask(uint8_t stage, uint8_t op, uint16_t a, uint16_t b, const uint8_t *more, unsigned n);
	void found(const uint8_t *p, unsigned n);              // what their server answered
	void att(const uint8_t *p, unsigned n);
	void l2cap(const uint8_t *p, unsigned n);
	void off(u32 ms);                                      // it goes, and isn't made again for a while
	bool tell(const uint8_t *p, unsigned size);            // a packet, in as many pieces as it takes

	bool     up, out, radio, sub, exec, known;
	uint8_t  stage, asked;            // of finding its characteristic, 0 at the end; how often a slower connection was asked for
	uint8_t  sent;                    // ACL packets, and the controller's word that they are gone
	volatile uint8_t done;
	uint8_t  type, addr[6], id[8];    // id: of who is at the other end
	uint16_t handle, mtu, last, value;   // of its server: the service's last handle, the characteristic's value
	u32      since, tx_ms, in_ms;
	uint16_t l2_n, in_n, tx_n, tx_at, tx_left;   // tx_left: of the frame that has started
	uint8_t  l2[MTU + 8];             // the L2CAP frame coming in
	uint8_t  in[IN];                  // the Bitchat packet coming in
	uint8_t  txq[TXQ];                // L2CAP frames going out, one after another
};
struct Barred { uint8_t addr[6]; u32 until; };   // not to connect to for a while

struct Work {
	// from the controller, in its order: length, kind, connection handle (2), bytes
	volatile uint16_t ring_w, ring_r;
	volatile bool lost;
	Link  *links;
	uint8_t  ring[RING];
	uint8_t  in[PKT];                 // the Bitchat packet being read
	uint16_t in_n;
	uint8_t  out[OUT];
	uint8_t  plain[1024];             // unpacked
	union {                           // never both at once
		Crypt_t c;
		struct {                  // unpacking
			uint16_t count[2][16], symbol[2][288];
			uint8_t  lengths[320];
			uint16_t offs[16];
		};
	};
	// ours
	uint8_t  pool[32], secret[64], pub[32], sk[32], noise[32], id[8];   // sk, noise: of the private chats, noise the public one
	Chat   chat[CHATS];
	Handshake     hs[HANDS];
	Fragment   frag[FRAGS];
	uint8_t  with[8];                 // whose private chat is open
	// chat
	Peer   peer[PEERS];
	Msg    msg[MSGS];               // newest first
	u32      seen[24];                // shown already
	u32      passed[64];              // come already
	Barred    bar[6];
	char     edit[TYPED + 1];
};
static_assert(sizeof(Work) <= SCRATCH_LEN, "too much RAM");

// ---- bitchat.cpp: the state. All of it is 0 again when the app opens; in the background at most 256 bytes are kept
extern Work    *W;
extern Link    *L, *s_l;                      // all of them; the one a packet comes on
extern uint8_t  s_peers, s_msgs, s_scroll;
extern bool     s_dirty;
extern bool     s_adv, s_scan;                // advertising, looking
extern uint8_t  s_try;                        // connecting; 2: called off
extern uint16_t s_bad;
extern u32      s_ann, s_next;
extern u64      s_time;                       // ms since 1970 at s_time_at: the latest anybody said, or when this was written
extern u32      s_time_at;

// ---- inflate.cpp
int inflate(const uint8_t *p, unsigned n);    // into W->plain: its length, -1: it can't be

// ---- link.cpp
extern const uint8_t ADV[27];
inline const uint8_t *const SERVICE = ADV + 5;
bool acl(const uint8_t *p, uint16_t size);    // the controller's: data, events
bool evt(const uint8_t *p, uint16_t n);
void receive();
void search();                                // looks for others, connects to them, keeps itself to be found
void pump();                                  // every link; the controller has 8 places

// ---- mesh.cpp
bool  same(const uint8_t *a, const uint8_t *b, unsigned n);
int   compare(const uint8_t *a, const uint8_t *b);       // of two ids
unsigned long_of(const char *s);
int   whole(const uint8_t *p, unsigned n);    // a packet's length from its first n bytes, 0: not known yet, -1: none of ours
void  packet();                               // W->in, come on s_l
u64   now();
Peer *find(const uint8_t *id);
void  text_of(char *to, const uint8_t *p, unsigned n, unsigned max);
Msg  *add(const char *who);
bool  linked();
bool  send(uint8_t type, const uint8_t *body, unsigned n);
bool  direct(uint8_t type, const uint8_t *id, unsigned n);
void  announce();

// ---- private.cpp
void random32(uint8_t o[32]);
void name_of(char *who, const uint8_t *id);
void greet(const uint8_t *id);
void shake(const uint8_t *id, uint8_t *p, unsigned n);
void whisper(const uint8_t *id, uint8_t *p, unsigned n);
void errands();
// in a table of slots: that one or 0; that one, a free one or the oldest, emptied
__attribute__((noinline)) void *slot_of(void *of, unsigned size, unsigned n, const uint8_t *id);
__attribute__((noinline)) void *slot_for(void *of, unsigned size, unsigned n, const uint8_t *id);
template <class T, unsigned N> T *slot(T (&of)[N], const uint8_t *id) { return static_cast<T *>(slot_of(of, sizeof(T), N, id)); }
template <class T, unsigned N> T *take(T (&of)[N], const uint8_t *id) { return static_cast<T *>(slot_for(of, sizeof(T), N, id)); }
inline Chat *chat_of(const uint8_t *id) { return slot(W->chat, id); }
inline Handshake *hs_of(const uint8_t *id) { return slot(W->hs, id); }

// from here on small rather than fast; each file ends it
#pragma clang attribute push(__attribute__((minsize)), apply_to = function)

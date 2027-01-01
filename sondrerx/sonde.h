// SONDRE RX: what the receiver (sonde_rx.c), the two decoders (sonde_rs41.c, sonde_dfm.c) and the app (sondrerx.c) share.
// Nothing here knows of the radio, so that all of it runs on a PC too.
#ifndef SONDE_H
#define SONDE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { SONDE_NONE, SONDE_RS41, SONDE_DFM, SONDE_KINDS };

// what Tlm_t.has says is known
#define HAS_POS   0x0001u
#define HAS_ALT   0x0002u
#define HAS_WIND  0x0004u
#define HAS_CLIMB 0x0008u
#define HAS_T     0x0010u
#define HAS_RH    0x0020u
#define HAS_P     0x0040u
#define HAS_BATT  0x0080u
#define HAS_TIME  0x0100u                        // UTC
#define HAS_SATS  0x0200u
#define HAS_FREQ  0x0400u                        // the sonde's own word for its frequency (RS41)

typedef struct {
	uint8_t  kind;
	uint16_t has;
	char     id[12];                             // the serial number, "" until it is known
	char     model[12];
	uint32_t frame;                              // the sonde's own counter
	int32_t  lat, lon;                           // 1e-7 degrees
	float    alt, climb, speed, course;          // m (over the ellipsoid), m/s, m/s, degrees the sonde moves to
	float    t, rh, p, batt;                     // C, %, hPa, V
	uint32_t khz;
	uint8_t  h, m, s, sats;
} Tlm_t;

typedef struct {
	uint32_t good, bad, fixed;                   // frames read, frames lost, bytes or bits put right
	uint32_t syncs, lost;                        // lost: the main loop came too late for some samples
	uint32_t news, fixes;                        // count up with each frame read, each position read
	int      cal;                                // RS41: calibration parts heard, of 51
} Stat_t;

extern Tlm_t  gTlm;
extern Stat_t gStat;

// room: SONDE_Room() bytes, 4-aligned; 0 stops it
uint32_t SONDE_Room(void);
void SONDE_Reset(void *room);                    // all forgotten
void SONDE_Retune(void);                         // another frequency: another sonde
void SONDE_Push(const int16_t *x, uint32_t n);   // 24 000 samples a second, in the interrupt
void SONDE_Poll(void);                           // what came since, decoded; from the main loop

// ---- inside ----
#define RS41_LEN   320u
#define RS41_LONG  518u                          // with data of other instruments behind it
#define DFM_BITS   264u                          // a frame without its sync

typedef struct {
	uint8_t  f[RS41_LONG];
	uint16_t len;
	uint8_t  cal[51 * 16];                       // the calibration, sent in 51 parts
	uint8_t  have[51];
	uint8_t  ex[255], lg[256];                   // GF(256)
} Rs41_t;
typedef struct {
	int8_t   soft[DFM_BITS];
	uint32_t ch[9];                              // the measuring channels, 24 bits each
	uint16_t ch_ok;
	uint8_t  top, nul, half, n_same;             // the channel with the serial number in it
	uint16_t sn[2];
	uint32_t last_sn;
	uint8_t  type;                               // 6, 9, 17; 0 not known
	uint8_t  layout;                             // how the position is sent: 2, or 3 and 4; 0 not known
	int32_t  try_lat, try_lon;
	uint8_t  n_try, sec;
	bool     ptype;
} Dfm_t;

void RS41_Init(Rs41_t *r);
void RS41_New(Rs41_t *r);                        // another sonde
bool RS41_Bit(Rs41_t *r, uint32_t k, bool one);  // bit k after the sync; false: the frame is over
void DFM_New(Dfm_t *d);
bool DFM_Bit(Dfm_t *d, uint32_t k, float chip);  // chip k after the sync, about -1 to 1

// sonde_math.c
float  M_Sqrt(float x);
float  M_Log(float x);
float  M_Exp(float x);
void   M_Ecef(const int32_t cm[3], const int16_t cms[3], Tlm_t *t);   // position, height, speeds; has gets what makes sense
#endif

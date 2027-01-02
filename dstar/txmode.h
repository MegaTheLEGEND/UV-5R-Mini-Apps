// What the shared transmitter (shtx.c) needs of a mode. Symbols go out four a byte, the first lowest, each 0..3 for the
// four levels -3 -1 +1 +3.
#ifndef TXMODE_H
#define TXMODE_H
#include <stdbool.h>
#include <stdint.h>
#include "txcfg.h"                       // TXM_BAUD, TXM_GAINS, TXM_MID, TXM_PCM (samples a frame), TXM_ROOM

typedef struct {
	char     from[11], to[11];           // callsigns
#ifdef TXM_MSG
	char     msg[21];                    // a short message sent along
#endif
#ifdef TXM_RPT
	char     rpt1[11], rpt2[11];            // the repeater to go through, and its gateway; empty: direct
#endif
	uint32_t id, dst;                    // numbers
	uint16_t code;                       // the channel's code (NAC, RAN, color code)
	bool     low;
} Call_t;

void     TX_Show(void);                              // the app's: the microphone is being taken, talk now
unsigned TXM_Size(void);                              // bytes of room for the mode and its voice coder
void     TXM_Begin(void *room, const Call_t *c);
unsigned TXM_Start(uint8_t *out);                     // what comes before the voice; back: bytes (TXM_ROOM at most)
unsigned TXM_Frame(const int16_t *pcm, uint8_t *out); // TXM_PCM samples of sound -> a frame's bytes
unsigned TXM_End(uint8_t *out);
#endif

// P25 Phase 2 (two calls on one channel): what the app tells the receiver, and what a call says. See p2rx.c
#ifndef P2_H
#define P2_H
#include "dv.h"
#include "avoice.h"

typedef struct {
	uint16_t tg;                                 // of the call, 0: not said yet
	uint32_t src;
	uint8_t  alg;                                // its encryption as last read: 0x80 clear, 0 not known
	uint8_t  op;                                 // the last checked message: 1 talking begins, 2 it ends, 3 idle, 4 going on, 6 hang time
	uint32_t slots, macs, badmacs;               // bursts of ours; checked messages, and wrong ones
	bool     placed;                             // where in the superframe we are is known
} P2_t;
extern P2_t gP2;

// Before listening: the site's network, system and access code (its scrambling is made from them; the control channel says them), and
// which of the channel's two calls, 0 or 1. enc: the grant said encrypted
void P2_Tune(uint32_t wacn, uint16_t sys, uint16_t nac, unsigned slot, bool enc);
void P2_Control(const uint8_t *m, unsigned n);   // the app's: a checked message of a control channel sent this way, n bytes after its head
void P2_Mend(const int8_t soft[36], uint8_t bits[AVOICE_BITS], int16_t tab[256], AVoiceLast_t *last, const uint8_t mix[36]);
#endif

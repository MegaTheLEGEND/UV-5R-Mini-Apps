// P25 Phase 1 control channel messages (TSBK): the site, the bands, and the calls it hands out. See tsbk.c
#ifndef TSBK_H
#define TSBK_H
#include <stdbool.h>
#include <stdint.h>

#define P25_CALLS 6

typedef struct {
	uint16_t tg;
	uint8_t  opts;              // bit 7 emergency, bit 6 encrypted
	bool     known;             // opts and src are (an update has neither)
	uint32_t src, freq, at;     // freq in 10 Hz, 0: its band is not known yet; at: ms of the last word of it
	uint8_t  slots, slot;       // of its channel: 1, or more with TDMA (Phase 2), and which of them the call is in
} P25Call_t;

typedef struct {
	uint32_t wacn, cc;          // cc: the control channel as the site says it, 10 Hz
	uint16_t sys;
	uint8_t  rfss, site, bands; // bands: how many the site has said (IDEN_UP)
	uint32_t msgs, grants;      // messages taken; grants and updates
	P25Call_t call[P25_CALLS];  // newest first; tg 0: none
} P25_t;

extern P25_t gP25;

void P25_Reset(void);                              // everything forgotten
void P25_Tsbk(const uint8_t m[10], uint32_t now);  // one checked message: LB/P/opcode, maker, 8 bytes (the CRC already taken off)
#endif

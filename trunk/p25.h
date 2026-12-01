// P25 Phase 1 control channels from one bit a symbol. See p25.c
#ifndef P25_H
#define P25_H
#include <stdbool.h>
#include <stdint.h>

#define P25_CALLS 8

typedef struct {
	uint16_t tg;
	uint8_t  opts;              // bit 7 emergency, bit 6 encrypted
	bool     known;             // opts and src are (an update has neither)
	uint32_t src, freq, at;     // freq in 10 Hz, 0: its band is not known yet
} P25Call_t;

typedef struct {
	uint32_t wacn, cc;          // cc: the control channel as the site says it, 10 Hz
	uint16_t sys;
	uint8_t  rfss, site;
	uint16_t syncs, good, fixed, again, bad, other;   // blocks; other: good ones nothing is done with
	uint32_t at;                // ms, the last good block
	P25Call_t call[P25_CALLS];  // newest first; tg 0: none
	bool     news;              // set with each grant, the caller clears it
} P25_t;

extern P25_t gP25;

void P25_Reset(void);                        // everything forgotten
void P25_Word(uint16_t w, uint32_t now);     // 16 bits as the modem gives them, in any order and either way up
void P25_Gap(void);                          // bits were lost
#endif

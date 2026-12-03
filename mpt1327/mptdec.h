// MPT-1327 codewords out of the BK4819's FSK modem (no hardware here: mptdec.c is tested on the PC).
//
// MPT 1327 sends 1200 bits/s of FFSK (1200 Hz and 1800 Hz). A codeword is 64 bits: 48 bits of information, 15 check bits of a
// BCH (63,48) code, x^15 + x^14 + x^13 + x^11 + x^4 + x^2 + 1, and an even parity bit over all 64. A control channel sends
// without a pause: the 16-bit SYNC (0xC4D7) and codewords.
//
// The modem finds the SYNC and gives the bits after it as 16-bit words. Which bit of a word came first, and the polarity,
// aren't known on this radio, so each packet is read the eight ways and every bit position is tried: a codeword is taken
// where its check bits and its parity are right. The counts say which way is the radio's.
#ifndef MPTDEC_H
#define MPTDEC_H

#include <stdbool.h>
#include <stdint.h>

#define MPT_SYNC   0xC4D7u
#define MPT_WAYS   16u                               // 8 bit orders x the last check bit as it is or inverted
#define MPT_MAXCW  8u                                // codewords kept from one packet

typedef struct {
	uint64_t cw[MPT_MAXCW];                          // 64 bits, the first sent highest
	uint16_t at[MPT_MAXCW];                          // where it started, in bits from the SYNC's start
	uint8_t  n, way;
} MptGot_t;

bool     MPT_Check(uint64_t cw, unsigned inv);       // check bits (the last one inverted if inv) and even parity
uint64_t MPT_Make(uint64_t info48, unsigned inv);    // the whole codeword for 48 bits of information (tests, and the SYNC's place)
int      MPT_Bit(const uint16_t *w, unsigned nw, unsigned way, unsigned i);   // bit i of the packet read way (0-7): -1 after it
// The codewords in a packet of nw words, for each way that finds any; hits[way] counts what each way found.
// The SYNC itself goes in front (the modem doesn't keep it), so a codeword starting with it is found too.
unsigned MPT_Scan(const uint16_t *w, unsigned nw, MptGot_t *best, uint32_t hits[MPT_WAYS]);

#endif

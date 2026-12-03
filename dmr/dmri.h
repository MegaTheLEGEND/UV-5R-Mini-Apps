// Between the receiver (dmrrx.c) and what reads its data (dmrdata.c): talker alias, text messages, trunking signalling.
#ifndef DMRI_H
#define DMRI_H
#include "dmr.h"

void *memset(void *to, int v, __SIZE_TYPE__ n);

static inline int  bit(const uint8_t *b, unsigned i) { return b[i >> 3] >> (7u - (i & 7u)) & 1; }
static inline void put(uint8_t *b, unsigned i, int v) { if (v) b[i >> 3] |= (uint8_t)(0x80u >> (i & 7u)); else b[i >> 3] &= (uint8_t)~(0x80u >> (i & 7u)); }
static inline uint32_t field(const uint8_t *b, unsigned at, unsigned n)
{
	uint32_t v = 0;
	while (n--)
		v = v << 1 | (uint32_t)bit(b, at++);
	return v;
}

#define PDU_MAX 384u                         // bytes of one data message; longer ones are let go
#define NMSG    4u

typedef struct {                             // a data message being put together
	bool     on, group, conf, enc, over;
	uint8_t  dpf, sap, poc, blocks, got, fmt;
	uint16_t len;
	uint32_t src, dst;
	uint8_t  buf[PDU_MAX];
} Pdu_t;

typedef struct {
	Pdu_t    pdu[2];
	uint8_t  al[2][28], almask[2];       // the talker alias's four pieces
	uint8_t  mbc[2][12], cont[2][24], ncont[2];
	bool     mbc_on[2];
	uint8_t  cap[2][32], ncap[2];        // a Capacity Plus status in pieces
	bool     cap_on[2];
	DmrMsg_t msg[NMSG];
	uint8_t  path[49][8];                // the rate 3/4 decoder's
	uint8_t  tmp[24];
} DmrData_t;

void DMRD_Reset(DmrData_t *d);
void DMRD_Alias(unsigned t, unsigned piece, const uint8_t b[7]);
void DMRD_AliasClear(unsigned t);
void DMRD_Private(unsigned t);                              // a privacy header
void DMRD_Header(unsigned t, const uint8_t d[12]);          // a data header, its CRC good
void DMRD_Block(unsigned t, unsigned type, const uint8_t *b);   // type 7: 12 bytes; 8, 10: the burst's 33
void DMRD_Csbk(unsigned t, const uint8_t d[12]);
void DMRD_Mbc(unsigned t, const uint8_t d[12], bool header);
#endif

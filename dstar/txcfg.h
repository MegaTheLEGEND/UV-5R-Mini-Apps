// D-STAR's numbers for the shared transmitter: two levels, a bit a symbol
#define TXM_BAUD  4800u
#define TXM_GAINS { 14, 14, 69, 69 }     // from the gain sweep of 2027-01-01 (dv/air/cal)
#define TXM_MID   153u                   // the middle of the levels above the carrier, in 10 Hz
#define TXM_PCM   320u                   // two voice frames of 20 ms
#define TXM_ROOM  192u                   // the start: 756 bits
#define TXM_MSG   1
#define TXM_RPT   1

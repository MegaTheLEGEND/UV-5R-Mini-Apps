// M17's numbers for the shared transmitter
#define TXM_BAUD  4800u
#define TXM_GAINS { 16, 58, 78, 95 }     // from the gain sweep of 2027-01-01 (dv/air/cal)
#define TXM_MID   278u                   // the middle of the levels above the carrier, in 10 Hz
#define TXM_PCM   320u                   // 40 ms a frame
#define TXM_ROOM  96u                    // the most bytes one call gives

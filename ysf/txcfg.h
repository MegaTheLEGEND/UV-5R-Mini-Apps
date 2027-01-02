// YSF's numbers for the shared transmitter
#define TXM_BAUD  4800u
#define TXM_GAINS { 27, 66, 85, 100 }     // from the gain sweep of 2027-01-01 (dv/air/cal)
#define TXM_MID   334u                   // the middle of the levels above the carrier, in 10 Hz
#define TXM_PCM   800u                   // 100 ms a frame: five voice frames
#define TXM_ROOM  128u

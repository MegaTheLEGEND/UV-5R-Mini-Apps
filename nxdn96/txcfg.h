// NXDN96's numbers for the shared transmitter
#define TXM_BAUD  4800u
#define TXM_GAINS { 16, 58, 78, 95 }     // +-2400 and +-800 Hz, as M17's (gain sweep of 2027-01-01, dv/air/cal)
#define TXM_MID   278u                   // the middle of the levels above the carrier, in 10 Hz
#define TXM_PCM   640u                   // 80 ms of voice: a voice frame and a FACCH1 frame
#define TXM_ROOM  96u

// dPMR's numbers for the shared transmitter (the same symbol rate and deviation as NXDN48)
#define TXM_BAUD  2400u
#define TXM_GAINS { 31, 46, 61, 70 }     // from the gain sweep of 2027-01-01 (dv/air/cal)
#define TXM_MID   177u                   // the middle of the levels above the carrier, in 10 Hz
#define TXM_PCM   640u                   // 80 ms: half a superframe's half, four voice frames
#define TXM_ROOM  64u                    // the end: a half and 12 bytes

// P25 Phase 2: what the shared receiver (dv.h) needs to know of it
#ifndef MODE_H
#define MODE_H
#define DV_NAME  "P25-P2"
#define DV_SPS   4u                              // 6000 symbols a second
#define DV_KINDS 1u
#define DV_TWO   0
#define DV_AUTO  1                               // which way up the levels are is found by the sync
#define DV_DUE   0.6f                            // where one is due there is often the slot's number instead: only a real sync counts
#define DV_ALIVE 0.6f
#define DV_TAPS  6u                              // fitted to the wire as measured, for the pulse shapes the signal may have
#define DV_TAP   { 0.083684f, 0.435516f, 0.053628f, 0.000318f, 0.013226f, -0.044529f }
#define DV_VB    21u                             // AVOICE_BITS
#define DV_FRAME 160u
#define DV_WIDE  0x4648u                         // the widest filter tried on the wire: this signal is as wide as the channel
#define MODE_ROOM  1300u
#define VOICE_ROOM 4900u
#define VOICE_AMBE 1
#define VOICE_CLEAR 1
#endif

/* A small SBC encoder for A2DP: one channel, 8 subbands, 16 blocks (128 samples a frame), loudness bit allocation. */
#ifndef SBC_H
#define SBC_H
#include <stdint.h>
#include <stdbool.h>

#define SBC_FRAME_SAMPLES 128

typedef struct {
	float   x[160];                      /* the last 80 input samples, newest first, twice over */
	uint8_t pos;                         /* where they begin */
	float   sb[16][8];                   /* the subband samples of the frame being made (work space) */
	uint8_t freq;                        /* 0: 16 kHz, 1: 32 kHz, 2: 44.1 kHz, 3: 48 kHz */
	uint8_t bitpool;                     /* 2 to 250: quality and size (for both channels together in stereo) */
	uint8_t ch;                          /* 1: mono, 2: stereo with the same sound on both channels */
	uint8_t joint;                       /* stereo sent as joint stereo */
} SbcEnc_t;

void SBC_Init(SbcEnc_t *e, uint8_t freq, uint8_t bitpool);   /* mono */
void SBC_SetJoint(SbcEnc_t *e, bool on);                     /* after SBC_SetStereo: joint stereo, both channels the same */
void SBC_SetStereo(SbcEnc_t *e, bool on);                    /* after SBC_Init */
int  SBC_FrameSize(const SbcEnc_t *e);   /* bytes in a frame: 8 + ceil(16 * bitpool / 8) */
/* 128 samples in, one frame out (SBC_FrameSize bytes); returns the bytes written */
int  SBC_Encode(SbcEnc_t *e, const int16_t *pcm, uint8_t *out);

#endif

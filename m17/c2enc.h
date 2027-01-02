// Codec 2 3200 encoder (c2enc.c). LGPL 2.1: CODEC2-LICENSE.
#ifndef C2ENC_H
#define C2ENC_H
#include <stdint.h>
#include <stdbool.h>
unsigned C2E_Size(void);                              // bytes C2E_Init takes, aligned
void C2E_Init(void *mem);
void C2E_Frame(const int16_t pcm[160], uint8_t out[8]);
#endif

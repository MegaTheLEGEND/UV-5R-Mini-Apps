// The AMBE+2 (3600x2450) voice encoder (ambeq.c): 160 samples at 8 000 a second -> 49 bits, one a byte.
#ifndef AMBEQ_H
#define AMBEQ_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
unsigned AMBEQ_Size(void);                           // bytes AMBEQ_Init takes, aligned
void AMBEQ_Init(void *mem);
void AMBEQ_Frame(int16_t pcm[160], char d[49]);      // pcm is changed
#ifdef __cplusplus
}
#endif
#endif

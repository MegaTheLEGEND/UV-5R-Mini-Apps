// NXDN voice (AMBE+2 3600x2450) to sound, with mbelib (ISC: MBELIB-COPYRIGHT). See avoice.c
#ifndef AVOICE_H
#define AVOICE_H
#include <stdint.h>

#define AVOICE_ROOM 4096u                        // bytes: mbelib's three sets of parameters
void AVOICE_Reset(void *room);                   // AVOICE_ROOM bytes, aligned; 0: off
int  AVOICE_Frame(const uint8_t bits[9], int16_t out[160]);   // one voice frame (72 bits, as nxdnrx.c gives it); 160 samples at 8 kHz
#endif

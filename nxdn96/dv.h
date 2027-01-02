// NXDN's receiver (nxdnrx.c, from the apps repository) as the shared shell sees a receiver (shim.c).
#ifndef DV_H
#define DV_H
#include <stdbool.h>
#include <stdint.h>
#include "avoice.h"
#include "nxdn.h"

typedef struct { uint32_t calls; bool sealed; } Dv_t;
extern Dv_t gDv;
extern bool gDvInvert;

#define DV_ROOM    NXDN_ROOM
#define MODE_ROOM  0u
#define VOICE_ROOM AVOICE_ROOM
#define DV_VB      AVOICE_BITS
#define DV_WIDE    (gNxdn96 ? 0x3028 : 0x4048)

void DV_Reset(void *room);
void DV_Push(const int16_t *x, uint32_t n);
void DV_Poll(void);
void DV_Voice(const uint8_t *bits);              // the shell's
bool MODE_Call(void);
void MODE_Line(unsigned row, char *b);
bool MODE_Who(char *b);
void VOICE_Reset(void *room);
void VOICE_Frame(const uint8_t *bits, int16_t *out);
#endif

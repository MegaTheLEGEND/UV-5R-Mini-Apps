#ifndef MORSE_CW_WATERFALL_H
#define MORSE_CW_WATERFALL_H

#include "app/userapp.h"

void CW_WaterfallOpen(void);
void CW_WaterfallClose(void);
AppsResult_t CW_WaterfallKey(KEY_Code_t k);
void CW_WaterfallTick(bool full);

#endif

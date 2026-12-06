/* Open-UV5R-Mini: the MORSE app's CW RADIO screen (the owner's 1.0.15-p3 CW build's app/paddle.h, adapted to the
 * app API): PTT-A/PTT-B paddles, an iambic keyer, and CW through the guarded RF table's RF_MODE_CW. cw.c. */
#ifndef MORSE_CW_H
#define MORSE_CW_H

#include <stdbool.h>
#include "app/userapp.h"
#include "app/rf.h"

bool CW_Open(const InputFeature_t *in, const RfFeature_t *rf);
bool CW_Active(void);
bool CW_Busy(void);                 /* true while the screen is open: the 2 ms loop and the contacts */
bool CW_Key(KEY_Code_t k);          /* true: the screen took the key */
void CW_Tick(bool full);
void CW_Draw(void);
void CW_Close(void);

#endif

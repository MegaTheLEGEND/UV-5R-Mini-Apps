/* Open-UV5R-Mini: a very small A2DP source (host side). We call a headset or speaker: L2CAP, AVDTP (discover, capabilities, set
 * configuration, open, start) and the media packets. One sink at a time, SBC only, one channel (mono), 44.1 or 48 kHz.
 *
 * It sits where spp.c sits: btc.c calls the same SPP_* functions, so an app takes a2dp.c in place of spp.c.
 * Not tried on a headset yet; tests/a2dp_host.py runs it against a pretend sink on the PC. */
#ifndef BT_A2DP_H
#define BT_A2DP_H

#include <stdint.h>
#include <stdbool.h>
#include "spp.h"

enum {
	A2DP_IDLE, A2DP_LINK, A2DP_L2CAP, A2DP_DISCOVER, A2DP_CAPS, A2DP_CONFIG, A2DP_OPEN, A2DP_MEDIA, A2DP_START, A2DP_STREAM,
	A2DP_FAILED,
};

void    A2DP_Go(void);                   /* when the link is secure, begin: the app calls this before it calls the headset */
uint8_t A2DP_State(void);
uint8_t A2DP_Error(void);                /* what went wrong: 1 L2CAP refused, 2 no sink, 3 no SBC mono 44.1 or 48 kHz, 4 AVDTP rejected (the code in A2DP_Reject) */
uint8_t A2DP_Reject(void);
uint8_t A2DP_Freq(void);                 /* SBC frequency index chosen: 2 for 44.1 kHz, 3 for 48 kHz */
uint8_t A2DP_Bitpool(void);              /* the bitpool the sink takes (the app asks the encoder for it) */
void    A2DP_SetWanted(uint8_t bitpool); /* the bitpool we would like (clamped to the sink's range) */
void    A2DP_SetStereo(bool on);         /* ask for stereo (the same sound on both channels) instead of mono; before the call */
bool    A2DP_Joint(void);                /* the sink was given joint stereo */
bool    A2DP_Stereo(void);               /* the mode the sink was given */
bool    A2DP_CanSend(void);              /* streaming and the controller has room */
/* `count` SBC frames of `each` bytes in one media packet; 0: sent, -1: no room now */
void    A2DP_SetMediaBuffer(uint8_t *p, uint16_t size);   /* room for a media packet: 17 bytes more than its frames */
int     A2DP_Send(const uint8_t *frames, uint8_t count, uint16_t each);

#endif

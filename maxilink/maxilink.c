/* MAXI LINK: a PC talks and listens through the radio, over the programming cable: no sound card, no PTT box. By Tony, IU8UUT, made with
 * Claude. The web page sends the microphone, a file or a tone on the channel in FM; FRN Lite for Windows makes a gateway of it.
 *
 * Made with Open UV-5R Mini: https://github.com/MegaTheLEGEND/Open-UV5R-Mini
 * That the processor can move the carrier by the gain of the chip's frozen tone, the register values for it and the gains' measured
 * frequencies were found by @MegaTheLEGEND for the apps P25 and M17 (https://github.com/MegaTheLEGEND/UV-5R-Mini-Apps); the code here is its own. The screen is MAXI HOME's, whose way to keep
 * and draw letters is from Bandit (cvhviz, https://github.com/cvhviz/Open-UV5R-Mini).
 * Letters: made from Oxanium, Copyright 2019 The Oxanium Project Authors (https://github.com/sevmeyer/oxanium), SIL Open Font License 1.1. */
#define APP_VERSION "1.0"
#define APP_SYSTEM "1.0.30"
#include "app/userapp.h"
#include "app/audiolink.h"
#include "app/monitor.h"
#include "driver/bk4819.h"
#include "driver/gpio.h"
#include "driver/irq.h"
#include "driver/system.h"
#include "board.h"
#include "platform/jl_sdk/fmrx.h"
#include "radio/radio.h"
#include "radio/tones.h"
#include "store/calib.h"

void *malloc(size_t n);
void free(void *p);

typedef struct { uint16_t at; uint8_t w, h; int8_t x, y; uint8_t adv; } Glyph_t;
typedef struct { const uint8_t *bits; const Glyph_t *g; uint8_t last, cap; } Font_t;   /* from the space on; 4 bits a pixel */

static const uint8_t M_B[] = {
5,225,243,2,142,95,114,110,253,254,80,94,31,48,110,253,254,82,142,95,114,5,225,243,0,111,227,10,112,10,123,82,242,0,167,181,154,51,8,222,111,
126,216,3,57,166,167,144,2,242,106,121,0,106,3,239,96,11,255,192,2,246,51,0,47,116,68,33,223,239,246,95,16,246,5,244,63,96,29,255,246,0,55,109,
109,19,1,145,8,225,14,128,63,48,95,16,95,16,63,48,14,112,9,209,2,178,87,7,241,30,112,171,8,208,141,10,176,232,111,38,128,0,226,6,207,201,25,252,
16,198,209,0,134,0,0,184,0,111,255,244,19,186,49,0,168,0,123,181,71,115,56,21,242,0,23,16,6,224,0,185,0,47,64,7,208,0,200,0,63,32,8,192,0,68,
0,0,45,255,193,127,86,245,127,2,245,127,2,245,127,2,245,127,86,245,45,255,193,11,252,0,4,188,0,0,172,0,0,172,0,0,172,0,21,189,81,63,255,243,46,
255,193,21,86,245,0,22,245,44,255,209,127,82,0,127,85,82,127,255,245,46,255,193,21,86,245,2,70,244,9,255,225,1,19,245,37,86,245,62,255,193,0,
142,0,1,232,0,7,242,98,13,162,245,95,135,245,126,238,245,0,2,245,127,255,240,127,85,80,127,102,48,126,238,242,0,2,245,53,86,245,111,255,193,28,
255,176,111,85,64,127,102,48,127,238,242,127,2,245,127,86,245,45,255,193,127,255,245,37,86,245,0,7,242,0,30,160,0,143,32,1,233,0,8,226,0,45,255,
193,127,86,245,111,70,244,47,255,225,127,19,245,127,86,245,45,255,193,45,255,193,127,86,245,127,2,245,79,238,245,4,103,245,21,87,244,30,255,160,
38,21,242,18,0,0,56,21,242,0,223,160,0,63,190,0,8,227,244,0,201,13,128,47,219,237,7,249,154,243,187,0,14,112,63,255,230,63,133,188,63,116,188,
63,255,249,63,81,127,63,133,159,63,255,249,28,255,249,79,117,84,79,48,0,79,48,0,79,48,0,79,117,84,28,255,250,63,255,213,3,248,90,242,63,64,47,
83,244,2,245,63,64,47,83,248,90,242,63,255,213,0,63,255,249,63,133,83,63,116,65,63,255,245,63,81,16,63,133,83,63,255,249,63,255,249,63,133,83,
63,64,0,63,238,228,63,134,98,63,64,0,63,64,0,28,255,253,4,247,85,80,79,50,68,20,243,143,244,79,49,79,68,247,87,244,28,255,255,64,63,64,47,83,
244,2,245,63,116,95,83,255,255,245,63,81,63,83,244,2,245,63,64,47,80,63,67,244,63,67,244,63,67,244,63,64,0,239,246,0,69,246,0,0,246,18,0,246,
127,0,246,127,85,246,45,255,210,63,64,174,19,244,158,48,63,191,80,3,255,245,0,63,137,226,3,244,29,176,63,64,79,80,63,64,0,63,64,0,63,64,0,63,
64,0,63,64,0,63,133,81,63,255,245,63,192,0,191,67,255,64,63,244,63,235,10,239,67,249,245,249,244,63,76,253,63,67,244,95,99,244,63,64,16,63,64,
63,176,12,163,255,80,202,63,221,28,163,246,232,202,63,71,254,163,244,12,250,63,64,79,160,28,255,253,36,247,85,246,79,48,15,116,243,0,247,79,48,
15,116,247,85,246,28,255,253,32,63,255,247,63,133,174,63,64,142,63,169,205,63,203,180,63,64,0,63,64,0,28,255,253,36,247,85,246,79,48,15,116,243,
0,247,79,48,15,116,247,85,246,28,255,253,32,0,30,144,0,0,87,0,63,255,247,3,248,90,224,63,64,142,3,252,189,192,63,171,244,3,244,30,128,63,64,142,
16,45,255,226,127,85,81,127,82,0,44,255,210,0,20,246,37,85,246,95,255,210,191,255,254,69,189,85,0,156,0,0,156,0,0,156,0,0,156,0,0,156,0,63,48,
63,67,243,3,244,63,48,63,67,243,3,244,63,48,63,67,247,87,244,11,255,252,16,188,0,47,87,241,6,242,47,80,188,0,217,14,128,9,228,243,0,79,190,0,
0,239,144,0,172,0,83,2,245,126,1,251,4,242,79,53,255,7,224,31,104,223,74,176,13,156,141,125,128,10,223,90,207,80,7,255,22,255,32,111,48,158,0,
204,79,80,2,254,160,0,11,244,0,4,253,192,1,218,47,112,142,16,127,32,173,0,157,63,82,246,10,218,208,2,255,96,0,174,0,0,157,0,0,157,0,127,255,249,
37,90,245,0,46,144,0,205,16,8,227,0,95,165,83,159,255,251,35,51,49,159,255,247,
};
static const Glyph_t M_G[] = {
{0,0,0,0,0,2},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,7,7,0,0,7},{0,0,0,0,0,0},{25,9,7,0,0,9},{57,7,7,0,0,7},{82,2,4,0,-1,3},{86,4,10,0,-1,4},
{106,3,10,0,-1,4},{121,5,4,0,0,5},{131,6,5,0,1,6},{0,0,0,0,0,0},{146,4,2,0,3,4},{150,3,2,0,5,3},{153,5,9,0,-1,4},{176,6,7,0,0,6},{197,6,7,0,0,6},
{218,6,7,0,0,6},{239,6,7,0,0,6},{260,6,7,0,0,6},{281,6,7,0,0,6},{302,6,7,0,0,6},{323,6,7,0,0,6},{344,6,7,0,0,6},{365,6,7,0,0,6},{386,3,6,0,1,3},
{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{395,7,7,0,0,7},{420,6,7,0,0,7},{441,6,7,0,0,6},
{462,7,7,0,0,7},{487,6,7,0,0,6},{508,6,7,0,0,6},{529,7,7,0,0,7},{554,7,7,0,0,7},{579,3,7,0,0,3},{590,6,7,0,0,6},{611,7,7,0,0,7},{636,6,7,0,0,6},
{657,9,7,0,0,9},{689,7,7,0,0,7},{714,7,7,0,0,7},{739,6,7,0,0,6},{760,7,9,0,0,7},{792,7,7,0,0,7},{817,6,7,0,0,6},{838,6,7,0,0,6},{859,7,7,0,0,7},
{884,7,7,0,0,7},{909,10,7,0,0,10},{944,7,7,0,0,7},{969,6,7,0,0,6},{990,6,7,0,0,6},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},
{1011,6,2,0,7,6},
};
static const Font_t F_M = { M_B, M_G, 95, 7 };

static const uint8_t XL_B[] = {
18,33,159,250,159,250,159,250,6,223,255,254,178,6,255,255,255,255,209,191,254,204,223,255,93,255,64,0,191,247,223,244,0,10,255,125,255,64,0,175,
247,223,244,0,10,255,125,255,64,0,175,247,223,244,0,10,255,125,255,64,0,175,247,223,244,0,10,255,125,255,64,0,191,247,191,254,204,223,255,86,
255,255,255,255,225,6,223,255,254,178,0,2,207,255,243,0,0,191,255,255,48,0,9,204,255,243,0,0,0,14,255,48,0,0,0,239,243,0,0,0,14,255,48,0,0,0,
239,243,0,0,0,14,255,48,0,0,0,239,243,0,0,0,14,255,48,0,0,0,239,243,0,0,0,14,255,48,0,60,204,255,253,204,36,255,255,255,255,243,79,255,255,255,
255,48,9,255,255,254,178,6,255,255,255,255,209,92,204,204,223,255,80,0,0,0,191,247,0,0,0,10,255,112,0,0,2,207,246,0,88,190,255,255,66,223,255,
255,255,160,159,255,255,218,80,12,255,148,16,0,0,223,244,0,0,0,13,255,64,0,0,0,223,253,204,204,204,109,255,255,255,255,247,223,255,255,255,255,
112,9,255,255,254,178,6,255,255,255,255,209,92,204,204,223,255,80,0,0,0,191,247,0,0,0,10,255,112,2,34,34,207,246,1,255,255,255,252,16,31,255,
255,255,112,0,187,187,190,255,48,0,0,0,175,247,0,0,0,10,255,112,0,0,0,191,247,140,204,204,223,255,90,255,255,255,255,225,27,255,255,254,178,0,
0,0,143,249,0,0,0,30,255,80,0,0,6,255,208,0,0,0,223,247,0,0,0,95,254,16,0,0,11,255,128,70,98,3,255,242,10,255,112,175,250,0,175,247,47,255,48,
10,255,120,255,193,17,191,247,223,255,255,255,255,125,255,255,255,255,247,171,187,187,190,255,112,0,0,0,175,247,0,0,0,10,255,112,13,255,255,255,
255,192,13,255,255,255,255,192,13,255,220,204,204,160,13,255,64,0,0,0,13,255,64,0,0,0,13,255,133,85,65,0,13,255,255,255,255,96,13,255,255,255,
255,242,7,136,136,136,239,246,0,0,0,0,175,247,0,0,0,0,175,247,0,0,0,0,191,247,28,204,204,205,255,245,31,255,255,255,255,225,5,239,255,255,235,
32,3,174,255,255,161,2,239,255,255,255,128,159,255,220,204,199,12,255,96,0,0,0,223,244,0,0,0,13,255,133,85,65,0,223,255,255,255,246,13,255,255,
255,255,242,223,249,136,142,255,109,255,64,0,175,247,223,244,0,10,255,125,255,64,0,191,247,191,254,204,223,255,86,255,255,255,255,225,6,223,255,
254,178,0,223,255,255,255,255,125,255,255,255,255,247,188,204,204,206,255,112,0,0,0,175,247,0,0,0,30,255,96,0,0,7,255,225,0,0,1,239,247,0,0,0,
143,254,16,0,0,30,255,112,0,0,9,255,208,0,0,2,255,246,0,0,0,175,253,0,0,0,63,255,80,0,0,11,255,192,0,0,1,239,244,0,0,0,6,223,255,254,178,6,255,
255,255,255,209,191,254,204,223,255,93,255,64,0,191,247,223,244,0,10,255,124,255,98,34,207,246,95,255,255,255,252,17,207,255,255,255,112,175,
253,187,190,255,61,255,64,0,175,247,223,244,0,10,255,125,255,64,0,191,247,191,254,204,223,255,86,255,255,255,255,225,6,223,255,254,178,0,6,223,
255,254,178,6,255,255,255,255,209,191,254,204,223,255,93,255,64,0,191,247,223,244,0,10,255,125,255,64,0,175,247,207,251,136,141,255,120,255,255,
255,255,247,27,255,255,255,255,112,3,85,85,207,247,0,0,0,10,255,112,0,0,0,207,246,60,204,204,223,255,35,255,255,255,255,160,6,255,255,253,112,
0,3,51,51,51,51,50,47,255,255,255,255,251,47,255,255,255,255,251,22,102,102,102,102,100,
};
static const Glyph_t XL_G[] = {
{0,0,0,0,0,5},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},
{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,4,4,1,11,6},{0,0,0,0,0,0},{8,11,15,1,0,13},{91,11,15,1,0,13},{174,11,15,1,0,13},
{257,11,15,1,0,13},{340,11,15,1,0,13},{423,12,15,0,0,13},{513,11,15,1,0,13},{596,11,15,1,0,13},{679,11,15,1,0,13},{762,11,15,1,0,13},
{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},
{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},
{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},
{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{845,12,4,0,16,13},
};
static const Font_t F_XL = { XL_B, XL_G, 95, 15 };

static const uint8_t C2_B[] = {
0,14,246,9,251,0,0,14,246,9,251,0,0,14,246,9,251,0,29,223,254,222,254,219,31,255,255,255,255,253,5,94,249,91,252,85,0,14,246,9,251,0,5,94,249,
91,252,85,31,255,255,255,255,253,29,223,254,222,254,219,0,14,246,9,251,0,0,14,246,9,251,0,0,14,246,9,251,0,5,223,255,250,16,2,255,255,255,243,
0,111,247,68,68,16,7,255,32,0,0,0,111,243,0,0,0,1,223,237,221,221,221,27,255,255,255,255,250,254,102,106,255,118,207,192,0,127,242,12,252,0,7,
255,32,207,212,68,159,242,8,255,255,255,255,32,25,239,255,255,242,0,207,140,248,207,140,248,207,130,33,0,23,0,0,159,193,2,255,176,9,255,48,14,
251,0,79,246,0,127,242,0,175,224,0,191,208,0,207,208,0,191,208,0,175,224,0,127,242,0,79,246,0,14,251,0,9,255,48,2,255,176,0,159,193,0,23,0,3,
96,0,94,243,0,63,251,0,9,255,48,3,255,128,0,207,208,0,143,241,0,111,244,0,79,245,0,79,245,0,79,245,0,111,244,0,143,241,0,207,208,3,255,128,9,
255,48,63,251,0,94,243,0,3,96,0,0,3,253,0,0,16,63,208,1,13,218,254,174,129,239,255,255,251,0,79,255,195,0,8,254,255,48,1,239,72,251,0,3,96,8,
16,0,9,216,0,0,0,191,144,0,0,11,249,0,7,136,223,200,134,223,255,255,255,201,187,239,219,184,0,11,249,0,0,0,191,144,0,0,11,249,0,0,0,18,16,0,61,
221,221,100,255,255,246,21,85,85,32,155,176,207,241,207,241,0,0,9,198,0,0,14,248,0,0,79,243,0,0,175,192,0,1,255,112,0,6,255,16,0,11,251,0,0,47,
245,0,0,127,225,0,0,223,144,0,3,255,64,0,9,253,0,0,14,248,0,0,95,242,0,0,75,192,0,0,26,239,255,233,26,255,255,255,249,239,215,119,239,223,250,
0,12,254,255,160,0,207,239,250,0,12,254,255,160,0,207,239,250,0,12,254,255,160,0,207,239,250,0,12,254,239,215,119,239,218,255,255,255,249,26,
239,255,233,16,6,255,255,32,0,255,255,242,0,7,124,255,32,0,0,159,242,0,0,9,255,32,0,0,159,242,0,0,9,255,32,0,0,159,242,0,0,9,255,32,0,0,159,242,
0,55,124,255,135,87,255,255,255,251,127,255,255,255,176,61,255,255,233,26,255,255,255,249,71,119,119,239,208,0,0,12,254,0,0,0,223,224,21,139,
239,252,78,255,255,255,76,255,253,167,32,255,193,0,0,15,250,0,0,0,255,215,119,119,111,255,255,255,254,255,255,255,255,224,61,255,255,233,26,255,
255,255,249,71,119,119,239,208,0,0,12,254,0,0,0,207,224,109,221,223,248,7,255,255,254,32,73,153,158,252,0,0,0,207,224,0,0,12,254,103,119,119,
239,220,255,255,255,249,78,255,255,234,16,0,4,255,112,0,0,191,243,0,0,47,251,0,0,9,255,64,0,1,255,192,18,32,143,246,12,254,30,253,0,207,230,255,
112,12,254,223,247,102,223,239,255,255,255,254,255,255,255,255,225,17,17,28,254,0,0,0,207,224,15,255,255,255,245,15,255,255,255,245,15,253,119,
119,114,15,250,0,0,0,15,251,34,33,0,15,255,255,255,178,15,255,255,255,250,5,85,85,94,253,0,0,0,12,254,0,0,0,12,254,23,119,119,126,253,63,255,
255,255,249,9,255,255,254,145,7,223,255,248,7,255,255,255,243,223,231,119,119,31,251,0,0,0,255,178,34,16,15,255,255,255,178,255,255,255,255,175,
252,85,94,253,255,160,0,207,239,250,0,12,254,239,215,119,239,218,255,255,255,249,26,239,255,233,16,255,255,255,255,239,255,255,255,254,119,119,
119,223,224,0,0,13,254,0,0,5,255,160,0,0,223,243,0,0,111,250,0,0,13,255,32,0,7,255,144,0,1,239,226,0,0,143,248,0,0,30,254,16,0,6,255,112,0,0,
26,239,255,233,26,255,255,255,249,239,215,119,239,223,250,0,12,254,255,176,0,207,233,255,221,223,248,63,255,255,254,45,254,153,158,251,255,160,
0,207,239,250,0,12,254,255,215,119,239,218,255,255,255,249,26,239,255,234,16,26,239,255,233,26,255,255,255,249,239,215,119,239,223,250,0,12,254,
255,160,0,207,239,253,85,93,254,191,255,255,255,226,207,255,255,254,0,18,34,207,224,0,0,12,254,55,119,120,255,199,255,255,255,246,27,255,255,
198,0,207,241,207,241,155,176,0,0,0,0,0,0,0,0,155,176,207,241,207,241,0,0,239,255,128,0,0,0,79,255,252,0,0,0,8,255,191,242,0,0,0,223,196,255,
112,0,0,63,248,14,251,0,0,7,255,48,175,241,0,0,207,224,5,255,96,0,47,250,17,47,250,0,6,255,255,255,255,225,0,191,255,255,255,255,80,31,252,102,
102,111,249,5,255,96,0,0,207,224,143,242,0,0,8,255,32,127,255,255,254,145,7,255,255,255,255,128,127,249,119,126,252,7,255,64,0,223,208,127,244,
0,13,253,7,255,237,221,255,96,127,255,255,255,244,7,255,169,153,207,225,127,244,0,7,255,71,255,64,0,127,244,127,249,119,123,255,55,255,255,255,
255,208,127,255,255,255,195,0,7,223,255,255,228,95,255,255,255,253,159,248,119,119,118,175,241,0,0,0,175,241,0,0,0,175,241,0,0,0,175,241,0,0,
0,175,241,0,0,0,175,241,0,0,0,175,241,0,0,0,159,248,119,119,118,95,255,255,255,253,7,223,255,255,228,127,255,255,235,80,7,255,255,255,255,144,
127,249,119,142,255,71,255,64,0,63,249,127,244,0,0,239,199,255,64,0,14,252,127,244,0,0,239,199,255,64,0,14,252,127,244,0,0,239,199,255,64,0,63,
249,127,249,119,142,255,71,255,255,255,255,144,127,255,255,235,80,0,127,255,255,255,247,127,255,255,255,247,127,249,119,119,115,127,244,0,0,0,
127,244,0,0,0,127,254,221,221,192,127,255,255,255,208,127,250,153,153,128,127,244,0,0,0,127,244,0,0,0,127,249,119,119,115,127,255,255,255,247,
127,255,255,255,247,127,255,255,255,247,127,255,255,255,247,127,249,119,119,115,127,244,0,0,0,127,244,0,0,0,127,248,85,85,64,127,255,255,255,
208,127,255,255,255,208,127,245,34,34,32,127,244,0,0,0,127,244,0,0,0,127,244,0,0,0,127,244,0,0,0,7,223,255,255,249,5,255,255,255,255,244,159,
248,119,119,119,42,255,16,0,0,0,175,241,0,0,0,10,255,16,141,221,216,175,241,9,255,255,154,255,16,89,159,249,175,241,0,1,255,154,255,16,0,31,249,
159,248,119,120,255,149,255,255,255,255,249,7,223,255,255,255,144,127,244,0,0,239,199,255,64,0,14,252,127,244,0,0,239,199,255,64,0,14,252,127,
244,0,0,239,199,255,237,221,223,252,127,255,255,255,255,199,255,169,153,158,252,127,244,0,0,239,199,255,64,0,14,252,127,244,0,0,239,199,255,64,
0,14,252,127,244,0,0,239,192,127,244,127,244,127,244,127,244,127,244,127,244,127,244,127,244,127,244,127,244,127,244,127,244,127,244,0,47,255,
255,242,0,47,255,255,242,0,23,119,207,242,0,0,0,159,242,0,0,0,159,242,0,0,0,159,242,0,0,0,159,242,187,128,0,159,242,255,160,0,159,242,255,160,
0,159,242,239,215,119,223,241,175,255,255,255,192,26,239,255,235,32,127,244,0,9,255,128,127,244,0,127,252,16,127,244,6,255,209,0,127,244,79,254,
32,0,127,247,239,227,0,0,127,255,255,128,0,0,127,255,255,243,0,0,127,255,159,252,0,0,127,248,9,255,112,0,127,244,1,223,243,0,127,244,0,79,252,
0,127,244,0,9,255,128,127,244,0,1,223,241,127,244,0,0,7,255,64,0,0,127,244,0,0,7,255,64,0,0,127,244,0,0,7,255,64,0,0,127,244,0,0,7,255,64,0,0,
127,244,0,0,7,255,64,0,0,127,249,119,119,103,255,255,255,253,127,255,255,255,208,127,254,16,0,0,47,255,87,255,248,0,0,9,255,245,127,255,225,0,
1,239,255,87,255,255,112,0,143,255,245,127,255,253,0,30,255,255,87,255,175,246,7,255,175,245,127,244,239,209,239,213,255,87,255,71,255,175,246,
95,245,127,244,30,255,253,5,255,87,255,64,143,255,112,95,245,127,244,1,239,225,5,255,87,255,64,3,83,0,95,245,127,244,0,0,0,5,255,80,127,252,0,
0,95,246,127,255,96,0,95,246,127,255,225,0,95,246,127,255,249,0,95,246,127,254,255,48,95,246,127,246,255,192,95,246,127,244,143,246,95,246,127,
244,13,254,111,246,127,244,4,255,239,246,127,244,0,175,255,246,127,244,0,46,255,246,127,244,0,7,255,246,127,244,0,0,223,246,7,223,255,255,234,
21,255,255,255,255,250,159,248,119,119,223,234,255,16,0,11,255,175,241,0,0,191,250,255,16,0,11,255,175,241,0,0,191,250,255,16,0,11,255,175,241,
0,0,191,250,255,16,0,11,255,159,248,119,119,223,229,255,255,255,255,250,7,223,255,255,234,16,127,255,255,254,162,7,255,255,255,255,176,127,249,
119,125,255,7,255,64,0,175,241,127,244,0,10,255,23,255,64,0,175,241,127,250,153,158,255,7,255,255,255,255,160,127,254,221,220,145,7,255,64,0,
0,0,127,244,0,0,0,7,255,64,0,0,0,127,244,0,0,0,0,7,223,255,255,234,21,255,255,255,255,250,159,248,119,119,223,234,255,16,0,11,255,175,241,0,0,
191,250,255,16,0,11,255,175,241,0,0,191,250,255,16,0,11,255,175,241,0,0,191,250,255,16,0,11,255,159,248,119,119,223,229,255,255,255,255,250,7,
223,255,255,250,16,0,0,11,255,48,0,0,0,79,250,0,0,0,0,173,192,127,255,255,254,162,7,255,255,255,255,176,127,249,119,125,255,7,255,64,0,175,241,
127,244,0,10,255,23,255,64,0,175,241,127,254,238,239,254,7,255,255,255,255,96,127,250,138,255,128,7,255,64,30,253,16,127,244,0,143,247,7,255,
64,1,239,225,127,244,0,7,255,64,26,239,255,253,48,175,255,255,255,176,239,215,119,119,80,255,160,0,0,0,255,193,0,0,0,207,255,218,115,0,78,255,
255,255,112,1,88,190,255,224,0,0,0,175,242,0,0,0,159,242,119,119,119,223,241,255,255,255,255,192,111,255,255,235,32,143,255,255,255,255,241,143,
255,255,255,255,241,71,119,207,248,119,113,0,0,159,242,0,0,0,0,159,242,0,0,0,0,159,242,0,0,0,0,159,242,0,0,0,0,159,242,0,0,0,0,159,242,0,0,0,
0,159,242,0,0,0,0,159,242,0,0,0,0,159,242,0,0,0,0,159,242,0,0,159,242,0,0,255,185,255,32,0,15,251,159,242,0,0,255,185,255,32,0,15,251,159,242,
0,0,255,185,255,32,0,15,251,159,242,0,0,255,185,255,32,0,15,251,159,242,0,0,255,185,255,32,0,15,251,143,249,119,120,255,164,255,255,255,255,246,
6,223,255,255,216,0,143,243,0,0,12,254,95,247,0,0,47,251,31,252,0,0,111,247,12,255,16,0,175,242,7,255,80,0,239,208,3,255,144,3,255,128,0,223,
224,8,255,64,0,159,243,12,254,0,0,79,247,31,250,0,0,30,251,95,246,0,0,11,255,207,241,0,0,6,255,255,192,0,0,2,255,255,112,0,95,243,0,0,0,0,0,63,
246,79,246,0,5,187,80,0,111,245,31,249,0,9,255,160,0,159,242,13,252,0,13,255,224,0,207,224,10,255,16,47,255,242,0,239,176,7,255,48,95,255,246,
3,255,112,4,255,96,159,237,249,6,255,64,1,255,144,207,170,253,9,255,16,0,223,193,255,118,255,44,253,0,0,175,245,255,51,255,110,250,0,0,127,252,
254,0,239,207,247,0,0,63,255,251,0,191,255,244,0,0,31,255,248,0,127,255,241,0,31,251,0,0,143,244,9,255,96,3,255,192,1,223,225,12,255,32,0,79,
250,127,247,0,0,9,255,255,192,0,0,1,223,255,32,0,0,0,159,252,0,0,0,3,255,255,96,0,0,12,254,223,226,0,0,143,247,79,251,0,3,255,192,9,255,96,12,
255,48,1,223,226,95,247,0,0,95,248,143,244,0,0,159,242,47,251,0,2,255,192,9,255,64,10,255,64,2,255,192,47,251,0,0,159,244,175,243,0,0,30,253,
255,160,0,0,8,255,255,48,0,0,1,239,250,0,0,0,0,159,243,0,0,0,0,143,243,0,0,0,0,143,243,0,0,0,0,143,243,0,0,0,0,143,243,0,0,15,255,255,255,255,
112,255,255,255,255,247,7,119,119,143,255,48,0,0,11,255,112,0,0,7,255,176,0,0,3,255,209,0,0,1,223,244,0,0,0,175,247,0,0,0,127,251,0,0,0,63,254,
16,0,0,29,255,167,119,119,83,255,255,255,255,250,63,255,255,255,255,160,39,119,119,119,119,20,255,255,255,255,243,59,187,187,187,187,32,
};
static const Glyph_t C2_G[] = {
{0,0,0,0,0,5},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,12,13,0,0,13},{0,0,0,0,0,0},{0,0,0,0,0,0},{78,11,13,1,0,13},{150,3,6,1,-1,5},{159,6,19,1,-2,7},
{216,6,19,0,-2,7},{273,9,8,0,0,10},{309,9,10,1,2,11},{0,0,0,0,0,0},{354,7,3,0,6,7},{365,4,3,1,10,5},{371,8,15,0,-1,8},{431,9,13,1,0,11},
{490,9,13,1,0,11},{549,9,13,1,0,11},{608,9,13,1,0,11},{667,9,13,1,0,11},{726,10,13,0,0,11},{791,9,13,1,0,11},{850,9,13,1,0,11},{909,9,13,1,0,11},
{968,9,13,1,0,11},{1027,4,10,1,3,5},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{1047,13,13,0,0,13},
{1132,11,13,1,0,12},{1204,10,13,1,0,12},{1269,11,13,1,0,13},{1341,10,13,1,0,11},{1406,10,13,1,0,11},{1471,11,13,1,0,13},{1543,11,13,1,0,13},
{1615,4,13,1,0,6},{1641,10,13,1,0,12},{1706,12,13,1,0,13},{1784,9,13,1,0,10},{1843,15,13,1,0,17},{1941,12,13,1,0,14},{2019,11,13,1,0,13},
{2091,11,13,1,0,12},{2163,11,16,1,0,13},{2251,11,13,1,0,12},{2323,10,13,1,0,11},{2388,12,13,0,0,12},{2466,11,13,1,0,13},{2538,12,13,0,0,12},
{2616,18,13,0,0,18},{2733,12,13,0,0,12},{2811,12,13,0,0,12},{2889,11,13,0,0,11},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},{0,0,0,0,0,0},
{2961,11,3,0,14,11},
};
static const Font_t F_C2 = { C2_B, C2_G, 95, 13 };

/* ---- colors */
#define C_BG    RGB565(0, 0, 0)
#define C_TEXT  RGB565(255, 255, 255)
#define C_SOFT  RGB565(92, 200, 255)
#define C_RX    RGB565(46, 230, 160)
#define C_TX    RGB565(255, 72, 80)
#define C_WARN  RGB565(255, 176, 32)
#define C_GREY  RGB565(150, 164, 182)
#define C_OFF   RGB565(28, 35, 45)
#define C_CARD  RGB565(16, 24, 34)
#define L 3                              /* the first column of text, and the one after the last */
#define R 125

/* ---- a band of the screen is a list of parts, drawn row by row, and only when something in it changed: no flicker */
enum { P_BOX, P_TEXT, P_BAR };
typedef struct { const char *s; const Font_t *f; int16_t x, y; uint16_t c; uint8_t w, h, r, kind; } Part_t;
#define PARTS 42
static Part_t  *s_part;                  /* PARTS of them, on the heap */
static uint8_t  s_n;
enum { B_TOP, B_HEAD, B_BIG, B_FREQ, B_PILLS, B_METER, B_SCAN, BANDS };
static uint32_t s_sum[BANDS];
static bool     s_all;                   /* draw every band, one a turn: */
static uint8_t  s_dirty;                 /* those still to draw, */
static uint16_t *s_line;                 /* a row of the screen, and the zone's channels after it (the heap: apps have few variables) */
static bool     s_sent, s_more;          /* one was sent this turn; others wait */
static bool     s_night;                 /* amber on black, and the light low */

/* at night every color is an amber as bright as it was: no blue and no white */
static uint16_t shade(uint16_t c)
{
	unsigned r = c >> 11, g = c >> 6 & 31u, b = (c & 31u) * 3u / 4u;

	if (!s_night)
		return c;
	r = r > g ? r : g;
	r = r > b ? r : b;
	return (uint16_t)(r << 11 | r * 7u / 8u << 5);
}

/* the screen and the keys small, to fit 48 KB; the letters, the decoder and the voice as usual */
#ifdef __clang__
#pragma clang attribute push(__attribute__((minsize)), apply_to=function)
#endif
static void copy(char *d, const char *s, unsigned n)
{
	while (n-- > 1u && *s)
		*d++ = *s++;
	*d = 0;
}

static uint16_t mix(uint16_t b, uint16_t a, unsigned n, unsigned of)
{
	unsigned m = of - n;
	return (uint16_t)((((b >> 11) * m + (a >> 11) * n) / of) << 11 | (((b >> 5 & 63u) * m + (a >> 5 & 63u) * n) / of) << 5
	                  | ((b & 31u) * m + (a & 31u) * n) / of);
}

static const Glyph_t *glyph(const Font_t *f, char c)
{
	uint8_t u = (uint8_t)c;
	if (u >= 'a' && u <= 'z' && u > f->last)
		u = (uint8_t)(u - 32u);
	if (u < 32u || u > f->last || !f->g[u - 32u].adv)
		u = 32;
	return &f->g[u - 32u];
}

static int width(const Font_t *f, const char *s)
{
	int w = 0;
	for (; *s; s++)
		w += glyph(f, *s)->adv;
	return w;
}

static void part(unsigned kind, int x, int y, int w, int h, int r, uint16_t c)
{
	Part_t *p = &s_part[s_n < PARTS - 1 ? s_n++ : s_n];
	p->kind = (uint8_t)kind;
	p->x = (int16_t)x;
	p->y = (int16_t)y;
	p->w = (uint8_t)w;
	p->h = (uint8_t)h;
	p->r = (uint8_t)r;
	p->c = c;
	p->s = 0;
	p->f = 0;
}

static void box(int x, int y, int w, int h, int r, uint16_t c) { part(P_BOX, x, y, w, h, r, c); }

/* s stays as it is until the band is sent. -> the x after it */
static int text(const Font_t *f, const char *s, int x, int y, uint16_t c)
{
	Part_t *p = &s_part[s_n < PARTS - 1 ? s_n : PARTS - 1];
	part(P_TEXT, x, y, 0, f->cap, 16, c);
	p->s = s;
	p->f = f;
	return x + width(f, s);
}

/* in the middle of the line, as large as fits 122 pixels, most / 16 at the largest; its middle at y */
static int size_of(const Font_t *f, const char *s, int most)
{
	int w = width(f, s), n = w ? 122 * 16 / w : 16;
	return n > most ? most : n;
}

static void large(const Font_t *f, const char *s, int size, int y, uint16_t c)
{
	Part_t *p = &s_part[s_n < PARTS - 1 ? s_n : PARTS - 1];
	(void)text(f, s, 64 - width(f, s) * size / 32, y - f->cap * size / 32, c);
	p->r = (uint8_t)size;
}

static void text_r(const Font_t *f, const char *s, int end, int y, uint16_t c) { text(f, s, end - width(f, s), y, c); }

/* 13 high, soft: the color, and it again dark behind; -> the x after it and a gap */
static int badge_w(const char *s) { int w = width(&F_M, s) + 6; return w < 14 ? 14 : w; }
static int badge(const char *s, int x, uint16_t c)
{
	int w = badge_w(s);
	box(x, 101, w, 13, 4, mix(C_BG, c, 3, 10));
	text(&F_M, s, x + (w - width(&F_M, s) + 1) / 2, 104, c);
	return x + w + 2;
}

static unsigned root(unsigned v)
{
	unsigned r = 0;
	for (unsigned b = 256u; b; b >>= 1)
		if ((r + b) * (r + b) <= v)
			r += b;
	return r;
}

static void row_box(const Part_t *p, int y, uint16_t *l)
{
	int dy = y - p->y, r = p->r, x1 = p->x + p->w;

	if (dy < 0 || dy >= p->h)
		return;
	if (p->h - 1 - dy < dy)
		dy = p->h - 1 - dy;
	for (int x = p->x < 0 ? 0 : p->x; x < x1 && x < 128; x++) {
		int dx = x - p->x, e = x1 - 1 - x;
		dx = e < dx ? e : dx;
		if (dx < r && dy < r) {          /* a round corner, smooth: how much of the pixel is in it, of 16 */
			int a = 2 * (r - dx) - 1, b = 2 * (r - dy) - 1, v = 16 * r + 8 - (int)root((unsigned)(64 * (a * a + b * b)));
			v = v < 0 ? 0 : v > 16 ? 16 : v;
			l[x] = mix(l[x], p->c, (unsigned)v, 16);
		} else
			l[x] = p->c;
	}
}

#ifdef __clang__
#pragma clang attribute pop
#endif
/* A letter's pixel at x, y of its box, 0-15 */
static int cov(const Font_t *f, const Glyph_t *g, int x, int y)
{
	if (x < 0 || y < 0 || x >= g->w || y >= g->h)
		return 0;
	unsigned at = (unsigned)(y * g->w + x), b = f->bits[g->at + at / 2u];
	return (int)(at & 1u ? b & 15u : b >> 4);
}

/* Text at r / 16 of its size. A larger one is drawn between the pixels of the letter and its edge made sharp again: smooth, no blocks */
static void row_text(const Part_t *p, int y, uint16_t *l)
{
	int s = p->r, at = p->x * 16;            /* the pen, in 1/16 pixel */

	for (const char *q = p->s; *q && at < 128 * 16; q++) {
		const Glyph_t *g = glyph(p->f, *q);
		int sy = ((2 * (y - p->y) + 1) * 128 * 16) / s - 128 - g->y * 256;   /* in the letter, in 1/256 pixel */
		if (g->w && sy > -256 && sy < g->h * 256) {
			int x0 = (at + g->x * s) / 16 - 1, x1 = (at + (g->x + g->w) * s) / 16 + 1, iy = sy >> 8, fy = sy & 255;
			for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < 128; x++) {
				int sx = ((32 * x + 16 - 2 * at) * 128) / s - 128 - g->x * 256, ix = sx >> 8, fx = sx & 255, v;
				if (sx <= -256 || sx >= g->w * 256)
					continue;
				v = (cov(p->f, g, ix, iy) * (256 - fx) + cov(p->f, g, ix + 1, iy) * fx) * (256 - fy)
				    + (cov(p->f, g, ix, iy + 1) * (256 - fx) + cov(p->f, g, ix + 1, iy + 1) * fx) * fy;
				v >>= 12;                    /* 0-240 */
				if (s > 16)
					v = (v - 112) * s / 12 + 112;
				if (v > 0)
					l[x] = mix(l[x], p->c, v > 240 ? 240u : (unsigned)v, 240);
			}
		}
		at += g->adv * s;
	}
}

#ifdef __clang__
#pragma clang attribute push(__attribute__((minsize)), apply_to=function)
#endif
/* the meter: 32 bars, r of them lit, green to red ; c: 0 a signal, 3 the scan: a light that runs */
#define BARS 32
static void row_bar(const Part_t *p, int y, uint16_t *l)
{
	if (y < p->y || y >= p->y + p->h)
		return;
	for (int i = 0; i < BARS; i++) {
		int far = (p->r - i) & (BARS - 1), x = 1 + 4 * i;
		uint16_t c = p->c == 3u ? mix(C_OFF, C_WARN, far < 8 ? 8u - (unsigned)far : 0u, 8) : i >= p->r ? C_OFF
		             : i < 16 ? C_RX : mix(C_RX, C_TX, (unsigned)i - 15u, 16);
		l[x] = l[x + 1] = l[x + 2] = c;
	}
}

static void band(unsigned id, int y, int h)
{
	uint32_t sum = 7u;

	for (unsigned i = 0; i < s_n; i++) {
		const Part_t *p = &s_part[i];
		sum = sum * 31u + ((uint32_t)p->kind << 24 | (uint32_t)p->w << 16 | (uint32_t)p->h << 8 | p->r);
		sum = sum * 31u + ((uint32_t)(uint16_t)p->x << 16 | (uint16_t)p->y);
		sum = sum * 31u + p->c;
		for (const char *s = p->s; s && *s; s++)
			sum = sum * 31u + (uint8_t)*s;
	}
	if ((s_dirty >> id & 1u) || s_sum[id] != sum) {
		uint16_t *l = s_line;
		if (s_sent || !l) {
			s_more = true;
			s_n = 0;
			return;
		}
		s_sent = true;
		s_dirty &= (uint8_t)~(1u << id);
		s_sum[id] = sum;
		ST7735S_SetWindow(0, (uint8_t)y, 128, (uint8_t)h);
		for (int r = y; r < y + h; r++) {
			for (int x = 0; x < 128; x++)
				l[x] = C_BG;
			for (unsigned i = 0; i < s_n; i++) {
				const Part_t *p = &s_part[i];
				if (p->kind == P_BOX)
					row_box(p, r, l);
				else if (p->kind == P_TEXT)
					row_text(p, r, l);
				else
					row_bar(p, r, l);
			}
			for (int x = 0; x < 128; x++)
				ST7735S_PushPixel(shade(l[x]));
		}
		ST7735S_End();
	}
	s_n = 0;
}

/* ---- texts */
static char *put(char *d, const char *s)
{
	while (*s)
		*d++ = *s++;
	*d = 0;
	return d;
}

static char *num(char *d, unsigned v, unsigned digits)   /* at least so many digits */
{
	char b[10];
	unsigned n = 0;
	do
		b[n++] = (char)('0' + v % 10u);
	while ((v /= 10u) || n < digits);
	while (n)
		*d++ = b[--n];
	*d = 0;
	return d;
}

/* f in 10 Hz units: "145.750", the last two digits only when there are any */
static char *mhz(char *d, uint32_t f)
{
	d = put(num(d, f / 100000u, 1), ".");
	d = num(d, f / 100u % 1000u, 3);
	if (f % 100u)
		d = num(d, f % 100u, 2);
	return d;
}

static char *clock_text(char *d, uint32_t ms) { return num(put(num(d, ms / 60000u, 1), ":"), ms / 1000u % 60u, 2); }

/* ---- the state */
#define RATE   16000u                    /* times a second the carrier is moved: twice a sample, half way between */
#define RING   4096u                     /* samples waiting, half a second */
#define FIRST  1200u                     /* 150 ms there before they go out, so a late line makes no gap */
#define BLOCK  240u                      /* samples a line: 30 ms */
#define MID    3500                      /* Hz over the carrier of the freezed tone: the middle of the swing */
#define DMA_N  512u                     /* the cable: a burst, */
#define GOT_N  4096u                     /* and what waits to be read */
#define LUT    800u                      /* 8 Hz each */
#define NO_MORE 700u                     /* ms without a line: the PC is gone */
#define TX_MOST 55000u                   /* ms; the system ends an app's transmission at 60 s */

static const MenuFeature_t    *s_menu;
static const LightFeature_t   *s_light;
static const RxAudioFeature_t *s_audio;

static struct {
	int16_t ring[RING];                  /* Hz from the middle, times 8 */
	uint8_t dma[2][DMA_N] __attribute__((aligned(4)));
	uint8_t got[GOT_N];
	uint8_t lut[LUT];                    /* the gain that gives n * 8 Hz */
} *T;
static uint16_t s_level_of[128];         /* and what each gain gives, in Hz */
static volatile uint32_t s_in, s_out, s_gaps;
static volatile uint8_t  s_play;
static uint8_t  s_half;
static int32_t  s_err;
static volatile uint32_t s_isr, s_isr_n, s_isr_most;

static uint8_t  s_tx;                    /* 0 no, 1 on the air, 2 its end: what is left goes out */
static bool     s_ask, s_end, s_pc, s_rx, s_pcm, s_draw;
static uint8_t  s_power, s_seq, s_state, s_batt, s_vu;
static uint16_t s_lost, s_lines;
static uint32_t s_line_t, s_tx_t, s_pc_t, s_draw_t, s_since, s_note_t, s_vu_t;
static const char *s_why;
static char     s_note[16];
static int16_t  s_dbm;
static int32_t  s_x1, s_lp, s_env, s_ph;
static uint32_t s_vector, s_prd;
static uint16_t s_old[5];
static bool     s_busy;                  /* the system did not give the sound */

static uint32_t ms(void)                 /* the app's clock goes slow in a busy turn: this one does not */
{
	static uint32_t last, rest, total;
	uint32_t now = SYSTEM_Raw(), per = SYSTEM_TicksPerSec() / 1000u;

	if (per) {
		rest += now - last;
		last = now;
		total += rest / per;
		rest %= per;
	}
	return total;
}

static void note(const char *t) { copy(s_note, t, sizeof s_note); s_note_t = ms() | 1u; s_draw = true; }

/* ---- FM out of the processor
 * As the app M17 3.1 sends its symbols (m17/shtx.c, UV-5R-Mini-Apps): the chip's tone is frozen at its top, and its gain is then how
 * far the carrier stands from the channel. A timer moves it; here 16000 times a second and with the voice. 128 gains are few: what each
 * step is wrong by goes into the next (the noise moves up, over the voice), which leaves about 45 dB. */
#define REG(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define T1_CON REG(0x001E0500u)
#define T1_PRD REG(0x001E0508u)
#define IRQ_TIMER1 5u
#define VECTOR REG(0x0002BF00u + 4u * IRQ_TIMER1)

/* REG_70, the tone's gain, with the system's own write, as the digital apps do. Its waits are made for 48 MHz, so at the fast clock it
 * takes about a quarter of its 55 us. A quicker one of ours (0.1, 0.2) left the radio without a signal after the first milliseconds.
 * Only in the interrupt: in TX nobody else is on the chip's bus */
#ifdef HOST
uint32_t g_now;
#endif
static uint16_t s_write_us;              /* what a write takes here */
static uint8_t  s_slow;                  /* 8000 times a second instead, where that is too long */
static void cable_look(void);
static inline void gain_out(uint32_t g)
{
#ifdef HOST
	g_now = g;
#endif
	BK4819_WriteRegister(0x70, (uint16_t)(0x8000u | g << 8));
}

static
#ifndef HOST
__attribute__((interrupt("")))
#endif
void carrier_irq(void)
{
	const uint32_t t0 = SYSTEM_Raw();
	int32_t v = 0, q;
	uint32_t g;

	T1_CON |= 1u << 14;
	if (s_play) {
		if (s_in - s_out < 2u) {
			s_gaps += s_tx == 1u;            /* not the one at the end */
			s_play = 0;                      /* nothing left: the carrier alone until there is enough again */
		} else {
			v = T->ring[s_out % RING];
			if (s_slow)
				s_out++;
			else if (s_half)
				v = (v + T->ring[(s_out + 1u) % RING]) >> 1, s_out++;
			s_half ^= 1u;
		}
	}
	v += MID * 8 + s_err;
	q = v >> 6;
	g = T->lut[q < 0 ? 0 : q >= (int32_t)LUT ? LUT - 1u : (uint32_t)q];
	s_err = v - (int32_t)s_level_of[g] * 8;
	if (s_err > 2000 || s_err < -2000)
		s_err = 0;
	gain_out(g);
	cable_look();
	v = (int32_t)(SYSTEM_Raw() - t0);
	s_isr += (uint32_t)v;
	s_isr_n++;
	if ((uint32_t)v > s_isr_most)
		s_isr_most = (uint32_t)v;
}

/* The gains' frequencies: 23.5 Hz a step, more at the top. Through the sixteen levels the authors measured for P25, M17, D-STAR, YSF,
 * DPMR and NXDN (their txcfg.h, 2027-01-01) */
static void levels(void)
{
	unsigned g = 0;

	for (unsigned i = 0; i < 128u; i++)
		s_level_of[i] = (uint16_t)((i * 235u + i * i * i * 37u / 1000u) / 10u);
	for (unsigned k = 0; k < LUT; k++) {
		int f = (int)k * 8 + 4;
		while (g < 127u && (int)s_level_of[g] + (int)s_level_of[g + 1u] < 2 * f)
			g++;
		T->lut[k] = (uint8_t)g;
	}
}

/* ---- the cable while the radio transmits
 * The system does not read it then (app.c: its programming and the PC's lines wait for the end), and at other times it takes 32 bytes a
 * turn, fewer than a voice has. So the app receives by itself meanwhile, as driver/uart.c does: the UART's DMA into a buffer, which is
 * taken at its silence or full flag, here in the carrier's interrupt, so within a byte's time. */
#define U(o) REG(0x001E2100u + (o))
#define U_CON U(0)
#define U_RDC (1u << 7)
#define U_CLR_OT (1u << 10)
#define U_OT (1u << 11)
#define U_CLR_RX (1u << 12)
#define U_FULL (1u << 14)
#define U_SILENCE (48000000u / 115200u * 20u)   /* two characters' time */

static volatile uint32_t s_got, s_read, s_spilt;
static uint8_t  s_open;                  /* the cable is the app's */
static uint8_t  s_dma;                  /* the DMA's one of the two buffers */
static uint32_t s_sys[3];                /* the system's buffer */
static char     s_text[200];
static uint8_t  s_text_n;

static void cable_arm(void)
{
	U_CON |= U_CLR_RX;
	U(28) = (uint32_t)(uintptr_t)T->dma[s_dma];
	U(32) = (uint32_t)(uintptr_t)T->dma[s_dma] + DMA_N;
	U(36) = DMA_N;
	U(16) = U_SILENCE;
}

static const uint8_t *s_take;            /* a burst being copied */
static uint32_t s_take_n;

/* In the interrupt. A burst is copied a few bytes a time: a whole one made an interrupt last 120 us of its 62 (0.3 on a radio), and a
 * sample was lost at each. The DMA goes on meanwhile in the other buffer, which has room for 44 ms */
static void cable_look(void)
{
	if (s_take_n) {
		for (uint32_t i = 0; i < 8u && s_take_n; i++, s_take++, s_take_n--)
			if (s_got - s_read < GOT_N)
				T->got[s_got % GOT_N] = *s_take, s_got++;
			else
				s_spilt++;
		return;
	}
	if (!s_open || !(U_CON & (U_OT | U_FULL)))
		return;
	U_CON |= U_RDC;                          /* the DMA's count, into its register */
	U_CON |= U_CLR_OT;
	__asm__ volatile("nop");
	s_take_n = U(40);
	if (s_take_n > DMA_N)
		s_take_n = DMA_N;
	s_take = T->dma[s_dma];
	s_dma ^= 1u;
	cable_arm();                             /* the other one at once: a byte may come meanwhile */
}

static void cable_take(void)
{
	s_got = s_read = s_spilt = 0;
	s_take_n = 0;
	s_text_n = 0;
	s_sys[0] = U(28);
	s_sys[1] = U(32);
	s_sys[2] = U(16);
	U_CON |= U_CLR_OT;
	cable_arm();
	s_open = 1;
}

/* Back to the system: whatever it says to the PC next sets its own buffer again (UART_Send, rx_collect). The count is at 0 then, or it
 * would take old bytes of its buffer for a line */
static void cable_give(void)
{
	s_open = 0;
	U_CON |= U_CLR_OT;
	U_CON |= U_CLR_RX;
	if (s_sys[0]) {
		U(28) = s_sys[0];
		U(32) = s_sys[1];
		U(36) = s_sys[1] - s_sys[0];
		U(16) = s_sys[2];
	}
	MON_Line("@LINK BACK");
}

static void wait_us(uint32_t us)
{
	const uint32_t t0 = SYSTEM_Raw(), n = SYSTEM_TicksPerSec() / 1000u * us / 1000u + 1u;

	for (uint32_t i = 0; SYSTEM_Raw() - t0 < n && i < 200000u; i++)
		;
}

/* The timer is the wire's sampler's (driver/wire.c), open for the fast clock that comes with it: its interrupt is ours meanwhile */
static void timer_on(void)
{
	const uint32_t was = IRQ_Save();

	s_vector = VECTOR;
	s_prd = T1_PRD;
	VECTOR = (uint32_t)(uintptr_t)carrier_irq;
	T1_PRD = 24000000u / 4u / (s_slow ? RATE / 2u : RATE) - 1u;     /* the crystal by 4 */
	IRQ_Restore(was);
}

static void timer_off(void)
{
	const uint32_t was = IRQ_Save();

	T1_PRD = s_prd;
	VECTOR = s_vector;
	IRQ_Restore(was);
	WIRE_Stop();
}

static void hush(const int16_t *x, uint32_t n) { (void)x, (void)n; }

static const uint8_t KEPT[5] = { 0x2B, 0x9B, 0x40, 0x51, 0x50 };

/* What the chip is set to when the carrier starts, looked at again when it ends: the page shows what changed */
static const uint8_t CHIP[] = { 0x30, 0x36, 0x38, 0x39, 0x2B, 0x40, 0x71, 0x33 };
#define CHIP_N (sizeof CHIP / sizeof CHIP[0])
static uint16_t s_chip[CHIP_N], s_bad_is, s_bad_was;
static uint8_t  s_bad;

static void rx_off(void);
static const char *tx_on(void)           /* 0, or why not */
{
	const char *why;
	uint32_t f;

	if (!T)
		return "NO ROOM";
	if (RADIO_State() == RADIO_RX_OPEN)
		return "BUSY";                       /* never over somebody */
	APP_OwnSide();
	why = RADIO_TxRefusal();
	if (why)
		return why;
	rx_off();
	if (!WIRE_Start(hush))
		return "NO TIMER";
	s_power = gVfo.power;
	gVfo.power = POWER_LOW;                  /* a test, and later a link that talks a lot */
	RADIO_Apply();
	if (!RADIO_StartTx()) {
		gVfo.power = s_power;
		RADIO_Apply();
		WIRE_Stop();
		return "REFUSED";
	}
	for (unsigned i = 0; i < 5u; i++)
		s_old[i] = BK4819_ReadRegister(KEPT[i]);
	BK4819_WriteRegister(0x51, 0);           /* the channel's CTCSS is made here, with the voice */
	BK4819_WriteRegister(0x2B, 0xC007);      /* the transmit filters off, more deviation */
	BK4819_WriteRegister(0x9B, 0x21EB);
	BK4819_WriteRegister(0x40, 0x36D2);
	f = (uint32_t)BK4819_ReadRegister(0x39) << 16 | BK4819_ReadRegister(0x38);
	f -= MID / 10;
	BK4819_WriteRegister(0x38, (uint16_t)f);
	BK4819_WriteRegister(0x39, (uint16_t)(f >> 16));
	BK4819_WriteRegister(0x72, 0);
	BK4819_WriteRegister(0x70, 0);
	BK4819_WriteRegister(0x71, 0);
	BK4819_WriteRegister(0x30, 0);
	wait_us(1000);
	BK4819_WriteRegister(0x30, 0xC1FEu);
	wait_us(3000);
	f = IRQ_Save();
	BK4819_WriteRegister(0x71, 10324u);
	BK4819_WriteRegister(0x70, (uint16_t)(0x8000u | (uint32_t)T->lut[MID / 8] << 8));
	BK4819_WriteRegister(0x30, 0xC3FAu);     /* without the microphone's converter */
	wait_us(1250);
	BK4819_WriteRegister(0x71, 0);
	{
		const uint32_t t0 = SYSTEM_Raw();
		for (unsigned i = 0; i < 32u; i++)
			BK4819_WriteRegister(0x70, (uint16_t)(0x8000u | (uint32_t)T->lut[MID / 8] << 8));
		s_write_us = (uint16_t)((SYSTEM_Raw() - t0) * 1000u / (SYSTEM_TicksPerSec() / 1000u) / 32u);
	}
	s_slow = s_write_us > 30u;
	for (unsigned i = 0; i < CHIP_N; i++)
		s_chip[i] = BK4819_ReadRegister(CHIP[i]);
	s_bad = 0;
	IRQ_Restore(f);
	s_in = s_out = s_gaps = s_isr = s_isr_n = s_isr_most = 0;
	s_play = s_half = 0;
	s_err = 0;
	s_x1 = s_lp = s_ph = 0;
	s_env = 3000;
	s_lost = s_lines = 0;
	timer_on();
	return 0;
}

static void tx_off(void)
{
	s_open = 0;
	timer_off();
	for (unsigned i = 0; i < CHIP_N && !s_bad; i++) {
		s_bad_is = BK4819_ReadRegister(CHIP[i]);
		if (s_bad_is != s_chip[i])
			s_bad = CHIP[i], s_bad_was = s_chip[i];
	}
	BK4819_WriteRegister(0x70, 0);
	BK4819_WriteRegister(0x71, 0);
	for (unsigned i = 5u; i--;)
		BK4819_WriteRegister(KEPT[i], s_old[i]);
	RADIO_EndTx();
	gVfo.power = s_power;
	RADIO_Apply();
	s_tx = 0;
	s_play = 0;
	s_draw = true;
	cable_give();
}

/* ---- the voice from the PC: IMA ADPCM, 4 bits a sample, 8000 a second */
static const int16_t STEP[89] = {
	7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173,
	190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
	2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818,
	18500, 20350, 22385, 24623, 27086, 29794, 32767 };
static const int8_t NEXT[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

static int32_t clip(int32_t v, int32_t m) { return v > m ? m : v < -m ? -m : v; }

static int32_t wave(uint32_t p)          /* a sine from two parabolas, +-4096 for 16 bits of phase */
{
	int32_t x = (int32_t)(int16_t)p >> 2, y = x < 0 ? -x : x;

	return x * (8192 - y) >> 12;
}

/* One sample: even loudness, the 6 dB an octave FM voice is sent with, a limit, and the channel's tone. The swing is 2.2 kHz on a narrow
 * channel, 3 kHz on a wide one (the gains reach no further), the tone's part in it 0.3 */
static void sample(int32_t v)
{
	int32_t most = (gVfo.narrow ? 2200 : 3000) * 8, a = v < 0 ? -v : v, y;

	if (a > s_env)
		s_env += (a - s_env) >> 3;
	else if (s_env > 2000)
		s_env -= (s_env >> 13) + 1;
	v = v * 2048 / (s_env >> 3);             /* +-16384 at the loudest */
	y = v - (s_x1 * 27 >> 5);
	s_x1 = v;
	s_lp += (y - s_lp) * 5 >> 3;             /* the top softer: nothing over 3.4 kHz comes anyway */
	if (TONE_Kind(gVfo.tx_tone) == TONE_CTCSS)
		most -= 300 * 8;
	v = clip(s_lp * 3 >> 1, most);
	if (TONE_Kind(gVfo.tx_tone) == TONE_CTCSS) {
		s_ph += (int32_t)(gVfo.tx_tone * 65536u / 80000u);
		v += wave((uint32_t)s_ph) * 300 >> 9;
	}
	if (s_in - s_out < RING - 1u)
		T->ring[s_in % RING] = (int16_t)v, s_in++;
}

static bool six(const char *s, unsigned n, uint8_t *out)   /* characters of 6 bits, '0' + v, the little end first */
{
	uint32_t w = 0;
	unsigned k = 0;

	for (unsigned i = 0; i < n; i++) {
		unsigned v = (unsigned)(uint8_t)s[i] - '0';
		if (v > 63u)
			return false;
		w |= v << k;
		k += 6;
		if (k >= 8u)
			*out++ = (uint8_t)w, w >>= 8, k -= 8u;
	}
	return true;
}

static void sound(const char *s)         /* a counter, 4 characters (where the decoder stands), 160 */
{
	static uint8_t d[BLOCK / 2u];
	uint8_t h[3];
	unsigned len = 0, miss;
	int32_t pred, idx, peak = 0;

	while (s[len])
		len++;
	if (len != 5u + BLOCK * 2u / 3u || !six(s + 1, 4, h) || !six(s + 5, BLOCK * 2u / 3u, d)) {
		s_lost++;
		return;
	}
	miss = ((unsigned)(uint8_t)s[0] - '0' - s_seq) & 63u;
	if (s_lines && miss) {
		s_lost += miss;
		for (unsigned i = 0; i < (miss > 4u ? 4u : miss) * BLOCK; i++)
			sample(0);
	}
	s_seq = (uint8_t)(((unsigned)(uint8_t)s[0] - '0' + 1u) & 63u);
	s_lines++;
	pred = (int16_t)(h[0] | h[1] << 8);
	idx = h[2] > 88u ? 88 : h[2];
	for (unsigned i = 0; i < BLOCK; i++) {
		unsigned c = d[i >> 1] >> (i & 1u ? 4 : 0) & 15u;
		int32_t st = STEP[idx], e = st >> 3;
		if (c & 4u) e += st;
		if (c & 2u) e += st >> 1;
		if (c & 1u) e += st >> 2;
		pred = clip(c & 8u ? pred - e : pred + e, 32767);
		idx += NEXT[c & 7u];
		idx = idx < 0 ? 0 : idx > 88 ? 88 : idx;
		/* the PC's clock and the radio's are not the same: now and then a sample less */
		if (!(i == 0 && s_in - s_out > RING * 3u / 4u))
			sample(pred);
		if (pred > peak)
			peak = pred;
	}
	peak = peak >> 9;
	s_vu = (uint8_t)(peak > 63 ? 63 : peak);
}

/* The page's lines: ? how is it, T transmit, A... sound, E the end */
static void answer(void)
{
	char b[150], *p = b;
	uint32_t per = SYSTEM_TicksPerSec() / 1000u;

	p = put(put(p, "@LINK "), s_tx ? "TX" : s_ask ? "ASK" : s_state == 1 ? "RX" : "IDLE");
	p = num(put(p, " buf "), (unsigned)((s_in - s_out) / 8u), 1);
	p = num(put(p, " lines "), s_lines, 1);
	p = num(put(p, " lost "), s_lost, 1);
	p = num(put(p, " gaps "), (unsigned)s_gaps, 1);
	p = num(put(p, " spilt "), (unsigned)s_spilt, 1);
	/* the interrupt's part of the time, in %, and its longest in us */
	p = num(put(p, " cpu "), s_isr_n && per ? (unsigned)((uint64_t)s_isr * (s_slow ? RATE / 2u : RATE) / s_isr_n / (per * 10u)) : 0u, 1);
	p = num(put(p, " max "), per ? (unsigned)(s_isr_most * 1000u / per) : 0u, 1);
	p = num(put(p, " write "), s_write_us, 1);
	p = num(put(p, " chip "), s_bad, 1);     /* 0: as it was set */
	if (s_bad)
		p = num(put(num(put(p, " was "), s_bad_was, 1), " is "), s_bad_is, 1);
	p = num(put(p, " listen "), !AUDIO_On() ? 0u : !APP_RxInternal() ? 1u : s_busy ? 2u : s_rx ? 4u : 3u, 1);
	(void)put(put(p, " "), s_why ? s_why : "OK");
	MON_Line(b);
}

static bool line(const char *s)
{
	s_pc_t = ms() | 1u;
	if (*s == 'A') {
		if (s_tx != 1u)
			return false;
		s_line_t = ms();
		sound(s + 1);
		return true;
	}
	if (*s == '?')
		answer();
	else if (*s == 'T')
		s_ask = !s_tx, s_end = false;
	else if (*s == 'E')
		s_end = true, s_ask = false;
	else
		return false;
	return true;
}

static void cable_read(void)             /* the PC's lines: "!app ..." */
{
	while (s_read != s_got) {
		char c = (char)T->got[s_read % GOT_N];
		s_read++;
		if (c == '\r' || c == '\n') {
			s_text[s_text_n] = 0;
			if (s_text_n > 5u && s_text[0] == '!' && s_text[1] == 'a' && s_text[4] == ' ' && s_text[5] != '?')
				(void)line(s_text + 5);
			else if (s_text_n)
				s_line_t = ms();     /* something else of the page's: it is there */
			s_text_n = 0;
		} else if (c >= 32 && c < 127 && s_text_n < sizeof s_text - 1u)
			s_text[s_text_n++] = c;
	}
}

/* ---- what is received, to the PC while its page listens. The system does this on its own main screen only */
static void tap(const int16_t *x, uint32_t n)   /* 24000 a second, in the sampler's interrupt */
{
	static int32_t sum, dc;
	static uint8_t k;
	int16_t out[16];
	uint32_t m = 0;

	for (uint32_t i = 0; i < n; i++) {
		sum += x[i];
		if (++k < 3u)
			continue;
		k = 0;
		dc += (sum - dc) >> 8;
		out[m++] = (int16_t)clip((sum - dc) * 4, 32767);
		sum = 0;
		if (m == 16u)
			(void)FMRX_PcmPut(out, m), m = 0;
	}
	if (m)
		(void)FMRX_PcmPut(out, m);
}

static void rx_off(void)
{
	if (s_rx)
		WIRE_Stop();
	if (s_pcm)
		FMRX_PcmStop();
	s_rx = s_pcm = false;
}

static void rx_look(void)
{
	bool want = !s_tx && RADIO_State() == RADIO_RX_OPEN && AUDIO_On() && APP_RxInternal();

	if (want == s_rx)
		return;
	if (!want) {
		rx_off();
		return;
	}
	/* the input first: with the sound already open the system does not give it (FMRX_RxTap). tap()'s first samples go nowhere */
	s_rx = APP_RxStart(tap);
	s_pcm = s_rx && FMRX_PcmStart();
	s_busy = !s_pcm;
	if (s_busy)
		rx_off();
}

/* ---- the screen */
static uint16_t s_cardc;
static void card(void) { box(0, 14, 128, 84, 8, s_cardc); }

static void arrow(int y, bool right, uint16_t c)
{
	box(50, y + 3, 28, 3, 0, c);
	for (int i = 0; i < 5; i++)
		box(right ? 73 + i : 54 - i, y + i, 1, 9 - 2 * i, 0, c);
}

static void icon(uint16_t on)            /* a mast, two arrows, a PC */
{
	uint16_t a = s_state == 1 ? C_RX : s_state == 2 ? C_OFF : C_SOFT, b = s_state == 2 ? C_TX : s_state == 1 ? C_OFF : C_SOFT;

	box(13, 37, 25, 25, 12, mix(s_cardc, on, 1, 2));
	box(16, 40, 19, 19, 9, s_cardc);
	box(19, 43, 13, 13, 6, on);
	box(22, 46, 7, 7, 3, s_cardc);
	box(24, 48, 3, 27, 0, C_TEXT);
	for (int i = 0; i < 4; i++) {
		box(21 - 2 * i, 60 + 4 * i, 3, 4, 0, C_TEXT);
		box(27 + 2 * i, 60 + 4 * i, 3, 4, 0, C_TEXT);
	}
	arrow(46, true, a);
	arrow(60, false, b);
	box(86, 41, 34, 25, 4, s_pc ? C_TEXT : C_GREY);
	box(89, 44, 28, 19, 2, s_state == 2 ? C_TX : s_state == 1 ? C_RX : s_cardc);
	box(100, 66, 6, 5, 0, s_pc ? C_TEXT : C_GREY);
	box(94, 71, 18, 3, 1, s_pc ? C_TEXT : C_GREY);
}

static void draw(void)
{
	uint32_t now = ms();
	uint16_t live = s_state == 2 ? C_TX : s_state == 1 ? C_RX : C_SOFT;
	char a[20], b[20];
	int x, n;
	const char *name = APP_Channel() >= 0 ? APP_ChannelName() : 0;

	if (s_all)
		s_dirty = 255, s_all = false;
	s_sent = s_more = false;
	s_cardc = s_state ? mix(C_BG, live, 1, 6) : C_CARD;

	text(&F_M, name && name[0] && name[0] != ' ' ? name : "MAXI LINK", 3, 3, C_GREY);
	if (s_batt == 2) {
		unsigned mv = BATTERY_Millivolts() + 50u;
		(void)put(num(put(num(a, mv / 1000u, 1), "."), mv / 100u % 10u, 1), "V");
	} else
		(void)put(num(a, BATTERY_Percent(), 1), "%");
	x = R - width(&F_M, a);
	box(x - 4, 0, 132 - x, 14, 0, C_BG);
	text(&F_M, a, x, 3, C_TEXT);
	band(B_TOP, 0, 14);

	card();
	text(&F_C2, s_state == 2 ? "TX" : s_state == 1 ? "RX" : s_pc ? "READY" : "NO PC", 8, 19, s_state ? live : s_pc ? C_TEXT : C_WARN);
	if (s_state) {
		(void)clock_text(b, now - s_since);
		text_r(&F_C2, b, R - 2, 19, live);
	}
	band(B_HEAD, 14, 22);

	card();
	icon(live);
	band(B_BIG, 36, 41);

	card();
	(void)mhz(b, gVfo.freq);
	large(&F_C2, b, size_of(&F_C2, b, 18), 88, C_TEXT);
	band(B_FREQ, 77, 24);

	if (s_note_t)
		large(&F_C2, s_note, size_of(&F_C2, s_note, 14), 108, C_WARN);
	else {
		x = badge("LOW", 3, C_SOFT);
		x = badge(gVfo.narrow ? "N" : "W", x, C_SOFT);
		if (TONE_Kind(gVfo.tx_tone) == TONE_CTCSS) {
			(void)num(put(num(b, gVfo.tx_tone / 10u, 1), "."), gVfo.tx_tone % 10u, 1);
			x = badge(b, x, C_WARN);
		}
		if (s_state == 2 && s_gaps)
			(void)badge("GAPS", x, C_TX);
		(void)num(put(a, s_dbm < 0 ? "-" : ""), (unsigned)(s_dbm < 0 ? -s_dbm : s_dbm), 1);
		(void)badge(a, R - badge_w(a), C_GREY);
	}
	band(B_PILLS, 101, 14);

	n = s_state == 2 ? s_vu / 2 : (s_dbm + 130) * 2 / 5;
	part(P_BAR, 0, 118, 0, 8, n < 0 ? 0 : n > BARS ? BARS : n, s_state == 2 ? 2 : 0);
	band(B_METER, 115, 13);
}

/* ---- the app */
static void enter(void)
{
	s_audio = (const RxAudioFeature_t *)SYS_Feature(SYS_FEATURE_RX_AUDIO, 1);
	(void)s_audio;
	(void)APP_RxOpen("MAXI LINK", false);
	s_menu = (const MenuFeature_t *)SYS_Feature(SYS_FEATURE_MENU, 1);
	s_light = (const LightFeature_t *)SYS_Feature(SYS_FEATURE_LIGHT, 2);
	s_tx = s_state = s_vu = 0;
	s_ask = s_end = s_pc = s_rx = s_pcm = false;
	s_pc_t = s_note_t = 0;
	s_why = 0;
	s_lost = s_lines = 0;
	s_in = s_out = s_gaps = s_isr_n = 0;
	s_dbm = -130;
	s_line = malloc(256);
	s_part = malloc(PARTS * sizeof(Part_t));
	T = malloc(sizeof *T);
	if (T)
		levels();
	else
		note("NO ROOM");
	APP_OwnSide();
	gMonApp = line;
	s_all = s_draw = true;
}

static void leave(void)
{
	gMonApp = 0;
	if (s_tx)
		tx_off();
	rx_off();
	free(T);
	free(s_line);
	free(s_part);
	s_part = 0;
	T = 0;
	s_line = 0;
}

static AppsResult_t key(KEY_Code_t k)
{
	s_draw = true;
	if (s_tx) {                              /* any key stops the PC's transmission */
		s_why = "STOPPED";
		note("STOPPED");
		tx_off();
		MON_Event("msg", "STOPPED");
		return APPS_STAY;
	}
	if (k == KEY_ACT_EXIT)
		return APPS_EXIT;
	if (k == KEY_ACT_UP || k == KEY_ACT_DOWN)
		APP_Step(k == KEY_ACT_UP ? 1 : -1);
	return APPS_STAY;
}

static void over(const char *why)
{
	tx_off();
	s_why = why;
	if (why)
		note(why);
	MON_Event("msg", why ? why : "END");
}

static AppsResult_t tick(bool full)
{
	uint32_t now = ms();
	RadioState_t r;
	uint8_t st;
	bool pc;

	if (s_ask) {
		s_ask = false;
		s_why = tx_on();
		if (s_why) {
			note(s_why);
			MON_Event("msg", s_why);
		} else {
			s_tx = 1;
			s_line_t = s_tx_t = ms();
			MON_Event("msg", "TX");
			cable_take();                /* after the last thing said */
		}
		now = ms();
	}
	if (s_tx) {
		cable_read();
		now = ms();
		if (s_tx == 1u && s_end)
			s_tx = 2;
		if (!s_play && (s_in - s_out >= FIRST || (s_tx == 2u && s_in - s_out >= 2u)))
			s_play = 1;
		if (RADIO_State() != RADIO_TX)
			over("ENDED");                   /* the system ended it */
		else if (s_tx == 2u && !s_play)
			over(0);
		else if (now - s_tx_t >= TX_MOST)
			over("TIME OUT");
		else if (s_tx == 1u && now - s_line_t >= NO_MORE)
			over("PC SILENT");
	}
	s_end = s_end && s_tx == 1u;
	rx_look();
	r = RADIO_State();
	st = s_tx ? 2 : r == RADIO_RX_OPEN ? 1 : 0;
	if (st != s_state)
		s_state = st, s_since = now, s_draw = true;
	pc = s_pc_t && now - s_pc_t < 3500u;
	if (pc != s_pc)
		s_pc = pc, s_draw = true;
	if (s_note_t && now - s_note_t >= 2500u && now - s_note_t < 0x80000000u)
		s_note_t = 0, s_draw = true;
	if (now - s_vu_t >= 200u) {
		s_vu_t = now;
		if (!s_tx)
			s_dbm = (int16_t)((int)RADIO_Rssi() / 2 - 160);   /* the radio's own reading: nothing on the chip's bus in TX */
		s_draw = true;
	}
	if (full) {
		SetRow_t o;
		s_batt = s_menu && s_menu->get(44, &o) && o.kind == SETK_LIST && o.b > 0 ? (uint8_t)o.b : 1;
		ST7735S_FillRect(0, 0, 128, 128, C_BG);
		s_all = true;
	}
	if (s_all || s_draw || s_more || now - s_draw_t >= 250u) {   /* one band a turn */
		s_draw = false;
		s_draw_t = now;
		if (s_line && s_part)
			draw();
	}
	return APPS_STAY;
}

#ifdef __clang__
#pragma clang attribute pop
#endif

USER_APP_RX("MAXI LINK", enter, key, tick, leave,
	"THE PC TALKS AND HEARS\nOVER THE CABLE.\nOPEN THE WEB PAGE,\nCONNECT THE CABLE.\nUP/DN  CHANNEL\nANY KEY STOPS A TX\nLOW POWER, 55 S");

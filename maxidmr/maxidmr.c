/* MAXI DMR: who talks on DMR, in very large letters. By Tony, IU8UUT, made with Claude. Receive only.
 *
 * Made with Open UV-5R Mini: https://github.com/MegaTheLEGEND/Open-UV5R-Mini
 * The receiver and the voice are those of the app DMR 2.3 (https://github.com/MegaTheLEGEND/UV-5R-Mini-Apps, dmr/): dmrrx.c, amend.c,
 * avoice.c and mbelib (ISC: MBELIB-COPYRIGHT) as they are there, dmrname.c a part of its dmrdata.c, the sound and the tuning here from its dmr.c.
 * What it leaves out: trunked systems, text messages, the PC's commands, the mode of the main screen.
 * The screen is MAXI HOME's (https://github.com/JigenDaisuke/uv5r-maxi-home), whose way to keep and draw letters is from Bandit (cvhviz,
 * https://github.com/cvhviz/Open-UV5R-Mini). License: MIT with the Commons Clause, as theirs: not for sale.
 * Letters: made from Oxanium, Copyright 2019 The Oxanium Project Authors (https://github.com/sevmeyer/oxanium), SIL Open Font License 1.1. */
#define APP_VERSION "0.2"
#define APP_SYSTEM "1.0.26"
#include "app/userapp.h"
#include "driver/bk4819.h"
#include "driver/extflash.h"
#include "driver/gpio.h"
#include "driver/system.h"
#include "board.h"
#include "bt/bt.h"
#include "platform/jl_sdk/fmrx.h"
#include "store/channels.h"
#include "dmr.h"
#include "avoice.h"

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
#define PARTS 14
static Part_t   s_part[PARTS];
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
			if ((r - y) % 12 == 11)
				DMR_Poll();                  /* the decoder keeps 85 ms of signal */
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

static char *ago(char *d, uint32_t ms)
{
	uint32_t s = ms / 1000u;
	return s < 60u ? put(num(d, s, 1), "s") : s < 3600u ? put(num(d, s / 60u, 1), "m") : put(num(d, s / 3600u, 1), "h");
}

/* ---- the state */
#define VQ      48u                      /* voice frames waiting, almost a second */
#define PCMN    2048u                    /* samples kept, 256 ms */
#define LEAD    1360u                    /* 170 ms made before the speaker starts */
#define LINE    (-112)                   /* dBm: the scan waits to decode only on channels over this */
#define NONE    2u
#define HANG    4000u                    /* who talked stays this long on the screen */
#define NAMES   8u
#define KEEP_KEY 0x4D584431u             /* "MXD1" */

static const MenuFeature_t    *s_menu;
static const ZoneFeature_t    *s_zone;
static const InputFeature_t   *s_input;
static const LightFeature_t   *s_light;
static const StorageFeature_t *s_store;

static void    *s_rx, *s_vroom;
static uint8_t (*s_vq)[AVOICE_BITS];
static int16_t *s_pcm;
static volatile uint32_t s_pin, s_pout;  /* the sound made, and gone on to the DAC (feed(), in the interrupt) */
static volatile bool s_feed;
static uint32_t s_vin, s_vout, s_cur_ms, s_got_ms, s_freq;
static uint16_t s_keep2b, s_keep43, s_keep48;
static bool     s_sound, s_hold, s_on, s_run, s_scan, s_internal, s_busy;
static uint8_t  s_want, s_cur = NONE;    /* the slot to hear (0 either), the decoder's track now heard */
static uint8_t  s_keep[2], s_kept[2];    /* kept in the flash: the wire's level 1-9, night */

static uint16_t s_typed;
static uint8_t  s_typed_n, s_fe_n, s_fe_dot, s_down = 255, s_state, s_batt, s_zone_no;
static char     s_fe[9], s_note[14], s_zone_name[17], s_scan_name[13];
static uint32_t s_type_t, s_down_t, s_note_t, s_f_t, s_draw_t, s_level_t;
static int16_t  s_dbm;
static bool     s_draw, s_may_hold, s_own_hash, s_f, s_lit, s_mine, s_lens;
static int      s_chan;
static uint8_t  s_cc, s_odd;             /* the color code seen last; how often it changed here, or voice came in very bad */
static uint32_t s_scan_t, s_talk, s_syncs, s_sync_t;

typedef struct { uint32_t src, dst, from, to; char name[18]; uint8_t slot; bool any, known, group, enc, emerg; } Call_t;
static Call_t   s_call;                  /* the one now, or the last */
static struct { uint32_t src; char name[18]; } s_names[NAMES];   /* whose name was sent: known at once the next time */
static uint8_t  s_names_at;

static uint32_t ms(void)                 /* the app's clock goes slow in a busy call (it counts turns): this one does not */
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

static bool typing(void) { return s_typed_n || s_fe_n; }
static void drop(void) { s_typed = 0; s_typed_n = s_fe_n = s_fe_dot = 0; }
static void note(const char *t) { copy(s_note, t, sizeof s_note); s_note_t = ms() | 1u; }
static void no(void) { RADIO_Beep(400, 120); }

/* ---- the voice: as DMR has it (dmr.c). No voice can come on the internal input: that has the speaker's converter.
 * Then it goes to a phone (Listen on the web page) or to a Bluetooth speaker with AUDIO LINK, or nowhere */
static bool mute(void) { return s_internal && !AUDIO_On() && !(gBtRaw.links && gBtRaw.spare[1]); }

/* where the voice goes, for its badge */
static const char *voice_to(void) { return !s_internal ? "WIRE" : AUDIO_On() ? "PC" : mute() ? "NO WIRE" : "BT"; }

void DMR_Voice(unsigned t, const uint8_t *bits)
{
	const DmrSlot_t *o = &gDmr.t[t];

	if (!s_vq || o->enc || (s_want && o->slot && o->slot != s_want))
		return;
	if (s_cur != t) {                        /* one slot at a time: the other waits until this one is over */
		if (s_cur != NONE && gDmr.t[s_cur].voice && !gDmr.t[s_cur].enc && ms() - s_cur_ms < 300u)
			return;
		s_cur = (uint8_t)t;
		AVOICE_Reset(s_vroom);
	}
	s_cur_ms = ms();
	if (mute() || s_vin - s_vout >= VQ)
		return;
	for (unsigned i = 0; i < AVOICE_BITS; i++)
		s_vq[s_vin % VQ][i] = bits[i];
	s_vin++;
	s_got_ms = s_cur_ms;
}

static void feed(void)                   /* on to the system's DAC queue (64 ms), in the wire's interrupt */
{
	while (s_pout != s_pin) {
		uint32_t k = s_pin - s_pout, at = s_pout % PCMN, n;
		if (k > PCMN - at)
			k = PCMN - at;
		n = FMRX_PcmPut(s_pcm + at, k);
		s_pout += n;
		if (n < k)
			break;
	}
}

static void play(void)                   /* frames come three every 60 ms: some are made first, or the voice is chopped */
{
	uint32_t have = s_pin - s_pout;

	if (!s_sound || (!have && FMRX_PcmQueued() == 0u))
		s_hold = true, s_feed = false;
	if (s_hold) {
		if (!have || (have < LEAD && (s_vout != s_vin || ms() - s_got_ms < 150u)))
			return;
		if (!s_sound)
			s_sound = FMRX_PcmStart();
		if (!s_sound)
			return;
		s_hold = false;
	}
	s_feed = WIRE_On();
	if (!s_feed)
		feed();
}

static void sound_off(void)
{
	s_feed = false;
	if (s_sound)
		FMRX_PcmStop();
	s_sound = false;
}

static void sound(void)
{
	for (unsigned done = 0; done < (s_vin - s_vout > 6u ? 8u : 3u) && s_vout != s_vin && PCMN - (s_pin - s_pout) >= 160u; done++) {
		int16_t out[160];

		(void)AVOICE_Frame(s_vq[s_vout++ % VQ], out);
		for (unsigned i = 0; i < 160u; i++)
			s_pcm[(s_pin + i) % PCMN] = out[i];
		s_pin += 160u;
		DMR_Poll();                          /* the signal read between: a frame takes 10 ms */
	}
	play();
	if (s_sound && s_vout == s_vin && s_pout == s_pin && FMRX_PcmQueued() == 0u && ms() - s_cur_ms > 300u)
		sound_off();                         /* the amplifier off once all has played */
}

static void tap(const int16_t *x, uint32_t n)   /* in the wire's interrupt */
{
	DMR_Push(x, n);
	if (s_feed)
		feed();
}

static void buffers_free(void)
{
	DMR_Reset(0);
	sound_off();
	AVOICE_Reset(0);
	free(s_pcm);
	free(s_vq);
	free(s_vroom);
	free(s_rx);
	s_pcm = 0;
	s_vq = 0;
	s_vroom = s_rx = 0;
}

static void buffers(void)
{
	s_rx = malloc(DMR_ROOM);
	s_vroom = malloc(AVOICE_ROOM);
	s_vq = malloc(VQ * AVOICE_BITS);
	s_pcm = malloc(PCMN * 2u);
	if (!s_rx || !s_vroom || !s_vq || !s_pcm) {
		buffers_free();
		return;
	}
	DMR_Reset(s_rx);
	AVOICE_Reset(s_vroom);
}

/* ---- the receiver, held by the app */
/* How loud the receiver's sound goes onto the wire (wirevol.h of DMR): 5 is the usual; always the loudest on the internal input */
static void wire_level(void)
{
	unsigned v = s_keep[0];
	uint16_t r = s_internal ? 0xB3BFu : (uint16_t)(v > 5u ? 0xB3AFu + (v - 5u) * 4u : 0xB3B0u - (5u - v) * 0x60u);

	if (BK4819_ReadRegister(0x48) != r)
		BK4819_WriteRegister(0x48, r);
}

static void listen(uint32_t f)           /* the amplifier stays off until there is a voice; 12.5 kHz, the receive filters off */
{
	uint16_t af;

	if (!s_on) {
		RADIO_ProbeBegin();
		s_keep2b = BK4819_ReadRegister(0x2B);
		s_keep43 = BK4819_ReadRegister(0x43);
		s_keep48 = BK4819_ReadRegister(0x48);
	}
	s_on = true;
	s_freq = f;
	RADIO_ProbeListen(f);
	af = BK4819_ReadRegister(0x47);
	RADIO_ProbeListen(0);
	BK4819_WriteRegister(0x47, af);
	BK4819_WriteRegister(0x2B, (uint16_t)(s_keep2b | 0x0700u));
	BK4819_WriteRegister(0x43, 0x4448u);
	wire_level();
	DMR_Reset(s_rx);                         /* nothing of the last frequency */
	s_syncs = 0;
	s_sync_t = 0;
	s_cc = 0xFF;
	s_odd = 0;
	s_vin = s_vout;
	s_feed = false;
	s_pin = s_pout;
	s_cur = NONE;
}

static void stop(void)
{
	if (s_run)
		WIRE_Stop();
	sound_off();
	if (s_on) {
		BK4819_WriteRegister(0x2B, s_keep2b);
		BK4819_WriteRegister(0x43, s_keep43);
		BK4819_WriteRegister(0x48, s_keep48);
		RADIO_ProbeEnd();
	}
	s_on = s_run = s_scan = false;
	s_state = 0;
}

static void start(void)
{
	stop();
	if (!s_rx || !s_line)
		return;
	listen(gVfo.freq);
	s_busy = !APP_RxStart(tap);
	if (s_busy) {
		stop();
		return;
	}
	s_run = true;
	s_internal = APP_RxInternal();
	wire_level();
}

static int dbm(void) { return (int)(BK4819_ReadRegister(0x67) & 0x1FFu) / 2 - 160; }

/* ---- the scan: the zone's channels (without a zone all) in DMR's usual bands; it stays where someone talks */
static bool in_zone(unsigned m)
{
	uint8_t *bits = (uint8_t *)(s_line + 128);
	unsigned z = s_zone ? s_zone->get(APP_Side() == 'B') : 0u;

	if (!z || z > 24u || !APP_ChannelMode())
		return true;
	if (bits[127] != z)
		EXTFLASH_Read(0xC400u + 128u * (z - 1u), bits, 125), bits[127] = (uint8_t)z;
	return bits[m >> 3] >> (m & 7u) & 1u;
}

static bool scan_go(int dir)             /* on to the next one */
{
	static Channel_t c;                      /* not on the stack: apps have little */

	for (unsigned k = 0; k < CHANNEL_COUNT; k++) {
		int m = CHANNEL_Next(s_chan, dir);
		if (m < 0)
			break;
		s_chan = m;
		if (in_zone((unsigned)m) && CHANNEL_Load((uint16_t)m, &c) && ((c.rx >= 13600000u && c.rx <= 17400000u) || (c.rx >= 40000000u && c.rx <= 48000000u))) {
			copy(s_scan_name, c.name, sizeof s_scan_name);
			listen(c.rx);
			s_scan_t = ms();
			s_talk = 0;
			return true;
		}
	}
	return false;
}

static void scan_on(void)
{
	start();
	s_chan = APP_Channel();
	s_call.any = false;
	s_scan = s_run && scan_go(1);
	if (s_run && !s_scan) {
		note("NO CHANNEL");
		start();
	}
}

static void scan_step(void)
{
	uint32_t now = ms(), t = now - s_scan_t;

	if (gDmr.t[0].voice || gDmr.t[1].voice) {
		s_talk = now | 1u;
		return;
	}
	if (s_talk ? now - s_talk > HANG : (t > 120u && dbm() < LINE) || (t > 500u && !gDmr.syncs) || t > 1500u)
		(void)scan_go(1);
}

/* ---- tuning: with the receiver let go, then on again if it was on */
enum { TO_CHANNEL, TO_FREQ, TO_STEP, TO_MODE, TO_ZONE };
static void tune(unsigned how, uint32_t to)
{
	bool was = s_run, ok = true;

	stop();
	if (how == TO_CHANNEL)
		ok = APP_TuneChannel((int)to);
	else if (how == TO_FREQ)
		ok = APP_TuneFreq(to);
	else if (how == TO_STEP)
		APP_Step(to ? 1 : -1);
	else if (how == TO_MODE)
		APP_SetChannelMode(!APP_ChannelMode());
	else {                                   /* the next zone that takes the side, after the last one all channels */
		unsigned z = s_zone ? s_zone->get(APP_Side() == 'B') : 0u;
		ok = false;
		if (s_zone && APP_ChannelMode()) {
			while (++z <= 24u && !(ok = s_zone->set(z)))
				;
			if (!ok)
				ok = s_zone->set(0);
		}
	}
	if (!ok)
		no();
	drop();
	s_call.any = false;
	if (was)
		start();
}

static void set_channel(void)
{
	if (s_typed)
		tune(TO_CHANNEL, s_typed - 1u);
	else
		drop(), no();
}

static void set_freq(void)
{
	uint32_t f = 0;
	for (unsigned i = 0; i < (s_fe_dot ? s_fe_dot : 3u) + 5u; i++)
		f = f * 10u + (i < s_fe_n ? (uint32_t)(s_fe[i] - '0') : 0u);
	tune(TO_FREQ, f);
}

static void zone_look(void)              /* the zone's name, read when it changed (the table: store/zones.h) */
{
	unsigned z = s_zone && APP_ChannelMode() ? s_zone->get(APP_Side() == 'B') : 0u;

	if (z == s_zone_no)
		return;
	s_zone_no = (uint8_t)z;
	s_zone_name[0] = 0;
	if (z && z <= 24u && gAppsFlashOk) {
		EXTFLASH_Read(0xC200u + 16u * (z - 1u), (uint8_t *)s_zone_name, 12);
		for (unsigned i = 0; i < 12u; i++)
			if ((uint8_t)s_zone_name[i] < 32u || (uint8_t)s_zone_name[i] > 126u)
				s_zone_name[i] = 0;
		s_zone_name[12] = 0;
	}
}

/* ---- the light: low at night, and on while someone talks (the radio's own time for it may have passed) */
static bool dark(void)
{
	const GPIO_Port_t *p = GPIO_PIN_TO_PORT(PIN_LCD_BACKLIGHT);
	uint32_t b = GPIO_PIN_TO_BIT(PIN_LCD_BACKLIGHT);

	return !((p->OUT & b) || ((p->PU & b) && (p->PD & b)));   /* on, or dimmed (driver/backlight.c) */
}

static void light(void)
{
	static const uint8_t day[] = { 100, 50, 25, 10 };   /* the menu's BRIGHTNESS */
	SetRow_t o;
	int k = s_menu && s_menu->get(62, &o) && o.kind == SETK_LIST && o.a == 4 ? o.b & 3 : 0;

	if (!s_light || dark())                  /* setting a level would turn it on */
		return;
	s_light->level(LIGHT_SCREEN, !s_night ? day[k] : k == 3 ? 5 : 10);
	s_lit = true;
}

static void light_call(void)
{
	if (!s_light)
		return;
	if (s_state && !s_mine && dark()) {
		s_light->backlight(true);
		s_mine = true;
		s_all = s_draw = true;
	} else if (s_mine && !s_state && ms() - s_call.to > HANG) {
		s_light->backlight(false);
		s_mine = false;
	}
}

/* ---- who talks */
static void who(void)
{
	const DmrSlot_t *o = 0;
	uint32_t now = ms();
	Call_t *c = &s_call;

	/* A strong signal that reads as a weak one: the wire's pin with no wire on it, which the system's look took for one (a radio of
	 * Tony's, 2027-01-01: color codes 10, 5, 9 for a repeater's 1, a seventh of the voice's bits wrong, nobody's ID) */
	if (!s_internal && s_dbm > -110 && s_odd < 3u) {
		if (gDmr.cc != 0xFFu && gDmr.cc != s_cc) {
			s_odd += s_cc != 0xFFu;
			s_cc = gDmr.cc;
		}
		if (gDmr.errs > 9u && gDmr.voice > 60u && !gDmr.lc_ok)
			s_odd = 3;
	}
	if (gDmr.syncs != s_syncs)
		s_syncs = gDmr.syncs, s_sync_t = now | 1u;
	if (s_cur != NONE && gDmr.t[s_cur].voice)    /* the one heard; else one that talks, encrypted ones too */
		o = &gDmr.t[s_cur];
	for (unsigned t = 0; !o && t < 2u; t++)
		if (gDmr.t[t].voice && !(s_want && gDmr.t[t].slot && gDmr.t[t].slot != s_want))
			o = &gDmr.t[t];
	if (!o) {
		if (s_state)
			s_state = 0, s_draw = true;
		return;
	}
	if (!s_state || (o->slot && c->slot && o->slot != c->slot) || (o->known && c->known && (o->src != c->src || o->dst != c->dst))) {
		bool same = c->any && !s_state && now - c->to < 700u && (!o->known || o->src == c->src);   /* a fade, not another call */
		if (!same) {
			c->name[0] = 0;
			c->known = c->enc = c->emerg = false;
			c->src = c->dst = 0;
			c->from = now;
		}
		s_draw = true;
	}
	s_state = 1;
	c->any = true;
	c->to = now;
	c->slot = o->slot;
	c->enc = o->enc;
	c->emerg = o->emerg;
	if (!o->known)
		return;
	if (!c->known || o->alias[0]) {
		unsigned i = 0;
		while (i < NAMES && (s_names[i].src != o->src || !o->src))
			i++;
		if (o->alias[0]) {
			if (i == NAMES)
				i = s_names_at++ % NAMES;
			s_names[i].src = o->src;
			/* it comes in pieces: a shorter one does not take the place of the whole one kept */
			unsigned n = 0, k = 0;
			while (o->alias[n] && o->alias[n] == s_names[i].name[n])
				n++;
			while (s_names[i].name[k])
				k++;
			if (o->alias[n] || n > k)
				copy(s_names[i].name, o->alias, sizeof s_names[i].name);
		}
		if (i < NAMES)
			copy(c->name, s_names[i].name, sizeof c->name);
	}
	c->known = true;
	c->src = o->src;
	c->dst = o->dst;
	c->group = o->group;
}

/* ---- the keys held, or after F */
static void second(int d)
{
	char b[14];

	s_draw = true;
	switch (d) {
	case 7: case 9:
		if (s_internal) {
			note("NO WIRE");
			break;
		}
		if (d == 9 ? s_keep[0] < 9u : s_keep[0] > 1u)
			s_keep[0] += d == 9 ? 1u : 0xFFu;
		if (s_on)
			wire_level();
		(void)num(put(b, "WIRE "), s_keep[0], 1);
		note(b);
		break;
	case 8:
		s_night = !s_night;
		s_keep[1] = s_night;
		note(s_night ? "NIGHT" : "DAY");
		s_all = true;
		light();
		break;
	default: no(); break;
	}
}

static void hold_tick(void)
{
	uint32_t m = s_input ? s_input->down() & INPUT_KEYS : 0u, now_t = ms();
	uint8_t now = 255;

	for (uint8_t i = 0; m; i++, m >>= 1)
		if (m & 1u)
			now = i;
	if (s_f && now_t - s_f_t >= 5000u)
		s_f = false, s_draw = true;
	if (now != s_down) {
		if (s_down == (uint8_t)KEY_HASH && s_own_hash && s_may_hold)   /* # let go before its time: F */
			s_f = !s_f, s_f_t = now_t, s_draw = true;
		if (now == 255u)
			s_may_hold = false;
		if (now == (uint8_t)KEY_HASH && s_own_hash) {
			s_mine = false;
			s_may_hold = !s_scan && !typing() && !(s_menu && s_menu->keylock(-1));
			if (s_scan)
				tune(TO_CHANNEL, (uint32_t)s_chan);
		}
		s_down = now;
		s_down_t = now_t;
	} else if (now != 255u && s_may_hold && now_t - s_down_t >= 500u) {
		int d = KEY_Digit((KEY_Code_t)now);
		s_may_hold = false;
		if (now == (uint8_t)KEY_HASH)
			s_f = false, scan_on(), s_draw = true;
		else if (d >= 0) {
			drop();
			second(d);
		}
	}
}

/* ---- the screen */
static void card(void) { box(0, 14, 128, 84, 8, s_state ? mix(C_BG, s_call.enc ? C_WARN : C_RX, 1, 6) : C_CARD); }

static void draw_scan(void)
{
	card();
	for (int i = 0; i < 6; i++)          /* the handle, the ring, the glass */
		box(69 + 3 * i, 48 + 3 * i, 8, 8, 4, C_WARN);
	box(41, 19, 38, 38, 19, C_WARN);
	box(46, 24, 28, 28, 14, mix(C_CARD, C_WARN, 1, 6));
	large(&F_C2, "SCAN DMR", 16, 85, C_WARN);
	band(B_SCAN, 14, 87);
	band(B_PILLS, 101, 14);
	part(P_BAR, 0, 118, 0, 8, (int)(ms() / 160u) & (BARS - 1), 3);
	band(B_METER, 115, 13);
}

/* The name as large as it goes: on one line, or on two broken at a space when that makes it larger */
static void draw_name(const char *name, uint16_t c)
{
	static char one[18], two[18];
	int size = size_of(&F_C2, name, 32), best = size + size / 6, at = -1;

	for (int i = 1; name[i] && i < 17; i++)
		if (name[i] == ' ') {
			int a, b;
			copy(one, name, (unsigned)i + 1u);
			a = size_of(&F_C2, one, 20);
			b = size_of(&F_C2, name + i + 1, 20);
			a = b < a ? b : a;
			if (a > best)
				best = a, at = i;
		}
	if (at < 0) {
		large(&F_C2, name, size, 56, c);
		return;
	}
	copy(one, name, (unsigned)at + 1u);
	copy(two, name + at + 1, sizeof two);
	large(&F_C2, one, best, 46, c);
	large(&F_C2, two, best, 67, c);
}

static char *group(char *d, const Call_t *c) { return num(put(d, c->group ? "TG " : "TO "), c->dst, 1); }

static void draw(void)
{
	const Call_t *c = &s_call;
	uint32_t now = ms(), gone = now - c->to;
	bool talk = s_state != 0, show = talk || (c->any && gone < HANG), signal = s_run && gDmr.cc != 0xFFu && s_sync_t && now - s_sync_t < 1500u;
	bool odd = s_run && s_odd >= 3u;
	bool lens = s_scan && !talk && !s_talk;
	uint16_t live = c->enc ? C_WARN : talk ? C_RX : C_SOFT;
	int ch = s_scan ? s_chan : APP_Channel(), x;
	char a[24], b[24], side[4], *p;          /* until their band is sent */

	if (s_lens != lens)
		s_lens = lens, s_all = true;
	if (s_all)
		s_dirty = 255, s_all = false;
	s_sent = s_more = false;

	/* the bar: the channel's name, else the zone; the battery */
	{
		const char *n = s_scan ? s_scan_name : ch >= 0 ? APP_ChannelName() : 0;
		unsigned pc = BATTERY_Percent();
		text(&F_M, lens ? s_zone_name[0] ? s_zone_name : "ALL CHANNELS" : n && n[0] && n[0] != ' ' ? n : s_zone_name[0] ? s_zone_name : "MAXI DMR", 3, 3, C_GREY);
		if (s_batt == 2) {
			unsigned mv = BATTERY_Millivolts() + 50u;
			(void)put(num(put(num(a, mv / 1000u, 1), "."), mv / 100u % 10u, 1), "V");
		} else
			(void)put(num(a, pc, 1), "%");
		x = R - width(&F_M, a);
		box(x - 4, 0, 132 - x, 14, 0, C_BG);
		text(&F_M, a, x, 3, pc < 15u ? C_TX : C_TEXT);
		band(B_TOP, 0, 14);
	}
	if (lens) {
		draw_scan();
		return;
	}

	/* the slot, the channel's number; at the right the time of the call */
	card();
	if (typing())
		text(&F_C2, s_typed_n ? "CH" : "MHZ", 8, 19, C_WARN);
	else {
		if (show ? c->slot : s_want)
			(void)num(put(side, "TS"), show ? c->slot : s_want, 1);
		else
			(void)put(side, show ? "TS" : "1+2");
		x = width(&F_M, side) + 8;
		box(5, 18, x, 15, 4, live);
		text(&F_M, side, 9, 22, C_BG);
		x += 10;
		if (ch < 0)
			(void)put(a, "VFO");
		else
			(void)num(a, (unsigned)ch + 1u, 3);
		text(&F_C2, a, x, 19, C_TEXT);
		b[0] = 0;
		if (show)
			(void)clock_text(b, c->to - c->from);
		text_r(&F_C2, b, R - 2, 19, live);
	}
	band(B_HEAD, 14, 22);

	/* who talks: the name sent, else the ID; or the frequency; or what is typed */
	card();
	if (s_typed_n) {
		p = b;
		for (unsigned i = 0, d = s_typed_n == 3u ? 100u : s_typed_n == 2u ? 10u : 1u; i < 3u; i++, d /= 10u)
			*p++ = i < s_typed_n ? (char)('0' + s_typed / d % 10u) : '_';
		*p = 0;
		large(&F_XL, b, 30, 57, C_WARN);
	} else if (s_fe_n) {
		unsigned m = s_fe_dot ? s_fe_dot : 3u;
		p = b;
		for (unsigned i = 0; i < m + 3u || i < s_fe_n; i++) {
			if (i == m)
				*p++ = '.';
			*p++ = i < s_fe_n ? s_fe[i] : '_';
		}
		*p = 0;
		large(&F_XL, b, size_of(&F_XL, b, 30), 57, C_WARN);
	} else if (show && c->name[0])
		draw_name(c->name, live);
	else if (show && !c->known)
		large(&F_C2, "VOICE", 28, 56, live);
	else {
		(void)(show ? num(b, c->src, 1) : mhz(b, s_run ? s_freq : gVfo.freq));
		large(&F_XL, b, size_of(&F_XL, b, 30), 57, show ? live : C_TEXT);
	}
	band(B_BIG, 36, 41);

	/* the talkgroup; or what the app is at */
	card();
	if (!typing()) {
		if (show && c->known)
			(void)group(a, c);
		else
			(void)put(a, odd ? "SEE RX AUDIO" : show ? "" : !s_rx ? "NO ROOM" : s_busy ? "RX BUSY" : !s_run ? "STOPPED" : signal ? "DMR SIGNAL" : "LISTENING");
		large(&F_C2, a, size_of(&F_C2, a, show && !c->name[0] ? 20 : 16), show ? 88 : 87, odd && !(show && c->known) ? C_WARN : show ? C_TEXT : !s_run ? C_WARN : signal ? C_RX : C_SOFT);
	}
	band(B_FREQ, 77, 24);

	/* the badges: color code, the other slot's group, encrypted, no voice without the wire; how noisy the voice is, or the level */
	if (s_note_t || s_f) {
		large(&F_C2, s_note_t ? s_note : "F", size_of(&F_C2, s_note_t ? s_note : "F", 14), 108, C_SOFT);
	} else {
		char g[16], q[10];
		int end;
		if (talk && gDmr.errs)
			(void)num(put(q, "ERR "), gDmr.errs - 1u, 1);
		else
			(void)num(put(q, s_dbm < 0 ? "-" : ""), (unsigned)(s_dbm < 0 ? -s_dbm : s_dbm), 1);
		end = R - badge_w(q);
		x = 3;
		if (gDmr.cc != 0xFFu && s_run) {
			(void)num(put(b, "CC "), gDmr.cc, 1);
			x = badge(b, x, C_SOFT);
		}
		if (show && c->enc)
			x = badge("ENC", x, C_WARN);
		if (show && c->emerg)
			x = badge("SOS", x, C_TX);
		for (unsigned t = 0; s_run && talk && t < 2u; t++) {
			const DmrSlot_t *o = &gDmr.t[t];
			if (o->voice && o->known && o->slot && o->slot != c->slot) {   /* the other slot talks too */
				(void)num(put(num(g, o->slot, 1), ":"), o->dst, 1);
				if (x + badge_w(g) < end)
					x = badge(g, x, C_RX);
			}
		}
		if (s_run && x + badge_w(voice_to()) < end)
			(void)badge(voice_to(), x, mute() ? C_GREY : C_RX);
		(void)badge(q, end, talk && gDmr.errs > 8u ? C_WARN : C_GREY);
	}
	band(B_PILLS, 101, 14);

	/* nobody talks: who did last, and how long ago. Else the level, -130 to -50 dBm */
	if (!show && c->any) {
		p = b;
		if (c->name[0]) {
			for (unsigned i = 0; c->name[i] && c->name[i] != ' ' && i < 10u; i++)
				*p++ = c->name[i];
			*p = 0;
		} else if (c->known)
			p = num(p, c->src, 1);
		else
			p = put(p, "VOICE");
		if (c->known)
			(void)group(put(p, " "), c);
		(void)ago(a, gone);
		text(&F_M, b, 3, 118, C_TEXT);
		x = R - width(&F_M, a);
		box(x - 4, 115, 132 - x, 13, 0, C_BG);
		text(&F_M, a, x, 118, C_SOFT);
	} else {
		int n = (s_dbm + 130) * 2 / 5;
		part(P_BAR, 0, 118, 0, 8, !s_run || n < 0 ? 0 : n > BARS ? BARS : n, 0);
	}
	band(B_METER, 115, 13);
}

/* ---- the app */
static void enter(void)
{
	(void)APP_RxOpen("MAXI DMR", true);      /* looks for the wire and says what it found, about 2 s */
	s_menu = (const MenuFeature_t *)SYS_Feature(SYS_FEATURE_MENU, 1);
	s_zone = (const ZoneFeature_t *)SYS_Feature(SYS_FEATURE_ZONE, 1);
	s_input = (const InputFeature_t *)SYS_Feature(SYS_FEATURE_INPUT, 1);
	s_light = (const LightFeature_t *)SYS_Feature(SYS_FEATURE_LIGHT, 2);
	s_store = (const StorageFeature_t *)SYS_Feature(SYS_FEATURE_STORE, 1);
	s_own_hash = s_input && s_input->claim(INPUT_BIT(KEY_HASH));
	if (!(s_store && s_store->load(KEEP_KEY, s_keep, 2) == 2u && s_keep[0] - 1u < 9u))
		s_keep[0] = 5, s_keep[1] = 0;
	s_kept[0] = s_keep[0];
	s_kept[1] = s_keep[1];
	s_night = s_keep[1] == 1u;
	s_internal = APP_RxInternal();
	s_down = 255;
	s_zone_no = 255;
	s_cur = NONE;
	s_may_hold = s_f = s_lit = s_mine = s_lens = s_busy = false;
	s_note_t = 0;
	s_want = 0;
	s_call.any = false;
	s_dbm = -130;
	drop();
	s_all = s_draw = true;
	APP_HoldSaves(true);
	APP_OwnSide();
	s_line = malloc(384);
	if (s_line)
		((uint8_t *)s_line)[383] = 0;
	buffers();
	start();
}

static void leave(void)
{
	stop();
	buffers_free();
	free(s_line);
	s_line = 0;
	if (s_store && (s_keep[0] != s_kept[0] || s_keep[1] != s_kept[1]))
		(void)s_store->save(KEEP_KEY, s_keep, 2);   /* only here: a write holds the radio up */
	APP_HoldSaves(false);
}

static AppsResult_t key(KEY_Code_t k)
{
	int d = KEY_Digit(k);
	bool f = s_f, up = k == KEY_ACT_UP, step = up || k == KEY_ACT_DOWN;

	s_draw = true;
	s_mine = false;                          /* the light is the radio's again */
	s_f = false;
	s_may_hold = d >= 0 && !f && !typing() && !s_scan;
	if (s_scan) {                            /* UP/DN turn it, EXIT goes back, any other key stops it there */
		if (step)
			(void)scan_go(up ? 1 : -1);
		else if (k == KEY_ACT_EXIT)
			start();
		else
			tune(TO_CHANNEL, (uint32_t)s_chan);
		return APPS_STAY;
	}
	if (f && d >= 0 && !typing()) {
		second(d);
		return APPS_STAY;
	}
	if (d >= 0) {
		s_type_t = ms();
		if (APP_ChannelMode()) {
			s_typed = (uint16_t)(s_typed * 10u + (unsigned)d);
			if (++s_typed_n == 3u)
				set_channel();
		} else {
			s_fe[s_fe_n++] = (char)('0' + d);
			if (s_fe_n >= (s_fe_dot ? s_fe_dot : 3u) + 5u)
				set_freq();
		}
	} else if (k == KEY_STAR) {
		if (s_fe_n) {
			if (s_fe_n <= 4u && !s_fe_dot)
				s_fe_dot = s_fe_n;
		} else if (!s_typed_n)
			tune(TO_ZONE, 0);
	} else if (k == KEY_ACT_MENU) {
		if (s_typed_n)
			set_channel();
		else if (s_fe_n)
			set_freq();
		else if (s_run)
			stop();
		else
			start();
	} else if (k == KEY_ACT_EXIT) {
		if (!typing())
			return APPS_EXIT;
		drop();
	} else if (k == KEY_VM)
		tune(TO_MODE, 0);
	else if (k == KEY_EQUALS) {
		s_want = (uint8_t)((s_want + 1u) % 3u);
		s_cur = NONE;
		s_vin = s_vout;
		note(s_want == 0u ? "SLOT 1+2" : s_want == 1u ? "SLOT 1" : "SLOT 2");
	} else if (step)
		tune(TO_STEP, up);
	return APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	uint32_t now;

	if (s_run) {
		DMR_Poll();
		sound();
		who();
		if (s_scan)
			scan_step();
	}
	now = ms();
	hold_tick();
	light_call();
	if (s_night && !s_lit)
		light();
	if (s_note_t && now - s_note_t >= 1500u && now - s_note_t < 0x80000000u)
		s_note_t = 0, s_draw = true;
	if (typing() && now - s_type_t >= 1500u && now - s_type_t < 0x80000000u) {
		if (s_fe_n >= (s_fe_dot ? s_fe_dot : 3u) + 3u)
			set_freq(), s_draw = true;
		else if (now - s_type_t >= 6000u)
			drop(), s_draw = true;
	}
	if (s_run && now - s_level_t >= 200u) {
		s_level_t = now;
		s_dbm = (int16_t)dbm();
		s_draw = true;
	}
	if (full) {
		SetRow_t o;
		s_batt = s_menu && s_menu->get(44, &o) && o.kind == SETK_LIST && o.b > 0 ? (uint8_t)o.b : 1;
		ST7735S_FillRect(0, 0, 128, 128, C_BG);
		s_all = true;
	}
	if (s_all || s_draw || s_more || now - s_draw_t >= 250u) {   /* one band a turn: the signal is read between */
		s_draw = false;
		s_draw_t = now;
		zone_look();
		draw();
	}
	return APPS_STAY;
}

#ifdef __clang__
#pragma clang attribute pop
#endif

USER_APP_RX("MAXI DMR", enter, key, tick, leave,
	"MENU  STOP / LISTEN\nUP/DN 0-9  CHANNEL\n=  SLOT 1, 2, BOTH\n*  NEXT ZONE\nHOLD #  SCAN\nHOLD 8  NIGHT OR DAY\nHOLD 7/9  WIRE LEVEL\nRECEIVE ONLY. VOICE\nNEEDS THE WIRE MOD");

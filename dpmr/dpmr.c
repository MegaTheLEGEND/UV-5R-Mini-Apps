// dPMR, two-way: received and decoded here (dpmrrx.c, dvoice.c), talked from the built-in microphone (dpmrtx.c, ambeq.c,
// imbe.cpp).
#define APP_VERSION "3.0"
#define APP_MODES "DPMR"
#define APP_NEEDS "SYS_Feature"
#include "app/userapp.h"
// one setting of a mode: a callsign (text, max characters) or a number (up to max), at its place in Call_t
#ifndef FIELD_H
#define FIELD_H
#include <stddef.h>
#include "txmode.h"
enum { F_TEXT, F_NUM, F_CODE };              // F_CODE: a number in a uint16_t
typedef struct { char label[10]; uint8_t type, at; uint32_t max; } Field_t;
#endif


#define MODE_TITLE "DPMR"
#define MODE_KEY   0x32504D44u                           // "DMP2"
static const Field_t FIELDS[] = {
	{ "MY ID",   F_NUM,  offsetof(Call_t, id), 9999999 },
	{ "TO ID",   F_NUM,  offsetof(Call_t, dst), 9999999 },
	{ "COLOR",   F_CODE, offsetof(Call_t, code), 63 },
};

static void mode_defaults(Call_t *c)
{
	c->id = 1;
	c->dst = 2;
}

static void mode_reply(const char *who, Call_t *c)       // "source > called": the source
{
	uint32_t v = 0;

	while (*who >= '0' && *who <= '9')
		v = v * 10u + (uint32_t)(*who++ - '0');
	if (v)
		c->dst = v;
}

#include "shell.h"
USER_APP_FULL("DPMR", enter, key, tick, leave, false, true, KEY_HELP, own_rx);

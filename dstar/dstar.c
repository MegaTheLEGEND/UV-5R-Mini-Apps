// D-STAR, two-way: received and decoded here (dstarrx.c, dvoice.c), talked from the built-in microphone (dstartx.c,
// ambeq.c, imbe.cpp).
#define APP_VERSION "3.0"
#define APP_MODES "D-STAR"
#define APP_NEEDS "SYS_Feature"
#include "app/userapp.h"
#include "txmode.h"
// one setting of a mode: a callsign (text, max characters) or a number (up to max), at its place in Call_t
#ifndef FIELD_H
#define FIELD_H
#include <stddef.h>
#include "txmode.h"
enum { F_TEXT, F_NUM, F_CODE };              // F_CODE: a number in a uint16_t
typedef struct { char label[10]; uint8_t type, at; uint32_t max; } Field_t;
#endif


#define MODE_TITLE "D-STAR"
#define MODE_KEY   0x32545344u                           // "DST2"
static const Field_t FIELDS[] = {
	{ "MY CALL", F_TEXT, offsetof(Call_t, from), 8 },
	{ "UR CALL", F_TEXT, offsetof(Call_t, to), 8 },
	{ "MESSAGE", F_TEXT, offsetof(Call_t, msg), 20 },
	{ "RPT1",    F_TEXT, offsetof(Call_t, rpt1), 8 },
	{ "RPT2",    F_TEXT, offsetof(Call_t, rpt2), 8 },
};

static void mode_defaults(Call_t *c)
{
	memcpy(c->from, "N0CALL", 7);
	memcpy(c->to, "CQCQCQ", 7);
}

static void mode_reply(const char *who, Call_t *c)       // to the one who called (up to a space or a slash)
{
	unsigned i = 0;

	for (; i < 8u && who[i] && who[i] != ' ' && who[i] != '/' && who[i] != '>'; i++)
		c->to[i] = who[i];
	c->to[i] = 0;
}

#include "shell.h"
USER_APP_FULL("D-STAR", enter, key, tick, leave, false, true, KEY_HELP, own_rx);

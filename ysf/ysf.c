// YSF (System Fusion), two-way: received and decoded here (ysfrx.c, dvoice.c; voice narrow and wide), talked from the
// built-in microphone with the narrow voice (ysftx.c, imbe.cpp).
#define APP_VERSION "3.0"
#define APP_MODES "YSF"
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


#define MODE_TITLE "YSF"
#define MODE_KEY   0x32465359u                           // "YSF2"
static const Field_t FIELDS[] = {
	{ "MY CALL", F_TEXT, offsetof(Call_t, from), 10 },
	{ "TO",      F_TEXT, offsetof(Call_t, to), 10 },
};

static void mode_defaults(Call_t *c)
{
	memcpy(c->from, "N0CALL", 7);
	memcpy(c->to, "ALL", 4);
}

static void mode_reply(const char *who, Call_t *c)       // to the one who called (the first word of who)
{
	unsigned i = 0;

	for (; i < 10u && who[i] && who[i] != ' ' && who[i] != '>'; i++)
		c->to[i] = who[i];
	c->to[i] = 0;
}

#include "shell.h"
USER_APP_FULL("YSF", enter, key, tick, leave, false, true, KEY_HELP, own_rx);

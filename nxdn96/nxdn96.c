// NXDN96, two-way: received and decoded by the NXDN receiver (nxdnrx.c, avoice.c), talked from the built-in microphone
// (nxdntx.c), with the sweep and trunk following (nxdn48/trunk.h).
#define APP_VERSION "3.1"
#define APP_MODES "NXDN96"
#define APP_NEEDS "SYS_Feature"
#include "app/userapp.h"
#include "nxdn.h"
// one setting of a mode: a callsign (text, max characters) or a number (up to max), at its place in Call_t
#ifndef FIELD_H
#define FIELD_H
#include <stddef.h>
#include "txmode.h"
enum { F_TEXT, F_NUM, F_CODE };              // F_CODE: a number in a uint16_t
typedef struct { char label[10]; uint8_t type, at; uint32_t max; } Field_t;
#endif


#define MODE_GROUPS 1
#define MODE_TITLE "NXDN96"
#define MODE_KEY   0x3639444Eu                           // "ND96"
#define MODE_TRUNK 1
static const Field_t FIELDS[] = {
	{ "UNIT ID", F_NUM, offsetof(Call_t, id), 65535 },
	{ "GROUP",   F_NUM, offsetof(Call_t, dst), 65535 },
	{ "RAN",     F_CODE, offsetof(Call_t, code), 63 },
};

static void mode_defaults(Call_t *c)
{
	c->id = 1;
	c->dst = 1;
	c->code = 1;
}

static void mode_reply(const char *who, Call_t *c)       // "source>group": that group
{
	while (*who && *who != '>')
		who++;
	uint32_t v = 0;
	while (*who && *++who >= '0' && *who <= '9')
		v = v * 10u + (uint32_t)(*who - '0');
	if (v)
		c->dst = v;
}

#include "shell.h"
USER_APP_FULL("NXDN96", enter, key, tick, leave, false, true, KEY_HELP, own_rx);

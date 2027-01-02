// M17, two-way: received and decoded here (m17rx.c, codec2.c), talked from the built-in microphone (m17tx.c, c2enc.c).
#define APP_VERSION "2.0"
#define APP_MODES "M17"                                  // MODULATION offers it
#define APP_NEEDS "SYS_Feature"
#include "app/userapp.h"
#include "field.h"

#define MODE_TITLE "M17"
#define MODE_KEY   0x3237314Du                           // "M172"
static const Field_t FIELDS[] = {
	{ "MY CALL", F_TEXT, offsetof(Call_t, from), 9 },
	{ "TO",      F_TEXT, offsetof(Call_t, to), 9 },
};

static void mode_defaults(Call_t *c)
{
	memcpy(c->from, "N0CALL", 7);
	memcpy(c->to, "ALL", 4);
}

static void mode_reply(const char *who, Call_t *c)       // to the one who called (the first word of who)
{
	unsigned i = 0;

	for (; i < 9u && who[i] && who[i] != ' ' && who[i] != '>'; i++)
		c->to[i] = who[i];
	c->to[i] = 0;
}

#include "shell.h"
USER_APP_FULL("M17", enter, key, tick, leave, false, true, KEY_HELP, own_rx);

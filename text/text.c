/* Open-UV5R-Mini: TEXT (ENABLE_APP_TEXT): text messages on the selected side's frequency, to and from other radios while the app
 * is open. Two kinds of packets, * changes:
 *   5RM  the UV-5R Mini mod by jakegarrett13-afk (radio/txt.h): up to 50 characters, answered by the other radio
 *   K5   the messenger of piotr022's UV_K5_playground: 72 bytes as UV-K5's AirCopy sends them, not answered
 * Each message starts with the radio's name and a colon (3: not). The first after a minute without a packet calls the others' radios: a DTMF code
 * opens TEXT on them (4: not). Keys: 1 write, 2 a ready message, UP/DOWN and MENU read one, 0 clear, EXIT. docs/TEXT.md. Not tried on a radio yet. */
#include "app/userapp.h"
#include "app/textcore.h"
#include "app/keys.h"
#include "radio/radio.h"

/* The UV-K5's AirCopy: 1200 baud FSK, the sync word the BK4819 starts up with, its own CRC, scrambled. Facts from
 * egzumer's UV-K5 firmware (Apache-2.0). */
static const TcModem_t MODEM_K5 = {
	0x3065, 0x00C1, 0x85CF, 0xAB45, 0x5665, 0x4700, 0x4700, 0x0068, 0x0068, 0x2800, 0x3000, 36, 4, false, 0
};
static const TcProto_t P5RM = { "TEXT 5RM", &TC_MODEM_5RM, TXT_CHARS, false, TXT_Seal, TXT_Open };
static const TcProto_t PK5 = { "TEXT K5", &MODEM_K5, 0, false, 0, 0 };

static TextCore_t T;                     /* the messages are gone when the app is left: no RAM to keep them */
static bool       s_k5;

static void enter(void)
{
	T.proto = s_k5 ? &PK5 : &P5RM;
	TC_Enter(&T);
}

static void leave(void) { TC_Leave(&T); }

static AppsResult_t key(KEY_Code_t k)
{
	if (k == KEY_STAR && T.view == 0) {
		if (!TC_Idle(&T)) {
			TC_Say(&T, "STILL SENDING");
			return APPS_STAY;
		}
		TC_Leave(&T);
		s_k5 = !s_k5;
		enter();
		return APPS_STAY;
	}
	if (k == KEY_3 && T.view == 0) {
		T.plain = !T.plain;
		TC_Say(&T, T.plain ? "SENT WITHOUT NAME" : "SENT WITH THE NAME");
		return APPS_STAY;
	}
	if (k == KEY_4 && T.view == 0) {
		T.quiet = !T.quiet;
		TC_Say(&T, T.quiet ? "CALLS NOBODY" : "OPENS THEIR TEXT");
		return APPS_STAY;
	}
	return TC_Key(&T, k);
}

static AppsResult_t tick(bool full)
{
	TC_Tick(&T);
	TC_Draw(&T, full);
	return APPS_STAY;
}

USER_APP_FULL("TEXT", enter, key, tick, leave, false, true,
	"1      WRITE\n2      READY MESSAGES\n3 NAME IN FRONT, OR NOT\n4 OPEN THEIR TEXT, NOT\nUP/DN  PICK   MENU READ\n*      5RM / UV-K5\n0      CLEAR THE LIST\nEXIT   STOP / LEAVE\n"
	"WRITING: * DELETES\n F 123/ABC  MENU SENDS\n= DELIVERED ! IT WASNT", 0);

/* MENU -> APPS -> MORSE. The on-radio CW keyer, receiver and tuning controls. */
#include "cw.h"

#define APP_RF "TX"                   /* the app image must declare guarded RF */

static const char *s_why;

static void enter(void)
{
	const InputFeature_t *input = SYS_Feature(SYS_FEATURE_INPUT, INPUT_FEATURE_REV);
	const RfFeature_t *rf = SYS_Feature(SYS_FEATURE_RF, RF_FEATURE_REV);

	s_why = 0;
	if (!input || input->size < offsetof(InputFeature_t, release) + sizeof(input->release) ||
	    !rf || rf->size < offsetof(RfFeature_t, why) + sizeof(rf->why)) {
		s_why = "CW NEEDS NEW SYSTEM";
		return;
	}
	if (!CW_Open(input, rf))
		s_why = "CW RADIO BUSY";
}

static AppsResult_t key(KEY_Code_t k)
{
	if (CW_Key(k))
		return CW_Active() ? APPS_STAY : APPS_EXIT;
	return k == KEY_ACT_EXIT ? APPS_EXIT : APPS_STAY;
}

static AppsResult_t tick(bool full)
{
	if (CW_Active())
		CW_Tick(full);
	else if (full) {
		Clear("CW RADIO", "");
		Print(0, s_why, COLOR_WARN);
	}
	return APPS_STAY;
}

USER_APP_FULL("MORSE", enter, key, tick, CW_Close, false, false,
	"PTT-A/B DIT/DAH\nUP/DN   TUNE\n4 6     KEYER SPEED\n"
	"1 2 3   QSK/LOCAL/RX\n7 8     A/B/SWAP\n*       WATERFALL\nEXIT    LEAVE", CW_Busy);

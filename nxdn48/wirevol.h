// How loud the receiver's raw sound goes onto the wire, the same file in every voice app. The wire and the speaker hear the same output of
// the radio chip: louder reads a weak wire better, quieter leaves less of the signal's own noise under the decoded voice. Keys 7 and 8,
// 1 to 9, kept in the app's own bytes. The level is REG_48: bits 4-9 the gain, bits 0-3 the DAC's gain. 5 is 0xB3B0, Sean's choice by
// ear; below it 3 dB a step off the gain, above it 4 more of the DAC's 15.
#ifndef WIREVOL_H
#define WIREVOL_H
#include "app/audiolink.h"
#include "bt/bt.h"
#include "app/appdata.h"
#include "driver/extflash.h"
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)

// Keep PC6 when built with headers from before RX AUDIO.
#ifndef SYS_FEATURE_RX_AUDIO
#define APP_RxStart WIRE_Start
#define APP_RxInternal() false
#endif
static bool s_wv_internal, s_wv_busy;

// No voice can come: the internal input has the speaker's converter. With Listen on (the web page) it goes to the phone.
// Or to a Bluetooth speaker or headphones, with AUDIO LINK (spare[1] is 0 on a system that does not send the voice there).
static bool wv_speaker(void) { return gBtRaw.links && gBtRaw.spare[1]; }
static bool wv_mute(void) { return s_wv_internal && !AUDIO_On() && !wv_speaker(); }

static bool wv_start(WireTap_t tap)
{
	s_wv_busy = !APP_RxStart(tap);
	if (s_wv_busy) {
		if (gAppMode)
			APP_ModeSay("RX AUDIO BUSY", COLOR_WARN);
		return false;
	}
	s_wv_internal = APP_RxInternal();
	if (s_wv_internal && gAppMode)
		APP_ModeSay(AUDIO_On() ? "VOICE TO THE PHONE" : wv_speaker() ? "VOICE TO BLUETOOTH" : "NO WIRE MOD: NO VOICE", COLOR_WARN);   // Listen on the web page
	return true;
}

#define WV_KEY 0x31565757u                               // "WWV1"
static uint8_t s_wv = 5u, s_wv_kept = 5u;

static const StorageFeature_t *wv_store(void)            // none on a system without it: the level then lasts until the app is left
{
	return (const StorageFeature_t *)SYS_Feature(SYS_FEATURE_STORE, 1);
}

// A system up to 1.0.27 does not open an app's bytes when it starts it as a mode. They are then read where they lie, never written:
// the shelf's sectors (module/shelf.h), this app's head by its name, and its last two sectors, a record in each (app/appdata.c).
static uint8_t wv_find(const char *name)                 // 0: none
{
	uint32_t d[6], seq = 0;                              // the shelf's head: magic, size, crc, id.flags.sectors.0; a record's: magic, seq, key, crc, len
	uint8_t v = 0;

	for (uint32_t s = 1; s < 256u;) {
		uint32_t at = EXTFLASH_APPS_LO + s * 4096u, n;
		char is[12];
		unsigned i = 0;

		EXTFLASH_Read(at, (uint8_t *)d, 16);
		n = d[3] >> 16 & 255u;
		if (d[0] != 0x31504158u || !n || s + n > 256u) {
			s++;
			continue;
		}
		s += n;
		EXTFLASH_Read(at + 24u, (uint8_t *)is, sizeof is);
		while (i < sizeof is - 1u && name[i] && name[i] == is[i])
			i++;
		if (name[i] != is[i] || n < 3u)
			continue;
		for (unsigned k = 1; k < 3u; k++) {
			uint32_t r = at + (n - k) * 4096u;
			uint8_t b;

			EXTFLASH_Read(r, (uint8_t *)d, 20);
			EXTFLASH_Read(r + 20u, &b, 1);
			if (d[0] == 0x31414441u && d[2] == WV_KEY && (d[4] & 0xFFFFu) == 1u && b - 1u < 9u && (!v || (int32_t)(d[1] - seq) > 0))
				v = b, seq = d[1];
		}
		break;
	}
	return v;
}

static void wv_load(const char *name)
{
	const StorageFeature_t *st = wv_store();
	uint8_t v = 0;

	s_wv_busy = false;
	s_wv_internal = APP_RxInternal();
	if (!(st && st->load(WV_KEY, &v, 1) == 1u) && gAppMode)
		v = wv_find(name);
	if (v - 1u < 9u)
		s_wv = s_wv_kept = v;
}

static void wv_save(void)                                // on leaving: a write holds the radio up, so not while it listens
{
	const StorageFeature_t *st = wv_store();

	if (st && s_wv != s_wv_kept && st->save(WV_KEY, &s_wv, 1) == 1u)
		s_wv_kept = s_wv;
}

// Without the wire there is no sound of our own to spoil, and the internal input is weak: always the loudest. At 5 a P25 control channel
// lost twice as many frames as at 9 (one NRF radio, 2026-12-28).
static void wv_set(void)
{
	uint16_t r = s_wv_internal ? 0xB3BFu : (uint16_t)(s_wv > 5u ? 0xB3AFu + (s_wv - 5u) * 4u : 0xB3B0u - (5u - s_wv) * 0x60u);

	if (BK4819_ReadRegister(0x48) != r)
		BK4819_WriteRegister(0x48, r);
}

static char *wv_line(char *o)                            // the end of the keys' row; o[0] is 0 on the internal input: the row is all this
{
	return s_wv_internal ? Put(o, AUDIO_On() ? "VOICE TO THE PHONE" : wv_speaker() ? "VOICE TO BLUETOOTH" : "VOICE NEEDS WIRE MOD") : PutInt(Put(o, "7/8 IN "), s_wv);
}

static bool wv_key(KEY_Code_t k, bool on)                // on: the app holds the receiver, so it is heard at once
{
	if (k != KEY_7 && k != KEY_8)
		return false;
	if (s_wv_internal)
		return true;
	if (k == KEY_8 ? s_wv < 9u : s_wv > 1u)
		s_wv += k == KEY_8 ? 1u : 0xFFu;
	if (on)
		wv_set();
	return true;
}
#pragma clang attribute pop
#endif

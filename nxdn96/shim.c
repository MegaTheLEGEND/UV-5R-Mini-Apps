// See dv.h. SPDX-License-Identifier: GPL-3.0-or-later
#include "dv.h"
#include "app/userapp.h"
#include "driver/system.h"
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)

Dv_t gDv;
bool gDvInvert;
static uint32_t s_seen, s_voice_at, s_sync_at, s_syncs;
static bool s_on;

void DV_Reset(void *room)
{
	s_on = room != 0;
	NXDN_Reset(room);
	s_seen = 0;
	s_voice_at = 0;
	gDv.calls = 0;
	gDv.sealed = false;
}

void DV_Push(const int16_t *x, uint32_t n)
{
	int16_t b[WIRE_BLOCK];

	if (!gDvInvert) {
		NXDN_Push(x, n);
		return;
	}
	for (uint32_t i = 0; i < n && i < WIRE_BLOCK; i++)
		b[i] = (int16_t)-x[i];
	NXDN_Push(b, n);
}

void DV_Poll(void)
{
	const uint32_t now = SYSTEM_Raw(), sec = SYSTEM_TicksPerSec();

	if (!s_on)
		return;
	NXDN_Poll();
	if (gNxdn.voice != s_seen)
		s_seen = gNxdn.voice, s_voice_at = now | 1u;
	else if (s_voice_at && now - s_voice_at > sec)
		s_voice_at = 0;
	gDv.calls = gNxdn.calls;
	gDv.sealed = gNxdn.cipher != 0;
	if (gNxdn.syncs != s_syncs) {                // which way up the levels are: turned over while nothing is found
		s_syncs = gNxdn.syncs;
		s_sync_at = now;
	} else if (now - s_sync_at > 2u * sec) {
		s_sync_at = now;
		gDvInvert = !gDvInvert;
	}
}

void NXDN_Voice(const uint8_t *bits) { DV_Voice(bits); }
void NXDN_Cac(const uint8_t msg[19]) { (void)msg; }

bool MODE_Call(void) { return s_voice_at != 0; }

bool MODE_Who(char *b)
{
	if (!gNxdn.calls)
		return false;
	Put(PutInt(Put(PutInt(b, gNxdn.src), ">"), gNxdn.dst), "");
	return true;
}

void MODE_Line(unsigned row, char *b)
{
	if (row == 1u)
		PutInt(Put(b, gNxdn96 ? "NXDN96  RAN " : "NXDN48  RAN "), gNxdn.ran);
	else if (row == 2u && gNxdn.calls)
		PutInt(Put(b, "GROUP "), gNxdn.dst);
	else if (row == 3u && gNxdn.calls)
		PutInt(Put(b, "FROM "), gNxdn.src);
	else if (row == 4u && gNxdn.cipher)
		Put(b, "ENCRYPTED");
	else
		b[0] = 0;
}

void VOICE_Reset(void *room) { AVOICE_Reset(room); }
void VOICE_Frame(const uint8_t *bits, int16_t *out) { AVOICE_Frame(bits, out); }
#pragma clang attribute pop

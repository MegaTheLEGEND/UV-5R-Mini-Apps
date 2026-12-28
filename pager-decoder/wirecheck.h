// Is the receive-audio wire (the firmware's docs/RX-WIRE.md) in this radio? The same file in every app that reads it. The radio chip makes a
// 20 Hz tone, too low for the speaker and the ear, and the processor looks for it on the wire: 12.8 converter steps on an NRF radio with the wire,
// 0.0 on one without (WIRE TEST, tests/wiretone_app.c of the firmware, 2026-12-27; the measurement is that app's). Nothing is transmitted:
// REG_30 = 0x0302 has no VCO and no PA bits. Only a warning: the app goes on either way.
// Once each time the app is opened, 0.6 s, when it does not listen and the squelch is closed. Not as a mode of the main screen, which starts
// with every change of the channel.
#ifndef WIRECHECK_H
#define WIRECHECK_H
#include "driver/bk4819.h"

#define WC_SETTLE 2400u                                  // samples: 100 ms for the chip and the capacitors
#define WC_MEAN   1200u                                  // the last of them give the rest level
#define WC_N      4800u                                  // 200 ms, four turns of the tone

enum { WC_NOT_YET, WC_WIRE, WC_NONE, WC_UNKNOWN };
static uint8_t  s_wc;
static bool     s_wc_draw;
static uint32_t s_wc_open;
static int32_t  s_wc_i, s_wc_q, s_wc_sum, s_wc_mean;
static uint32_t s_wc_phase;
static volatile uint32_t s_wc_n;

static int32_t wc_sine(uint32_t phase)
{
	static const int16_t Q[17] = { 0, 3212, 6393, 9512, 12539, 15446, 18204, 20787, 23170, 25329, 27245, 28898, 30273, 31356, 32137, 32609, 32767 };
	unsigned a = phase >> 26, k = a & 31u;
	int32_t v = Q[k > 16u ? 32u - k : k];

	return a & 32u ? -v : v;
}

static void wc_tap(const int16_t *x, uint32_t n)         // in the sampler's interrupt
{
	for (; n && s_wc_n < WC_SETTLE + WC_N; n--, x++, s_wc_n++) {
		if (s_wc_n >= WC_SETTLE) {
			int32_t v = *x - s_wc_mean;
			s_wc_i += v * wc_sine(s_wc_phase) >> 11;
			s_wc_q += v * wc_sine(s_wc_phase + 0x40000000u) >> 11;
			s_wc_phase += (uint32_t)((20ull << 32) / WIRE_RATE);
		} else if (s_wc_n >= WC_SETTLE - WC_MEAN)
			s_wc_sum += *x;
		if (s_wc_n == WC_SETTLE - 1u)
			s_wc_mean = s_wc_sum / (int32_t)WC_MEAN;
	}
}

// the power of the 20 Hz on the wire (a converter step is 32, squared); -1: the sampler did not run
static int32_t wc_hear(void)
{
	s_wc_i = s_wc_q = s_wc_sum = s_wc_mean = 0;
	s_wc_phase = 0;
	s_wc_n = 0;
	if (!WIRE_Start(wc_tap))
		return -1;
	for (int t = 0; t < 500 && s_wc_n < WC_SETTLE + WC_N; t++)
		SYSTEM_DelayMs(1);
	WIRE_Stop();
	if (s_wc_n < WC_SETTLE + WC_N)
		return -1;
	s_wc_i /= 4 * (int32_t)WC_N;
	s_wc_q /= 4 * (int32_t)WC_N;
	return s_wc_i * s_wc_i + s_wc_q * s_wc_q;
}

// idle: the app holds neither the receiver nor the wire. In its key() too, so that the first key that listens does not come before it
static void wc_look(bool idle)
{
	static const uint8_t KEEP[4] = { 0x2B, 0x47, 0x48, 0x71 };
	uint16_t keep[4];
	int32_t off, on;

	if (s_wc != WC_NOT_YET || !idle || RADIO_State() != RADIO_RX || WIRE_On() || !(BK4819_ReadRegister(0x30) & 1u))
		return;
	for (unsigned k = 0; k < 4u; k++)
		keep[k] = BK4819_ReadRegister(KEEP[k]);
	BK4819_WriteRegister(0x2B, (uint16_t)(keep[0] | 0x0707u));   // no filters
	BK4819_WriteRegister(0x47, (uint16_t)((keep[1] & ~0x0F00u) | 0x0300u));   // the output: the tone
	BK4819_WriteRegister(0x48, 0xB3BF);
	BK4819_WriteRegister(0x70, 0);
	BK4819_WriteRegister(0x71, 206);                     // 20 Hz
	BK4819_WriteRegister(0x30, 0);
	BK4819_WriteRegister(0x30, 0x0302);
	off = wc_hear();
	BK4819_WriteRegister(0x70, 0x8000u | 32u << 8);
	on = off < 0 ? -1 : wc_hear();
	BK4819_WriteRegister(0x70, 0);
	BK4819_WriteRegister(0x30, 0);
	for (unsigned k = 0; k < 4u; k++)
		BK4819_WriteRegister(KEEP[k], keep[k]);
	RADIO_Apply();                                       // receive as before
	s_wc = on < 0 ? WC_UNKNOWN : on >= 64 * 64 && on / 25 >= off ? WC_WIRE : WC_NONE;   // two steps, and five times the quiet
	s_wc_draw = s_wc == WC_NONE;
}

// in the app's tick, once the opening key's beep is over. true: the screen again, its title has changed
static bool wc_tick(bool idle)
{
	bool draw;

	if (!s_wc_open)
		s_wc_open = gAppsUptimeMs | 1u;
	if (gAppsUptimeMs - s_wc_open >= 700u)
		wc_look(idle);
	draw = s_wc_draw;
	s_wc_draw = false;
	return draw;
}

static const char *wc_title(void) { return s_wc == WC_NONE ? "NO WIRE?" : "RX ONLY"; }
#endif

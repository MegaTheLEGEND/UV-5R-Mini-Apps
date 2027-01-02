// The transmitter every mode shares: the voice encoded on the radio as it is sent. The sound is the built-in
// microphone, heard through the radio chip while it transmits (REG_47 AF 4). The symbols go out on time by a timer's
// interrupt; the chip's tone is frozen and its gain is the frequency. The mode's frames and voice coder: txmode.h.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <stddef.h>
#include "app/userapp.h"
#include "driver/bk4819.h"
#include "driver/irq.h"
#include "driver/system.h"
#include "radio/radio.h"
#include "store/calib.h"
#include "txmode.h"
#include "platform/jl_sdk/fmrx.h"
#include "board.h"
#include "driver/gpio.h"
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)

void *malloc(size_t n);
void free(void *p);

#define R(a)       (*(volatile uint32_t *)(uintptr_t)(a))
#define ADC_CON_   R(0x001E3100u)
#define ADC_RES_   R(0x001E3104u)
#define PLL_CON1_  R(0x001E0044u)
#define WLA_CON4_  R(0x001E1910u)
#define WLA_CON25_ R(0x001E1964u)
#define DAC_DRV_   R(0x001E19C4u)
#define ADA_CON3_  R(0x001E19ECu)
#define DAC_RX     ((1u << 21) | (1u << 25))

bool tx_ptt;                             // held: a PTT started it, and letting go ends it

#define MIC  2048u                       // sound waiting for the encoder, 256 ms at 8 000 a second
#define RING (TXM_BAUD / 4u)             // a second of symbols
#define AHEAD_MS 60u                     // a margin: the sound comes no faster than it is sent
#define BLOCKS (TXM_PCM / 160u)

typedef struct {
	int16_t pcm[TXM_PCM];
	int16_t mic[MIC];
	uint8_t out[TXM_ROOM];
	uint8_t ring[RING];
} Work_t;

static struct {
	Work_t *w;
	volatile uint32_t in, out;
	uint32_t k, n, under;
	uint16_t last;
	uint32_t ticks, done;            // clock ticks since the first symbol, symbols gone by
	volatile uint32_t min, mout;     // the microphone's ring
	volatile uint8_t on, stop;       // symbols go out; the PTT is up
	uint8_t d;
	int32_t sum, rest, env, lost, peak;
} G __attribute__((section(".ram2.p25tx")));

// ---------------------------------------------------------------- the symbols, on time
// Timer 1 interrupts 4800 times a second and writes the next symbol, whatever the encoder is doing. The timer and
// the interrupt controller as the system uses them for the wire (driver/wire.c, driver/irq.c).
#define REG(a) (*(volatile uint32_t *)(a))
#define T1_CON REG(0x001E0500u)
#define T1_CNT REG(0x001E0504u)
#define T1_PRD REG(0x001E0508u)
#define T2_CNT REG(0x001E0604u)                  // the free running 375 kHz clock
#define IRQ_TIMER1 5u
#define VECTOR REG(0x0002BF00u + 4u * IRQ_TIMER1)
#define IPCON(n) REG(0x0010F100u + 4u * (n))
#define IPMASK REG(0x0010F1A8u)

// Each symbol goes out at its own time by the clock. A tick that comes late or not at all (seen while the processor
// is busy) then costs that one symbol, which the receiver's error correction mends, and nothing after it moves.
static __attribute__((interrupt(""))) void symbol_irq(void)
{
	static const uint8_t g[4] = TXM_GAINS;
	const uint16_t now = (uint16_t)T2_CNT;
	uint32_t want;
	const int32_t x16 = ((int)(ADC_RES_ & 0x3FFu) - 512) * 16;

	T1_CON |= 1u << 14;
	ADC_CON_ |= 0x40u;
	G.rest += (x16 * 256 - G.rest) >> 9;         // what stands still is taken off
	G.sum += x16 - (G.rest >> 8);
	if (++G.d == 3u) {
		if (G.min - G.mout < MIC)
			G.w->mic[G.min % MIC] = (int16_t)(G.sum / 3), G.min++;
		else
			G.lost++;
		G.d = 0;
		G.sum = 0;
	}
	if (!G.on)
		return;
	if (G.n++) {
		const uint16_t gap = (uint16_t)(now - G.last);
		G.ticks += gap;
	}
	G.last = now;
	want = (G.ticks * (TXM_BAUD / 600u) + 312u) / 625u + 1u;    // TXM_BAUD symbols to 375000 ticks of the clock
	while (G.done < want) {
		if (G.in == G.out) {
			G.under++;                           // nothing made yet: the carrier holds
			G.done = want;
			return;
		}
		if (G.done + 1u == want) {
			const uint32_t x = G.w->ring[G.out % RING] >> (2u * G.k) & 3u;
			BK4819_WriteRegister(0x70, (uint16_t)(0x8000u | (uint32_t)g[x] << 8));
		} else
			;                                    // its time passed: dropped
		G.done++;
		if (++G.k == 4u) {
			G.k = 0;
			G.out++;
		}
	}
}

static uint32_t s_old_vector, s_icfg;

static void symbols_start(void)
{
	s_icfg = IRQ_Save();
	if (!s_icfg) {                               // interrupts were off: nothing else may be left switched on
		for (unsigned i = 0; i < 32u; i++)
			IPCON(i) = 0;
		IPMASK = 0;
	}
	s_old_vector = VECTOR;
	VECTOR = (uint32_t)(uintptr_t)symbol_irq;
	T1_CON = 1u << 14;
	T1_CNT = 0;
	T1_PRD = 24000000u / 4u / 24000u - 1u;        // the timer counts PRD + 1 a period
	IPCON(IRQ_TIMER1 / 8u) = (IPCON(IRQ_TIMER1 / 8u) & ~(0xFu << 4u * IRQ_TIMER1)) | 0xFu << 4u * IRQ_TIMER1;  // on, priority 7
	T1_CON = 1u << 0 | 2u << 2 | 1u << 4;        // count the crystal, divided by 4
	IRQ_Restore(0x300u);
}

static void symbols_stop(void)
{
	const uint32_t was = IRQ_Save();
	IPCON(IRQ_TIMER1 / 8u) &= ~(0xFu << 4u * IRQ_TIMER1);
	T1_CON = 1u << 14;
	VECTOR = s_old_vector;
	if (s_icfg)
		IRQ_Restore(was);                    // as they were: left off if they were off
}

// ---------------------------------------------------------------- the sound: the microphone
static bool ptt_up(void) { return GPIO_CheckBit(PIN_PTT) && GPIO_CheckBit(PIN_PTT2); }

// the next 20 ms, as it arrives; with the PTT up, what is left and then quiet. Brought up to voice level by the
// loudest of the last half second or so (400 at least, so a silent room stays silent)
static void source(int16_t *pcm)
{
	int32_t peak = 0;

	while (G.min - G.mout < 160u && !G.stop) {
		SYSTEM_WatchdogClear();
		if (tx_ptt && ptt_up())
			G.stop = 1;
	}
	for (unsigned i = 0; i < 160u; i++) {
		int32_t v = 0;

		if (G.mout != G.min)
			v = G.w->mic[G.mout % MIC], G.mout++;
		pcm[i] = (int16_t)v;
		v = v < 0 ? -v : v;
		if (v > peak)
			peak = v;
	}
	if (peak > G.peak)
		G.peak = peak;
	G.env -= G.env >> 5;
	if (peak > G.env)
		G.env = peak;
	if (G.env < 400)
		G.env = 400;
	for (unsigned i = 0; i < 160u; i++) {
		const int32_t v = pcm[i] * 16000 / G.env;
		pcm[i] = (int16_t)(v > 32000 ? 32000 : v < -32000 ? -32000 : v);
	}
}

static void put(uint32_t len)                // out's bytes into the ring
{
	while (G.in - G.out + len > RING)
		SYSTEM_WatchdogClear();                   // the ring is full: the air sets the pace
	for (uint32_t i = 0; i < len; i++)
		G.w->ring[(G.in + i) % RING] = G.w->out[i];
	G.in += len;
}

static void make_frame(void)
{
	for (unsigned i = 0; i < BLOCKS; i++)
		source(G.w->pcm + 160u * i), SYSTEM_WatchdogClear();
	put(TXM_Frame(G.w->pcm, G.w->out));
}

// the internal input connected to the processor, and the sampler's interrupt running
static void listen_start(uint32_t *drv, uint32_t *ada)
{
	G.min = G.mout = G.d = 0;
	G.on = G.stop = 0;
	G.sum = G.rest = G.lost = G.peak = 0;
	G.env = 400;
	*drv = DAC_DRV_;
	*ada = ADA_CON3_;
	DAC_DRV_ = *drv & ~DAC_RX;
	PLL_CON1_ &= ~(1u << 18);
	WLA_CON25_ &= ~(1u << 19);
	WLA_CON4_ &= ~(1u << 6);
	ADA_CON3_ = (*ada & ~(0x7Fu << 24)) | (0x71u << 24);
	ADC_CON_ = 0x004Au | 15u << 8;
	ADC_CON_ |= 0x10u;
	ADC_CON_ |= 0x40u;
	symbols_start();
}

static void listen_stop(uint32_t drv, uint32_t ada)
{
	symbols_stop();
	DAC_DRV_ = (DAC_DRV_ & ~DAC_RX) | (drv & DAC_RX);
	ADA_CON3_ = (ADA_CON3_ & ~(0x7Fu << 24)) | (ada & (0x7Fu << 24));
}

// real time on the crystal's timer, whatever the CPU clock (the count is bounded: the emulator's timer stands still)
static void wait_us(uint32_t us)
{
	const uint32_t t0 = SYSTEM_Raw(), n = SYSTEM_TicksPerSec() / 1000u * us / 1000u;

	for (uint32_t i = 0; SYSTEM_Raw() - t0 < n && i < 200000u; i++)
		;
}

static const char *send(const Call_t *c)
{
	static const uint8_t g[4] = TXM_GAINS;
	static const uint8_t REG[5] = { 0x2B, 0x9B, 0x40, 0x47, 0x48 };
	uint16_t old[5];
	uint8_t power;
	const char *why;
	uint32_t t, drv, ada;

	G.in = G.out = G.k = G.under = 0;
	if (!FMRX_PcmStart())                        // opens the converter the mic's sound is found on
		return "FM ON";
	FMRX_PcmStop();

	APP_OwnSide();                                // dual watch moves the radio between the sides
	power = gVfo.power;
	why = RADIO_TxRefusal();
	gVfo.power = c->low ? POWER_LOW : POWER_HIGH;
	RADIO_Apply();
	if (why || !RADIO_StartTx()) {
		gVfo.power = power;
		RADIO_Apply();
		return why ? why : "NO TX";
	}
	for (unsigned i = 0; i < 5u; i++)
		old[i] = BK4819_ReadRegister(REG[i]);
	{
		BK4819_WriteRegister(0x2B, 0xC007);          // transmit filters off, more deviation
		BK4819_WriteRegister(0x9B, 0x21EB);
		BK4819_WriteRegister(0x40, 0x36D2);
		// the tone frozen: from here its gain is the frequency
		{
			uint32_t f = (uint32_t)BK4819_ReadRegister(0x39) << 16 | BK4819_ReadRegister(0x38);
			f -= TXM_MID;                               // the middle of the levels, in 10 Hz
			BK4819_WriteRegister(0x38, (uint16_t)f);
			BK4819_WriteRegister(0x39, (uint16_t)(f >> 16));
		}
		BK4819_WriteRegister(0x72, 0);
		BK4819_WriteRegister(0x70, 0);
		BK4819_WriteRegister(0x71, 0);
		BK4819_WriteRegister(0x30, 0);
		wait_us(1000);
		BK4819_WriteRegister(0x30, 0xC1FEu);
		wait_us(3000);
		{
			const uint32_t irq = IRQ_Save();
			BK4819_WriteRegister(0x71, 10324u);
			BK4819_WriteRegister(0x70, (uint16_t)(0x8000u | (uint32_t)g[1] << 8));
			BK4819_WriteRegister(0x30, 0xC3FAu);
			wait_us(1250);
			BK4819_WriteRegister(0x71, 0);
			IRQ_Restore(irq);
		}
		BK4819_WriteRegister(0x48, 0xB3BF);
		BK4819_WriteRegister(0x47, (uint16_t)((old[3] & ~0x0F00u) | 0x0400u));   // the output the mic is heard on
		BK4819_WriteRegister(0x30, 0xC3FEu);                                     // and its converter on
	}
	listen_start(&drv, &ada);
	TX_Show();

	t = SYSTEM_Ms();
	put(TXM_Start(G.w->out));
	make_frame();
	SYSTEM_DelayMs(AHEAD_MS);
	G.n = G.ticks = G.done = 0;
	G.on = 1;
	while (!G.stop && SYSTEM_Ms() - t < 60000u) {
		make_frame();
		if (tx_ptt && ptt_up())
			G.stop = 1;
	}
	put(TXM_End(G.w->out));
	while (G.in != G.out && SYSTEM_Ms() - t < 70000u)
		SYSTEM_WatchdogClear();
	listen_stop(drv, ada);

	BK4819_WriteRegister(0x70, 0);
	BK4819_WriteRegister(0x71, 0);
	for (unsigned i = 5u; i--;)
		BK4819_WriteRegister(REG[i], old[i]);
	RADIO_EndTx();
	gVfo.power = power;
	RADIO_Apply();
	return G.under ? "GAPS" : "SENT";
}


// The memory is taken for the send only: the receiver's is given up meanwhile.
const char *TX_Send(const Call_t *c)
{
	const unsigned own = (sizeof(Work_t) + 7u) & ~7u;
	uint8_t *mem = malloc(own + TXM_Size());
	const char *said;

	if (!mem)
		return "NO ROOM";
	G.w = (Work_t *)mem;
	TXM_Begin(mem + own, c);
	tx_ptt = true;
	said = send(c);
	free(mem);
	G.w = 0;
	return said;
}
#pragma clang attribute pop

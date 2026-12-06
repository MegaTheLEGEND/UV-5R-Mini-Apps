/* Open-UV5R-Mini: integer-time iambic A/B keyer. No I/O, allocation or unbounded catch-up loops.
 * The CW RADIO screen's (cw.c) section, from the owner's 1.0.15-p3 CW build; tests/keyer_host.py
 * exercises it on the PC. */
#include "keyer.h"

enum { IDLE = 0, MARK, GAP };

static uint8_t opposite(uint8_t element)
{
	return element == KEYER_DIT ? KEYER_DAH : KEYER_DIT;
}

static bool config_valid(uint8_t wpm, KeyerMode_t mode)
{
	return wpm >= KEYER_MIN_WPM && wpm <= KEYER_MAX_WPM &&
	       (mode == KEYER_MODE_A || mode == KEYER_MODE_B);
}

void KEYER_Init(Keyer_t *k, uint8_t wpm, KeyerMode_t mode)
{
	*k = (Keyer_t){0};
	k->wpm = wpm >= KEYER_MIN_WPM && wpm <= KEYER_MAX_WPM ? wpm : KEYER_DEFAULT_WPM;
	k->mode = mode == KEYER_MODE_B ? KEYER_MODE_B : KEYER_MODE_A;
	k->dot_ms = (uint16_t)(1200u / k->wpm);
}

void KEYER_Reset(Keyer_t *k)
{
	KEYER_Init(k, k->wpm, (KeyerMode_t)k->mode);
}

bool KEYER_SetConfig(Keyer_t *k, uint8_t wpm, KeyerMode_t mode)
{
	if (!config_valid(wpm, mode) || KEYER_Busy(k) || k->fault)
		return false;
	KEYER_Init(k, wpm, mode);
	return true;
}

void KEYER_Input(Keyer_t *k, uint8_t paddles)
{
	uint8_t was;

	if (k->fault)
		return;
	paddles &= KEYER_DIT | KEYER_DAH;
	was = k->paddles;
	if (k->phase == IDLE && !k->memory && paddles)
		k->first = paddles & KEYER_DIT ? KEYER_DIT : KEYER_DAH;
	k->memory |= (uint8_t)(paddles & (uint8_t)~was);
	k->paddles = paddles;
	if (k->phase != IDLE && paddles == (KEYER_DIT | KEYER_DAH))
		k->squeezed = true;
	if (k->phase != IDLE && k->squeezed && was && !paddles) {
		k->memory = k->mode == KEYER_MODE_B ? opposite(k->element) : 0;
		k->squeezed = false;
	}
}

static KeyerEvent_t start(Keyer_t *k)
{
	uint8_t want = (uint8_t)(k->paddles | k->memory), element;

	if (!want) {
		k->phase = IDLE;
		k->left_ms = 0;
		k->element = k->first = 0;
		k->squeezed = false;
		return KEYER_NONE;
	}
	if (want == (KEYER_DIT | KEYER_DAH))
		element = k->element ? opposite(k->element) : k->first ? k->first : KEYER_DIT;
	else
		element = want;
	k->memory &= (uint8_t)~element;
	k->first = 0;
	k->element = element;
	k->phase = MARK;
	k->left_ms = (uint16_t)(k->dot_ms * (element == KEYER_DAH ? 3u : 1u));
	k->squeezed = k->paddles == (KEYER_DIT | KEYER_DAH);
	return KEYER_ON;
}

KeyerEvent_t KEYER_Tick(Keyer_t *k, uint16_t elapsed_ms)
{
	if (k->fault)
		return KEYER_NONE;
	if (k->phase == IDLE)
		return start(k);                   /* idle time cannot shorten a newly started element */
	if (elapsed_ms < k->left_ms) {
		k->left_ms = (uint16_t)(k->left_ms - elapsed_ms);
		return KEYER_NONE;
	}
	if (k->phase == GAP && !(k->paddles | k->memory))
		return start(k);                   /* no next tone edge to miss */
	if ((uint16_t)(elapsed_ms - k->left_ms) >= k->dot_ms) {
		KeyerEvent_t e = (KeyerEvent_t)(KEYER_OVERRUN | (k->phase == MARK ? KEYER_OFF : 0));
		KEYER_Reset(k);
		k->fault = true;
		return e;
	}
	if (k->phase == MARK) {
		k->phase = GAP;
		k->left_ms = k->dot_ms;
		return KEYER_OFF;
	}
	return start(k);
}

bool KEYER_Tone(const Keyer_t *k) { return !k->fault && k->phase == MARK; }
bool KEYER_Busy(const Keyer_t *k) { return !k->fault && (k->phase != IDLE || k->paddles || k->memory); }
bool KEYER_Faulted(const Keyer_t *k) { return k->fault; }
uint16_t KEYER_RemainingMs(const Keyer_t *k) { return k->fault || k->phase == IDLE ? 0 : k->left_ms; }

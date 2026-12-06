/* Open-UV5R-Mini: a two-paddle electronic keyer, independent of the radio and its UI.
 * Written for the PTT-paddle prototype; tests/keyer_host.py exercises it on the PC.
 *
 * Input is an already debounced pair of contacts. Call Input before Tick; Tick(0) starts an idle
 * keyer immediately. Elapsed time belongs to the previously returned state. Service at or before
 * RemainingMs where possible: an edge delivered late takes effect now, and the following phase
 * still gets its full duration. No elements or gaps are shortened to catch up.
 *
 * If service misses an edge by a whole dot or more, Tick stops and latches OVERRUN. It never
 * replays missed edges. The owner must turn the tone off and require both paddles released before
 * Reset/re-arming. Reset itself has no hardware effects. A tighter lateness limit belongs to the
 * owner, which knows its timer resolution and the time taken by the radio driver.
 */
#ifndef MORSE_KEYER_H
#define MORSE_KEYER_H

#include <stdbool.h>
#include <stdint.h>

#define KEYER_MIN_WPM 5u
#define KEYER_MAX_WPM 40u
#define KEYER_DEFAULT_WPM 15u

enum { KEYER_DIT = 1u, KEYER_DAH = 2u };
typedef enum { KEYER_MODE_A = 0, KEYER_MODE_B } KeyerMode_t;
typedef enum {
	KEYER_NONE = 0,
	KEYER_ON = 1u,
	KEYER_OFF = 2u,
	KEYER_OVERRUN = 4u
} KeyerEvent_t;

typedef struct {
	uint16_t dot_ms, left_ms;
	uint8_t wpm, mode, phase, element;
	uint8_t paddles, memory, first;
	bool squeezed, fault;
} Keyer_t;

/* Out-of-range Init settings select 15 WPM and mode A respectively. The dot is floor(1200/WPM)
 * milliseconds, matching the existing Morse sender. A dah is three dots, an element gap one dot.
 * Both pressed from idle starts with a dit; otherwise the contact pressed first starts the run. */
void KEYER_Init(Keyer_t *k, uint8_t wpm, KeyerMode_t mode);
void KEYER_Reset(Keyer_t *k);            /* keeps speed/mode, drops all input and pending elements */
bool KEYER_SetConfig(Keyer_t *k, uint8_t wpm, KeyerMode_t mode); /* idle, released, valid only */

/* A tap of the other paddle is remembered. Once both contacts have been down in the current
 * element/gap, releasing both drops squeeze memory in mode A; mode B queues one opposite element.
 * Holding one paddle repeats that element. Holding both alternates dit/dah. Bits beyond 0..1
 * are ignored. Input cannot restart a keyer whose overrun is latched. */
void KEYER_Input(Keyer_t *k, uint8_t paddles);
KeyerEvent_t KEYER_Tick(Keyer_t *k, uint16_t elapsed_ms);

bool KEYER_Tone(const Keyer_t *k);
bool KEYER_Busy(const Keyer_t *k);        /* includes the final one-dot gap and a pending input */
bool KEYER_Faulted(const Keyer_t *k);
uint16_t KEYER_RemainingMs(const Keyer_t *k); /* 0 when idle/faulted; pending input starts on Tick(0) */

#endif

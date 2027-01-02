// P25 Phase 1 voice framing (TIA-102.BAAA, as p25.rs (MIT) and mbelib (ISC) write it). SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdint.h>
#define UNIT_BYTES 216u                  // a voice unit: 180 ms of air, four symbols a byte, the first lowest
#define UNIT_BITS 1568u
void p25_unit(uint32_t n, uint16_t u[9][8], uint8_t *work, uint8_t *out);   // work: UNIT_BITS bytes
unsigned p25_end(uint8_t *out);
// the call: its NAC and link control (9 bytes); the parity words are made here
void p25_call(uint16_t nac, const uint8_t lc[9]);          // the terminator -> bytes
void gen_pump(void);
void voice_bits(const uint16_t *u, uint8_t *out);   // eight code words -> the 144 bits of a voice frame, one a byte

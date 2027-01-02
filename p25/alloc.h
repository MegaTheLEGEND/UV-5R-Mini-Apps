// How many bits each of b3..b(L+1) has in an IMBE frame, for L = 9..56 harmonics. Table from OP25's imbe_vocoder
// (tbls.cc, GPL-3.0-or-later); the decoder's bit order and bit counts follow from it.
#ifndef ALLOC_H
#define ALLOC_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
extern const uint16_t bit_allocation_tbl[];
void alloc_of(int L, uint8_t al[56]);        // al[i]: the bits of b(3+i), i < L - 1
#ifdef __cplusplus
}
#endif
#endif

// P25 RADIO: what a transmission says, and the sender
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "frame.h"
typedef struct { uint16_t nac; uint32_t src, dst; bool priv, emerg, low; } TxCall_t;
const char *TX_Send(const TxCall_t *c);
void TX_Show(void);

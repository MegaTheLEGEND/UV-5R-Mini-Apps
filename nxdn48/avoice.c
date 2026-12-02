// NXDN voice to sound. A frame's 36 dibits go into mbelib's four code words by the layout DSD uses (ISC); mbelib (ISC:
// MBELIB-COPYRIGHT) corrects the errors and makes the sound. AMBE+2 is DVSI's; its readme notes their patents.
#include "avoice.h"
#include "mbe_sys.h"
#include "mbelib.h"

typedef struct {
	mbe_parms cur, prev, enh;
} AVoice_t;
_Static_assert(sizeof(AVoice_t) <= AVOICE_ROOM, "AVOICE_ROOM too small");

static AVoice_t *s_v;

static const uint8_t W[36] = { 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 2, 0, 2, 0, 2, 0, 2, 0, 2, 0, 2, 0, 2 };
static const uint8_t X[36] = { 23, 10, 22, 9, 21, 8, 20, 7, 19, 6, 18, 5, 17, 4, 16, 3, 15, 2, 14, 1, 13, 0, 12, 10, 11, 9, 10, 8, 9, 7, 8, 6, 7, 5, 6, 4 };
static const uint8_t Y[36] = { 0, 2, 0, 2, 0, 2, 0, 2, 0, 3, 0, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3, 1, 3 };
static const uint8_t Z[36] = { 5, 3, 4, 2, 3, 1, 2, 0, 1, 13, 0, 12, 22, 11, 21, 10, 20, 9, 19, 8, 18, 7, 17, 6, 16, 5, 15, 4, 14, 3, 13, 2, 12, 1, 11, 0 };

void AVOICE_Reset(void *room)
{
	s_v = room;
	if (s_v)
		mbe_initMbeParms(&s_v->cur, &s_v->prev, &s_v->enh);
}

static int bit(const uint8_t *b, unsigned i) { return b[i >> 3] >> (7u - (i & 7u)) & 1; }

int AVOICE_Frame(const uint8_t bits[9], int16_t out[160])
{
	char fr[4][24], d[49], es[64];
	int e1 = 0, e2 = 0;

	if (!s_v)
		return -1;
	for (unsigned i = 0; i < 4u; i++)
		for (unsigned j = 0; j < 24u; j++)
			fr[i][j] = 0;
	for (unsigned i = 0; i < 36u; i++) {
		fr[W[i]][X[i]] = (char)bit(bits, 2u * i);
		fr[Y[i]][Z[i]] = (char)bit(bits, 2u * i + 1u);
	}
	mbe_processAmbe3600x2450Frame(out, &e1, &e2, es, fr, d, &s_v->cur, &s_v->prev, &s_v->enh, 1);
	return e1;
}

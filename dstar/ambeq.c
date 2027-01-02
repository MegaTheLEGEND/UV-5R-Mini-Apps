#define DSTAR 1
// An AMBE voice encoder for the radio: the IMBE encoder (imbe.cpp) measures the voice (pitch, voiced or not, how loud
// each harmonic), and the values the AMBE decoder (mbelib) would read back closest to that are picked from its own
// tables. The decoder then runs on the choice, so both ends follow the same history. The same as the web page's
// encoder (dv/enc/ambe/ambe.c), 2450 only. SPDX-License-Identifier: GPL-3.0-or-later
#ifdef __clang__
#pragma clang attribute push (__attribute__((target("arch=r3"))), apply_to = function)
#endif
#include "mbe_sys.h"
#include "mbelib.h"
#include "ambeq.h"
#pragma clang attribute push (__attribute__((minsize)), apply_to = function)

// (the vectors are held as 1/4096ths: make.py)
#ifdef DSTAR
extern const float AmbePlusDg[64];
extern const unsigned char AmbePlusLtable[126], AmbePlusVuv[16][8], AmbePlusLmprbl[57][4];
extern const short AmbePlusPRBA24[512][3], AmbePlusPRBA58[128][4], AmbePlusHOCb5[16][4], AmbePlusHOCb6[16][4], AmbePlusHOCb7[16][4], AmbePlusHOCb8[16][4];
#else
extern const float AmbeW0table[120], AmbeDg[32];
extern const unsigned char AmbeLtable[120], AmbeVuv[32][8], AmbeLmprbl[57][4];
extern const short AmbePRBA24[512][3], AmbePRBA58[128][4], AmbeHOCb5[32][4], AmbeHOCb6[16][4], AmbeHOCb7[16][4], AmbeHOCb8[8][4];
#endif
#ifdef DSTAR                                             // AMBE 2400 (D-STAR)
#define V(n) AmbePlus##n
#define W0(b) exp2f(-4.311767578125f - 2.1336e-2f * ((float)(b) + 0.5f))     // cycles a sample, as the decoder has it
static const signed char B[9][10] = { { 0, 1, 2, 3, 4, 5, 48, -1 }, { 38, 39, 40, 41, -1 }, { 6, 7, 8, 9, 42, 43, -1 },
	{ 10, 11, 12, 13, 14, 15, 16, 44, 45, -1 }, { 17, 18, 19, 20, 21, 46, 47, -1 }, { 22, 23, 25, 26, -1 }, { 27, 28, 29, 30, -1 },
	{ 31, 32, 33, 34, -1 }, { 35, 36, 37, -2, -1 } };                        // -2: a bit not sent, always 0
#define NB0 126
#define VUVN 16
#define DGN 64
#define DECODE mbe_decodeAmbe2400Parms
#else
#define V(n) Ambe##n
#define W0(b) AmbeW0table[b]
#define NB0 120
#define VUVN 32
#define DGN 32
#define DECODE mbe_decodeAmbe2450Parms
static const signed char B[9][10] = { { 0, 1, 2, 3, 37, 38, 39, -1 }, { 4, 5, 6, 7, 35, -1 }, { 8, 9, 10, 11, 36, -1 },
	{ 12, 13, 14, 15, 16, 17, 18, 19, 40, -1 }, { 20, 21, 22, 23, 41, 42, 43, -1 }, { 24, 25, 26, 27, 44, -1 }, { 28, 29, 30, 45, -1 },
	{ 31, 32, 33, 46, -1 }, { 34, 47, 48, -1 } };
#endif

unsigned imbe_size(void);
void imbe_start(void *mem);
// imbe.cpp: 160 samples -> the period (in 1/256 samples), the harmonics, whether each is voiced, and its strength (x 4)
int imbe_analyse(void *mem, int16_t *pcm, int *voiced, float *ml);

typedef struct {
	struct { float w0; int L, Vl[57]; float Ml[57]; } iprev;        // what the analyser measured
	mbe_parms acur, aprev, aother;                                  // the decoder's history, as the receiver will have it
} Enc_t;
static Enc_t *s;
static void *s_voc;

unsigned AMBEQ_Size(void) { return ((sizeof(Enc_t) + 7u) & ~7u) + imbe_size(); }

void AMBEQ_Init(void *mem)
{
	s = mem;
	s_voc = (char *)mem + ((sizeof(Enc_t) + 7u) & ~7u);
	imbe_start(s_voc);
	mbe_initMbeParms(&s->acur, &s->aprev, &s->aother);
}

static void put(char *d, int which, int v)
{
	int n = 0;
	while (B[which][n] != -1)
		n++;
	for (int i = 0; i < n; i++)
		if (B[which][i] >= 0)
			d[(int)B[which][i]] = (char)(v >> (n - 1 - i) & 1);
}

static int nearest(const short *tab, int lines, int width, int from, const float *want, int dims, int step)
{
	int best = 0;
	float be = 1e30f;
	for (int i = 0; i < lines; i += step) {
		float e = 0;
		for (int k = 0; k < dims; k++) {
			float d = (float)tab[i * width + from + k] * (1.0f / 4096.0f) - want[k];
			e += d * d;
		}
		if (e < be)
			be = e, best = i;
	}
	return best;
}

static int decode(char *d)
{
	float p[25];
	for (int i = 0; i < 25; i++)
		p[i] = d[24 + i] ? 1.0f : 0.0f;
	return DECODE(d, p, &s->acur, &s->aprev);
}

void AMBEQ_Frame(int16_t pcm[160], char d[49])
{
	float want[57], level = 0;

	const int period = imbe_analyse(s_voc, pcm, s->iprev.Vl, s->iprev.Ml);
	s->iprev.w0 = 6.28318531f * 256.0f / (float)period;
	s->iprev.L = s->iprev.Vl[0];
	s->iprev.Vl[0] = 0;
	for (int i = 0; i < 49; i++)
		d[i] = 0;

	// the pitch
	float f = s->iprev.w0 / 6.28318531f;
#ifdef DSTAR
	// the pitches are evenly spaced in the logarithm: the nearest one is worked out, not searched for
	int b0 = (int)((-4.311767578125f - log2f(f)) / 2.1336e-2f);
	b0 = b0 < 0 ? 0 : b0 >= NB0 ? NB0 - 1 : b0;
#else
	int b0 = 0;                                          // the table falls: nearest in the logarithm is between two means
	while (b0 < NB0 - 1 && W0(b0) * W0(b0 + 1) > f * f)
		b0++;
#endif
	f = W0(b0);
	int L = (int)V(Ltable)[b0], IL = s->iprev.L;
	// what each of AMBE's harmonics should be: read off the measured ones at the same frequency
	float voiced[57], unvc = 0.2046f / sqrtf(f * 6.28318531f), target[57], mean = 0;
	for (int l = 1; l <= L; l++) {
		float x = (float)l * f * 6.28318531f / s->iprev.w0;
		int a = (int)x;
		float u = x - (float)a;
		if (a < 1)
			a = 1, u = 0;
		if (a >= IL)
			a = IL, u = 0;
		float m = s->iprev.Ml[a] * (1 - u) + (u > 0 ? s->iprev.Ml[a + 1] * u : 0);
		voiced[l] = (float)s->iprev.Vl[u > 0.5f ? a + 1 : a];
		want[l] = m < 1e-3f ? 1e-3f : m;
		level += want[l] * want[l];
	}
	// voiced or not: the pattern that agrees with the most of the sound's strength
	int b1 = 0;
	float be = 1e30f;
	for (int i = 0; i < VUVN; i++) {
		float e = 0;
		for (int l = 1; l <= L; l++) {
			int j = (int)((float)l * 16.0f * f);
			if (j > 7)
				j = 7;
			if ((float)V(Vuv)[i][j] != voiced[l])
				e += want[l] * want[l];
		}
		if (e < be)
			be = e, b1 = i;
	}
	for (int l = 1; l <= L; l++) {
		int j = (int)((float)l * 16.0f * f);
		target[l] = log2f(V(Vuv)[b1][j > 7 ? 7 : j] ? want[l] : want[l] / unvc);
		mean += target[l];
	}
	mean /= (float)L;
	// how loud
	float dg = mean + 0.5f * log2f((float)L) - 0.5f * s->aprev.gamma;
	int b2 = 0;
	for (int i = 1; i < DGN; i++)
		if (fabsf(V(Dg)[i] - dg) < fabsf(V(Dg)[b2] - dg))
			b2 = i;
	// the shape: what is left after the decoder's own guess from the frame before
	float Tl[57], pred[57], pm = 0;
	for (int l = L > s->aprev.L ? s->aprev.L + 1 : 57; l <= L; l++)
		s->aprev.log2Ml[l] = s->aprev.log2Ml[s->aprev.L];
	s->aprev.log2Ml[0] = s->aprev.log2Ml[1];
	for (int l = 1; l <= L; l++) {
		float x = (float)s->aprev.L / (float)L * (float)l;
		int a = (int)x;
		float u = x - (float)a;
		pred[l] = 0.65f * ((1 - u) * s->aprev.log2Ml[a] + (u > 0 ? u * s->aprev.log2Ml[a + 1] : 0));
		pm += pred[l];
	}
	pm /= (float)L;
	for (int l = 1; l <= L; l++)
		Tl[l] = (target[l] - mean) - (pred[l] - pm);
	float C[5][18], R[9], G[9];
	int J[5], at = 1;
	for (int i = 1; i <= 4; i++) {
		J[i] = V(Lmprbl)[L][i - 1];
		for (int k = 1; k <= J[i] && k <= 17; k++) {
			float s = 0;
			for (int j = 1; j <= J[i]; j++)
				s += Tl[at + j - 1] * cosf(3.14159265f * (float)(k - 1) * ((float)j - 0.5f) / (float)J[i]);
			C[i][k] = s / (float)J[i];
		}
		at += J[i];
	}
	for (int i = 1; i <= 4; i++) {
		R[2 * i - 1] = C[i][1] + C[i][2] * 1.41421356f;
		R[2 * i] = C[i][1] - C[i][2] * 1.41421356f;
	}
	for (int m = 1; m <= 8; m++) {
		float s = 0;
		for (int i = 1; i <= 8; i++)
			s += R[i] * cosf(3.14159265f * (float)(m - 1) * ((float)i - 0.5f) / 8.0f);
		G[m] = s / 8.0f;
	}
	put(d, 0, b0);
	put(d, 1, b1);
	put(d, 2, b2);
	put(d, 3, nearest(&V(PRBA24)[0][0], 512, 3, 0, G + 2, 3, 1));
	put(d, 4, nearest(&V(PRBA58)[0][0], 128, 4, 0, G + 5, 4, 1));
	static const short *const HOC[4] = { &V(HOCb5)[0][0], &V(HOCb6)[0][0], &V(HOCb7)[0][0], &V(HOCb8)[0][0] };
#ifdef DSTAR
	static const int LINES[4] = { 16, 16, 16, 16 }, STEP[4] = { 1, 1, 1, 2 };
#else
	static const int LINES[4] = { 32, 16, 16, 8 }, STEP[4] = { 1, 1, 1, 1 };
#endif
	for (int i = 0; i < 4; i++) {
		float w[4];
		int n = J[i + 1] - 2 > 4 ? 4 : J[i + 1] - 2;
		for (int k = 0; k < n; k++)
			w[k] = C[i + 1][k + 3];
		int pick = n > 0 ? nearest(HOC[i], LINES[i], 4, 0, w, n, STEP[i]) : 0;
#ifdef DSTAR
		put(d, 5 + i, i == 3 ? pick >> 1 << 1 : pick);
#else
		put(d, 5 + i, pick);
#endif
	}
	if (level < 40.0f) {                                 // nothing there: the quietest
		put(d, 2, 0);
	}
	if (!decode(d))
		mbe_moveMbeParms(&s->acur, &s->aprev);
}
#ifdef __clang__
#pragma clang attribute pop
#endif
#pragma clang attribute pop

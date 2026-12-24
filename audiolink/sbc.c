#ifdef __clang__
#pragma clang attribute push (__attribute__((target("arch=r3"))), apply_to = function)   /* the chip's float unit: soft float is 3 times too slow for real time */
#endif
#include "sbc.h"
#include "sbc_tables.h"

static const int8_t OFFSET8[4][8] = {
	{ -2, 0, 0, 0, 0, 0, 0, 1 }, { -3, 0, 0, 0, 0, 0, 1, 2 }, { -4, 0, 0, 0, 0, 0, 1, 2 }, { -4, 0, 0, 0, 0, 0, 1, 2 },
};

void SBC_Init(SbcEnc_t *e, uint8_t freq, uint8_t bitpool)
{
	for (int i = 0; i < 160; i++)
		e->x[i] = 0.0f;
	e->pos = 0;
	e->freq = freq & 3u;
	e->bitpool = bitpool;
	e->ch = 1;
}

void SBC_SetStereo(SbcEnc_t *e, bool on) { e->ch = on ? 2u : 1u; e->joint = 0; }
/* joint stereo, the same sound on both channels: their difference is nothing and takes no bits, so the sound gets them all */
void SBC_SetJoint(SbcEnc_t *e, bool on) { e->joint = on && e->ch == 2u; }

int SBC_FrameSize(const SbcEnc_t *e) { return 4 + (e->joint ? 1 : 0) + 4 * e->ch + (16 * e->bitpool + 7) / 8; }

static uint8_t crc8(const uint8_t *d, unsigned n)
{
	uint8_t crc = 0x0F;

	for (unsigned i = 0; i < n; i++)
		for (int b = 7; b >= 0; b--) {
			uint8_t top = crc >> 7;

			crc = (uint8_t)(crc << 1);
			if (top ^ ((d[i] >> b) & 1u))
				crc ^= 0x1D;
		}
	return crc;
}

int SBC_Encode(SbcEnc_t *e, const int16_t *pcm, uint8_t *out)
{
	float (*sb)[8] = e->sb;
	uint8_t sf[8];
	int8_t bitneed[2][8];
	uint8_t bits[2][8];
	int n = 0, bitpool = e->bitpool, ch = e->ch;

	for (int b = 0; b < 16; b++) {
		float y[16], t[8];
		const float *x;

		/* the last 80 samples, newest first, held twice over so that they are never moved */
		e->pos = (uint8_t)(e->pos ? e->pos - 8u : 72u);
		for (int j = 0; j < 8; j++)
			e->x[e->pos + 7 - j] = e->x[e->pos + 87 - j] = (float)pcm[8 * b + j];
		x = e->x + e->pos;
		for (int i = 0; i < 16; i++)
			y[i] = SBC_W[i] * x[i] + SBC_W[i + 16] * x[i + 16] + SBC_W[i + 32] * x[i + 32] +
			       SBC_W[i + 48] * x[i + 48] + SBC_W[i + 64] * x[i + 64];
		/* the matrix is cos((k + 1/2)(i - 3) pi / 8) in this order of y: symmetric about i = 3, odd about i = 11, zero there.
		 * Folding y first halves the multiplications. */
		t[0] = y[3];
		t[1] = y[4] + y[2];
		t[2] = y[5] + y[1];
		t[3] = y[6] + y[0];
		t[4] = y[7] - y[15];
		t[5] = y[8] - y[14];
		t[6] = y[9] - y[13];
		t[7] = y[10] - y[12];
		for (int k = 0; k < 8; k++) {
			const float *c = SBC_COS[k] + 3;

			sb[b][k] = c[0] * t[0] + c[1] * t[1] + c[2] * t[2] + c[3] * t[3] + c[4] * t[4] + c[5] * t[5] + c[6] * t[6] + c[7] * t[7];
		}
	}
	for (int s = 0; s < 8; s++) {
		float mx = 0.0f;
		int c = 0;

		for (int b = 0; b < 16; b++) {
			float v = sb[b][s] < 0.0f ? -sb[b][s] : sb[b][s];

			if (v > mx)
				mx = v;
		}
		while (c < 15 && (float)(2u << c) <= mx)
			c++;
		sf[s] = (uint8_t)c;
		if (c == 0)
			bitneed[0][s] = -5;
		else {
			int l = c - OFFSET8[e->freq][s];

			bitneed[0][s] = (int8_t)(l > 0 ? l / 2 : l);
		}
		bitneed[1][s] = bitneed[0][s];        /* two channels: the same sound on both */
		if (e->joint && s < 7)                /* joined: the second is the difference, silence */
			bitneed[1][s] = -5;
	}
	{
		int max = bitneed[0][0], bitcount = 0, slicecount = 0, bitslice;

		for (int s = 1; s < 8; s++)
			if (bitneed[0][s] > max)
				max = bitneed[0][s];
		bitslice = max + 1;
		do {
			bitslice--;
			bitcount += slicecount;
			slicecount = 0;
			for (int c = 0; c < ch; c++)
				for (int s = 0; s < 8; s++) {
					if (bitneed[c][s] > bitslice + 1 && bitneed[c][s] < bitslice + 16)
						slicecount++;
					else if (bitneed[c][s] == bitslice + 1)
						slicecount += 2;
				}
		} while (bitcount + slicecount < bitpool);
		if (bitcount + slicecount == bitpool) {
			bitcount += slicecount;
			bitslice--;
		}
		for (int c = 0; c < ch; c++)
			for (int s = 0; s < 8; s++) {
				int v = bitneed[c][s] < bitslice + 2 ? 0 : bitneed[c][s] - bitslice;

				bits[c][s] = (uint8_t)(v > 16 ? 16 : v);
			}
		for (int c = 0, s = 0; bitcount < bitpool && s < 8; ) {   /* channel by channel inside a subband */
			if (bits[c][s] >= 2 && bits[c][s] < 16) {
				bits[c][s]++;
				bitcount++;
			} else if (bitneed[c][s] == bitslice + 1 && bitpool > bitcount + 1) {
				bits[c][s] = 2;
				bitcount += 2;
			}
			if (++c == ch) {
				c = 0;
				s++;
			}
		}
		for (int c = 0, s = 0; bitcount < bitpool && s < 8; ) {
			if (bits[c][s] < 16) {
				bits[c][s]++;
				bitcount++;
			}
			if (++c == ch) {
				c = 0;
				s++;
			}
		}
	}
	out[0] = 0x9C;
	out[1] = (uint8_t)(e->freq << 6 | 3u << 4 | (e->joint ? 3u : ch == 2 ? 2u : 0u) << 2 | 0u << 1 | 1u);   /* 16 blocks, the channel mode, loudness, 8 subbands */
	out[2] = (uint8_t)bitpool;
	{
		unsigned nsf = 4u * (unsigned)ch, at = 4;
		uint8_t tmp[2 + 1 + 8];

		if (e->joint)
			out[at++] = 0xFE;                 /* subbands 0 to 6 joined; the last one never is */
		for (unsigned i = 0; i < nsf; i++) {
			unsigned a = (2u * i) & 15u, b = (2u * i + 1u) & 15u;   /* channel a / 8, subband a & 7 */
			uint8_t x = e->joint && a >= 8u && a < 15u ? 0 : sf[a & 7u];
			uint8_t y = e->joint && b >= 8u && b < 15u ? 0 : sf[b & 7u];

			out[at + i] = (uint8_t)(x << 4 | y);
		}
		tmp[0] = out[1]; tmp[1] = out[2];
		for (unsigned i = 4; i < at + nsf; i++)
			tmp[i - 2] = out[i];
		out[3] = crc8(tmp, at + nsf - 2u);    /* the checksum goes over bytes 1 and 2, the join byte and the scale factors */
	}
	{
		unsigned head = 4u + (e->joint ? 1u : 0u) + 4u * (unsigned)ch;
		unsigned pos = 8u * head;             /* bit position of the first sample: after the header and the scale factors */
		int size = SBC_FrameSize(e);

		for (int i = (int)head; i < size; i++)
			out[i] = 0;
		for (int b = 0; b < 16; b++)
			for (int c = 0; c < ch; c++)
				for (int s = 0; s < 8; s++) {
					int nb = bits[c][s];
					int lv, q;
					float scale;

					if (!nb)
						continue;
					lv = (1 << nb) - 1;
					if (e->joint && c == 1 && s < 7)
						q = lv >> 1;          /* the difference: silence */
					else {
						scale = (float)(2u << sf[s]);
						q = (int)((sb[b][s] / scale + 1.0f) * (float)lv * 0.5f);
					}
					if (q < 0)
						q = 0;
					if (q > lv)
						q = lv;
					for (int k = nb - 1; k >= 0; k--, pos++)
						if ((q >> k) & 1)
							out[pos >> 3] |= (uint8_t)(0x80u >> (pos & 7u));
				}
		n = size;
	}
	return n;
}
#ifdef __clang__
#pragma clang attribute pop
#endif

// Codec 2 (David Rowe, VK5DGR), the encoder for 3200 bit/s, made small for the radio: 160 samples of sound at 8 000 a
// second -> 8 bytes. Changed from codec2.c, sine.c, nlp.c, quantise.c, lpc.c and lsp.c of https://github.com/drowe67/codec2,
// December 2026: one Fourier transform of its own, the pitch's spectrum summed only where it is searched, the tables
// computed. License: GNU Lesser General Public License 2.1 (CODEC2-LICENSE).
#ifdef __clang__
#pragma clang attribute push (__attribute__((target("arch=r3"))), apply_to = function)
#endif
#include "c2enc.h"
#include "c2math.h"

#define PIF    3.14159265f
#define M_P    320                       // the analysis window: 40 ms
#define N      80                        // samples a half frame
#define NW     279
#define NFFT   512

typedef struct {
	float sn[M_P], w[M_P], sq[M_P];      // the sound, its window, the sound squared (for the pitch)
	float nlpw[M_P / 5], fir[48];
	float mx, my, f0;                    // the pitch filter's memory, and the last pitch
	float tw[16];                        // the window's spectrum near 0
	float cs[NFFT];                      // a whole turn of cosine
	float re[NFFT], im[NFFT];
	float A[81];
} Enc_t;

unsigned C2E_Size(void) { return sizeof(Enc_t); }
static Enc_t *s;

static float cosi(unsigned i) { return s->cs[i & (NFFT - 1)]; }

void C2E_Init(void *mem)
{
	float m = 0;

	s = mem;
	for (unsigned i = 0; i < sizeof(Enc_t) / 4u; i++)
		((float *)mem)[i] = 0;
	for (unsigned i = 0; i < NFFT; i++)
		s->cs[i] = cosf((float)i * (2.0f * PIF / NFFT));
	for (int i = M_P / 2 - NW / 2, j = 0; i < M_P / 2 + NW / 2; i++, j++) {
		s->w[i] = 0.5f - 0.5f * cosf(2.0f * PIF * (float)j / (NW - 1));
		m += s->w[i] * s->w[i];
	}
	m = 1.0f / sqrtf(m * NFFT);
	for (int i = 0; i < M_P; i++) {
		s->w[i] *= m;
		s->sn[i] = 1.0f;
	}
	for (int k = 0; k < 16; k++)
		for (int i = M_P / 2 - NW / 2; i < M_P / 2 + NW / 2; i++)
			s->tw[k] += s->w[i] * cosi((unsigned)(k * (i - M_P / 2)));
	for (int i = 0; i < M_P / 5; i++)
		s->nlpw[i] = 0.5f - 0.5f * cosf(2.0f * PIF * (float)i / (M_P / 5 - 1));
	s->f0 = 50.0f;
}

static void fft(float *re, float *im)
{
	for (unsigned i = 1, j = 0; i < NFFT; i++) {
		unsigned bit = NFFT >> 1;
		for (; j & bit; bit >>= 1)
			j ^= bit;
		j |= bit;
		if (i < j) {
			float t = re[i]; re[i] = re[j]; re[j] = t;
			t = im[i]; im[i] = im[j]; im[j] = t;
		}
	}
	for (unsigned len = 2; len <= NFFT; len <<= 1) {
		const unsigned step = NFFT / len;
		for (unsigned k = 0; k < len / 2u; k++) {
			const float wr = cosi(k * step), wi = cosi(k * step + NFFT / 4);     // e^(-2 pi i k / len)
			for (unsigned i = k; i < NFFT; i += len) {
				const unsigned j = i + len / 2u;
				const float tr = re[j] * wr - im[j] * wi, ti = re[j] * wi + im[j] * wr;
				re[j] = re[i] - tr;
				im[j] = im[i] - ti;
				re[i] += tr;
				im[i] += ti;
			}
		}
	}
}

static const float NLP_FIR[24] = {
	-1.0818124e-03f, -1.1008344e-03f, -9.2768838e-04f, -4.2289438e-04f, 5.5034190e-04f, 2.0029849e-03f, 3.7058509e-03f,
	5.1449415e-03f, 5.5924666e-03f, 4.3036754e-03f, 8.0284511e-04f, -4.8204610e-03f, -1.1705810e-02f, -1.8199275e-02f,
	-2.2065282e-02f, -2.0920610e-02f, -1.2808831e-02f, 3.2204775e-03f, 2.6683811e-02f, 5.5520624e-02f, 8.6305944e-02f,
	1.1480192e-01f, 1.3674206e-01f, 1.4867556e-01f };

#define BIN0 15
#define BIN1 129
// the pitch, in Hz: the spectrum of the squared sound has its first peak there (nlp.c)
static float pitch(void)
{
	float P[BIN1 - BIN0 + 1], dec[M_P / 5], gmax = 0;
	int gbin = 16;

	for (int i = M_P - N; i < M_P; i++) {
		const float x = s->sn[i] * s->sn[i], notch = x - s->mx + 0.95f * s->my;
		float y = 0;

		s->mx = x;
		s->my = notch;
		for (int j = 0; j < 47; j++)
			s->fir[j] = s->fir[j + 1];
		s->fir[47] = notch + 1.0f;
		for (int j = 0; j < 24; j++)
			y += (s->fir[j] + s->fir[47 - j]) * NLP_FIR[j];
		s->sq[i] = y;
	}
	for (int i = 0; i < M_P / 5; i++)
		dec[i] = s->sq[i * 5] * s->nlpw[i];
	for (unsigned b = BIN0; b <= BIN1; b++) {
		float re = 0, im = 0;
		for (unsigned i = 0, a = 0; i < M_P / 5; i++, a += b) {
			re += dec[i] * cosi(a);
			im += dec[i] * cosi(a + NFFT / 4);
		}
		P[b - BIN0] = re * re + im * im;
	}
	for (int b = 16; b <= 128; b++)
		if (P[b - BIN0] > gmax)
			gmax = P[b - BIN0], gbin = b;

	// a lower pitch whose peak is strong enough wins
	int best = gbin;
	const int prev = (int)(s->f0 * (NFFT * 5) / 8000.0f);
	for (int mult = 2; gbin / mult >= 16; mult++) {
		int b = gbin / mult, lo = (int)(0.8f * (float)b), hi = (int)(1.2f * (float)b), at;
		float max = 0, thr;

		if (lo < 16)
			lo = 16;
		thr = prev > lo && prev < hi ? 0.15f * gmax : 0.3f * gmax;
		at = lo;
		for (b = lo; b <= hi; b++)
			if (P[b - BIN0] > max)
				max = P[b - BIN0], at = b;
		if (max > thr && max > P[at - 1 - BIN0] && max > P[at + 1 - BIN0])
			best = at;
	}
	for (int i = 0; i < M_P - N; i++)
		s->sq[i] = s->sq[i + N];
	s->f0 = (float)best * 8000.0f / (NFFT * 5);
	return s->f0;
}

static float power(int b) { return s->re[b] * s->re[b] + s->im[b] * s->im[b]; }

// the harmonics' sum over the spectrum, for pitch periods near the one found
static float refine(float wo, int L, float span, float step)
{
	const float p0 = 2.0f * PIF / wo, pmax = p0 + span;
	float best = wo, em = 0;

	for (float p = p0 - span; p <= pmax; p += step) {
		const float w = 2.0f * PIF / p, df = w * (NFFT / (2.0f * PIF));
		float e = 0, b = df;

		for (int m = 1; m <= L; m++, b += df) {
			const int k = (int)(b + 0.5f);
			e += power(k < NFFT ? k : NFFT - 1);
		}
		if (e > em)
			em = e, best = w;
	}
	return best;
}

// half a frame: the next 80 samples; its pitch and whether it is voiced
static int analyse(const int16_t *x, float *wo_out)
{
	float wo;
	int L;

	for (int i = 0; i < M_P - N; i++)
		s->sn[i] = s->sn[i + N];
	for (int i = 0; i < N; i++)
		s->sn[M_P - N + i] = x[i];
	for (int i = 0; i < NFFT; i++)
		s->re[i] = s->im[i] = 0;
	for (int i = 0; i < NW / 2; i++)
		s->re[i] = s->sn[i + M_P / 2] * s->w[i + M_P / 2];
	for (int i = 0; i < NW / 2; i++)
		s->re[NFFT - NW / 2 + i] = s->sn[i + M_P / 2 - NW / 2] * s->w[i + M_P / 2 - NW / 2];
	fft(s->re, s->im);

	wo = 2.0f * PIF * pitch() / 8000.0f;
	L = (int)(PIF / wo);
	wo = refine(wo, L, 5.0f, 1.0f);
	wo = refine(wo, L, 1.0f, 0.25f);
	if (wo < 2.0f * PIF / 160)
		wo = 2.0f * PIF / 160;
	if (wo > 2.0f * PIF / 20)
		wo = 2.0f * PIF / 20;
	L = (int)(PIF / wo);
	if (wo * (float)L >= 0.95f * PIF)
		L--;
	*wo_out = wo;

	for (int m = 1; m <= L; m++) {
		const int am = (int)(((float)m - 0.5f) * wo * (NFFT / (2.0f * PIF)) + 0.5f);
		const int bm = (int)(((float)m + 0.5f) * wo * (NFFT / (2.0f * PIF)) + 0.5f);
		float den = 0;
		for (int i = am; i < bm; i++)
			den += power(i);
		s->A[m] = sqrtf(den);
	}

	// voiced: how well the window's own shape at each harmonic below 1 kHz explains the spectrum
	const int l1 = L / 4;
	float sig = 1e-4f, err = 1e-4f;

	for (int l = 1; l <= l1; l++)
		sig += s->A[l] * s->A[l];
	for (int l = 1; l <= l1; l++) {
		const float f = wo * (NFFT / (2.0f * PIF));
		const int al = ceili(((float)l - 0.5f) * f), bl = ceili(((float)l + 0.5f) * f);
		const int off = (int)(NFFT / 2 - (float)l * f + 0.5f);
		float ar = 0, ai = 0, den = 0;

		for (int m = al; m < bl; m++) {
			int k = off + m - NFFT / 2;
			const float w = s->tw[(k < 0 ? -k : k) & 15];
			ar += s->re[m] * w;
			ai += s->im[m] * w;
			den += w * w;
		}
		ar /= den;
		ai /= den;
		for (int m = al; m < bl; m++) {
			int k = off + m - NFFT / 2;
			const float w = s->tw[(k < 0 ? -k : k) & 15];
			const float er = s->re[m] - ar * w, ei = s->im[m] - ai * w;
			err += er * er + ei * ei;
		}
	}
	int voiced = 10.0f * log10f(sig / err) > 6.0f;

	const int l2 = L / 2, l4 = L;
	float lo = 1e-4f, hi = 1e-4f;
	for (int l = 1; l <= l2; l++)
		lo += s->A[l] * s->A[l];
	for (int l = l2; l <= l4; l++)
		hi += s->A[l] * s->A[l];
	const float ratio = 10.0f * log10f(lo / hi);
	if (!voiced && ratio > 10.0f)
		voiced = 1;
	if (voiced && (ratio < -10.0f || (ratio < -4.0f && wo <= 60.0f * 2.0f * PIF / 8000.0f)))
		voiced = 0;
	return voiced;
}

// ---- the filter of the vocal tract, as line spectral pairs ----
static float cheb(const float *c, float x)
{
	float t0 = 1, t1 = x, sum = c[5] + c[4] * x;

	for (int i = 2; i <= 5; i++) {
		const float t = 2.0f * x * t1 - t0;
		sum += c[5 - i] * t;
		t0 = t1;
		t1 = t;
	}
	return sum;
}

static int roots(const float *a, float *freq)
{
	float P[11], Q[11], xl = 1.0f, xr = 0;
	int found = 0;

	P[0] = Q[0] = 1.0f;
	for (int i = 1; i <= 5; i++) {
		P[i] = a[i] + a[11 - i] - P[i - 1];
		Q[i] = a[i] - a[11 - i] + Q[i - 1];
	}
	for (int i = 0; i < 5; i++)
		P[i] *= 2.0f, Q[i] *= 2.0f;
	for (int j = 0; j < 10; j++) {
		const float *pt = j & 1 ? Q : P;
		float pl = cheb(pt, xl);

		while (xr >= -1.0f) {
			xr = xl - 0.01f;
			float pr = cheb(pt, xr);
			const float was = pr, xw = xr;

			if (pr * pl < 0 || pr == 0) {
				float xm = 0;
				found++;
				for (int k = 0; k <= 5; k++) {
					xm = (xl + xr) * 0.5f;
					const float pm = cheb(pt, xm);
					if (pm * pl > 0)
						pl = pm, xl = xm;
					else
						pr = pm, xr = xm;
				}
				freq[j] = xm;
				xl = xm;
				break;
			}
			pl = was;
			xl = xw;
		}
	}
	for (int i = 0; i < found && i < 10; i++)
		freq[i] = acosf(freq[i]);
	return found;
}

static float lsps(float lsp[10])                          // the line spectral pairs of the window; back: its energy
{
	float R[11], a[11], b[11], e = 0, E = 0;
	float *wn = s->re;                                    // the transform's room is free now

	for (int i = 0; i < M_P; i++) {
		wn[i] = s->sn[i] * s->w[i];
		e += wn[i] * wn[i];
	}
	for (int i = 0; i < 10; i++)
		lsp[i] = (PIF / 10) * (float)i;
	if (e == 0)
		return 0;
	for (int j = 0; j <= 10; j++) {
		float r = 0;
		for (int i = 0; i < M_P - j; i++)
			r += wn[i] * wn[i + j];
		R[j] = r;
	}
	float err = R[0];
	for (int i = 1; i <= 10; i++) {                       // Levinson-Durbin
		float sum = 0, k;
		for (int j = 1; j < i; j++)
			sum += a[j] * R[i - j];
		k = -(R[i] + sum) / err;
		if (fabsf(k) > 1.0f)
			k = 0;
		for (int j = 1; j < i; j++)
			b[j] = a[j] + k * a[i - j];
		for (int j = 1; j < i; j++)
			a[j] = b[j];
		a[i] = k;
		err *= 1.0f - k * k;
	}
	a[0] = 1.0f;
	for (int i = 0; i <= 10; i++)
		E += a[i] * R[i];
	float g = 1.0f;
	for (int i = 0; i <= 10; i++, g *= 0.994f)            // 15 Hz wider
		a[i] *= g;
	float f[10];
	if (roots(a, f) == 10)
		for (int i = 0; i < 10; i++)
			lsp[i] = f[i];
	return E;
}

static uint8_t *s_out;
static unsigned s_at;
static void pack(unsigned v, unsigned n)                  // Gray coded, the highest bit first
{
	v ^= v >> 1;
	while (n--) {
		s_out[s_at >> 3] |= (uint8_t)((v >> n & 1u) << (7u - (s_at & 7u)));
		s_at++;
	}
}

static int level(float v, float lo, float hi, int n)
{
	const int i = (int)floorf_((float)n * (v - lo) / (hi - lo) + 0.5f);

	return i < 0 ? 0 : i > n - 1 ? n - 1 : i;
}

void C2E_Frame(const int16_t pcm[160], uint8_t out[8])
{
	float wo, lsp[10], was = 0;

	for (int i = 0; i < 8; i++)
		out[i] = 0;
	s_out = out;
	s_at = 0;
	pack((unsigned)analyse(pcm, &wo), 1);
	pack((unsigned)analyse(pcm + N, &wo), 1);
	pack((unsigned)level(wo, 2.0f * PIF / 160, 2.0f * PIF / 20, 128), 7);
	const float e = lsps(lsp);
	pack((unsigned)level(10.0f * log10f(e), -10.0f, 40.0f, 32), 5);
	// each pair in Hz as a step up from the one before: 25 Hz steps to 800; the 4th to 6th 25 to 200, then 50 to 1400
	for (int i = 0; i < 10; i++) {
		const float d = (4000.0f / PIF) * lsp[i] - was;
		const bool wide = i >= 3 && i <= 5;
		float best = 1e30f, val = 0;
		unsigned at = 0;

		for (unsigned k = 0; k < 32u; k++) {
			const float v = wide && k >= 8u ? 200.0f + 50.0f * (float)(k - 7u) : 25.0f * (float)(k + 1u);
			const float err = (v - d) * (v - d);
			if (err < best)
				best = err, at = k, val = v;
		}
		was += val;
		pack(at, 5);
	}
}
#ifdef __clang__
#pragma clang attribute pop
#endif

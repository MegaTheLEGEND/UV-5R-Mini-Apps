// The IMBE voice encoder of OP25 (Pavel Yazev), made into one header and one source by tools outside this folder.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdint.h>
#include <stddef.h>
extern "C" void *memset(void *, int, size_t);
extern "C" void gen_pump(void);
extern unsigned g_pc;
static inline __attribute__((always_inline)) void PT(void) {}
#define gen_pump() ((void)0)
#ifndef SHRT_MAX
#define SHRT_MAX 32767
#define SHRT_MIN (-32768)
#define INT_MAX 2147483647
#define INT_MIN (-INT_MAX - 1)
#define UINT_MAX 0xffffffffu
#define LONG_MAX 2147483647L
#define LONG_MIN (-LONG_MAX - 1L)
#endif
#define CHAR_BIT 8
#define CHAR_MAX 127
#define CHAR_MIN (-128)
#define SCHAR_MAX 127
#define SCHAR_MIN (-128)
#define UCHAR_MAX 255
#define USHRT_MAX 65535
#define ULONG_MAX 0xffffffffUL
#define abort() ((void)0)
#define printf(...) ((void)0)
#define fprintf(...) ((void)0)
#define exit(x) ((void)0)
#ifndef INCLUDED_IMBE_VOCODER_H
#define INCLUDED_IMBE_VOCODER_H
#ifndef _IMBE
#define _IMBE
#ifndef typedef_h
#define typedef_h "$Id $"
#undef ORIGINAL_TYPEDEF_H
#ifdef ORIGINAL_TYPEDEF_H
#if defined(__BORLANDC__) || defined(__WATCOMC__) || defined(_MSC_VER) || defined(__ZTC__)
typedef signed char Word8;
typedef short Word16;
typedef long Word32;
typedef int Flag;
#elif defined(__sun)
typedef signed char Word8;
typedef short Word16;
typedef long Word32;
typedef int Flag;
#elif defined(__unix__) || defined(__unix)
typedef signed char Word8;
typedef short Word16;
typedef int Word32;
typedef int Flag;
#endif
#else
#ifndef typedefs_h
#define typedefs_h "$Id $"
#define __MSDOS__
typedef char Char;
#if SCHAR_MAX == 127
typedef signed char Word8;
#define minWord8 SCHAR_MIN
#define maxWord8 SCHAR_MAX
typedef unsigned char UWord8;
#define minUWord8 0
#define maxUWord8 UCHAR_MAX
#else
#error cannot find 8-bit type
#endif
#if INT_MAX == 32767
typedef int Word16;
#define minWord16 INT_MIN
#define maxWord16 INT_MAX
typedef unsigned int UWord16;
#define minUWord16 0
#define maxUWord16 UINT_MAX
#elif SHRT_MAX == 32767
typedef short Word16;
#define minWord16 SHRT_MIN
#define maxWord16 SHRT_MAX
typedef unsigned short UWord16;
#define minUWord16 0
#define maxUWord16 USHRT_MAX
#else
#error cannot find 16-bit type
#endif
#if INT_MAX == 2147483647
typedef int Word32;
#define minWord32 INT_MIN
#define maxWord32 INT_MAX
typedef unsigned int UWord32;
#define minUWord32 0
#define maxUWord32 UINT_MAX
#elif LONG_MAX == 2147483647
typedef long Word32;
#define minWord32 LONG_MIN
#define maxWord32 LONG_MAX
typedef unsigned long UWord32;
#define minUWord32 0
#define maxUWord32 ULONG_MAX
#else
#error cannot find 32-bit type
#endif
#if 0
typedef float Float;
#define maxFloat FLT_MAX
#define minFloat FLT_MIN
#else
typedef double Float;
#define maxFloat DBL_MAX
#define minFloat DBL_MIN
#endif
typedef struct {
Float r;
Float i;
} CPX;
typedef int Bool;
#define false 0
#define true 1
#if defined(__MSDOS__)
#define PC
#define PLATFORM "PC"
#define LSBFIRST
#elif defined(__osf__)
#define OSF
#define PLATFORM "OSF"
#define LSBFIRST
#elif defined(__sun__) || defined(__sun)
#define SUN
#define PLATFORM "SUN"
#undef LSBFIRST
#elif defined(linux) && defined(i386)
#define PC
#define PLATFORM "PC"
#define LSBFIRST
#else
#error "can't determine architecture; adapt typedefs.h to your platform"
#endif
#endif
typedef int Flag;
#endif
#endif
#define FRAME 160
#define NUM_HARMS_MAX 56
#define NUM_HARMS_MIN 9
#define NUM_BANDS_MAX 12
#define MAX_BLOCK_LEN 10
#define NUM_PRED_RES_BLKS 6
#define PE_LPF_ORD 21
#define PITCH_EST_FRAME 301
#define B_NUM (NUM_HARMS_MAX - 1)
typedef struct
{
Word16 e_p;
Word16 pitch;
Word16 ref_pitch;
Word32 fund_freq;
Word16 num_harms;
Word16 num_bands;
Word16 v_uv_dsn[NUM_HARMS_MAX];
Word16 b_vec[NUM_HARMS_MAX + 3];
Word16 bit_alloc[B_NUM + 4];
Word16 sa[NUM_HARMS_MAX];
Word16 l_uv;
Word16 div_one_by_num_harm;
Word16 div_one_by_num_harm_sh;
} IMBE_PARAM;
typedef struct
{
Word16 re;
Word16 im;
} Cmplx16;
#if 0
void decode_init(IMBE_PARAM *imbe_param);
void decode(IMBE_PARAM *imbe_param, Word16 *frame_vector, Word16 *snd);
#endif
#endif
#ifndef _DSP_SUB
#define _DSP_SUB
#define CNST_0_5_Q1_15 0x4000
#define CNST_0_5_Q5_11 0x0400
#define CNST_1_0_Q1_15 0x7FFF
void idct(Word16 *in, Word16 m_lim, Word16 i_lim, Word16 *out);
void dct(Word16 *in, Word16 m_lim, Word16 i_lim, Word16 *out);
#define FFTLENGTH 256
void fft_init(void);
void fft(Word16 *datam1, Word16 nn, Word16 isign);
void c_fft(Word16 * farray_ptr);
#endif
extern Flag Overflow;
extern Flag Carry;
#define MAX_32 (Word32)0x7fffffffL
#define MIN_32 (Word32)0x80000000L
#define MAX_16 (Word16)0x7fff
#define MIN_16 (Word16)0x8000
#define FI static inline __attribute__((always_inline))
FI Word16 saturate(Word32 x) { return (Word16)(x > 32767 ? 32767 : x < -32768 ? -32768 : x); }
FI Word16 add(Word16 a, Word16 b) { return saturate((Word32)a + b); }
FI Word16 sub(Word16 a, Word16 b) { return saturate((Word32)a - b); }
FI Word16 abs_s(Word16 a) { return a == (Word16)0x8000 ? (Word16)0x7fff : (Word16)(a < 0 ? -a : a); }
FI Word16 negate(Word16 a) { return a == (Word16)0x8000 ? (Word16)0x7fff : (Word16)-a; }
FI Word16 mult(Word16 a, Word16 b) { return saturate(((Word32)a * b) >> 15); }
FI Word16 mult_r(Word16 a, Word16 b) { return saturate(((Word32)a * b + 0x4000) >> 15); }
FI Word32 L_mult(Word16 a, Word16 b) { Word32 p = (Word32)a * b; return p == 0x40000000 ? (Word32)0x7fffffff : (Word32)((uint32_t)p << 1); }
FI Word32 L_add(Word32 a, Word32 b) { Word32 r; if (__builtin_add_overflow(a, b, &r)) r = a < 0 ? (Word32)0x80000000u : (Word32)0x7fffffff; return r; }
FI Word32 L_sub(Word32 a, Word32 b) { Word32 r; if (__builtin_sub_overflow(a, b, &r)) r = a < 0 ? (Word32)0x80000000u : (Word32)0x7fffffff; return r; }
FI Word32 L_mac(Word32 s, Word16 a, Word16 b) { return L_add(s, L_mult(a, b)); }
FI Word32 L_msu(Word32 s, Word16 a, Word16 b) { return L_sub(s, L_mult(a, b)); }
FI Word32 L_negate(Word32 x) { return x == (Word32)0x80000000u ? (Word32)0x7fffffff : -x; }
FI Word32 L_abs(Word32 x) { return x == (Word32)0x80000000u ? (Word32)0x7fffffff : x < 0 ? -x : x; }
FI Word16 extract_h(Word32 x) { return (Word16)(x >> 16); }
FI Word16 extract_l(Word32 x) { return (Word16)x; }
FI Word16 round(Word32 x) { return extract_h(L_add(x, 0x8000)); }
FI Word32 L_deposit_h(Word16 a) { return (Word32)((uint32_t)(uint16_t)a << 16); }
FI Word32 L_deposit_l(Word16 a) { return a; }
FI Word16 up16(Word16 a, int n) { return !a ? (Word16)0 : n > 15 ? (Word16)(a > 0 ? 32767 : -32768) : saturate((Word32)a * (1 << n)); }
FI Word16 shl(Word16 a, Word16 n) { return n < 0 ? (Word16)(a >> (n < -15 ? 15 : -n)) : up16(a, n); }
FI Word16 shr(Word16 a, Word16 n) { return n < 0 ? up16(a, n < -16 ? 16 : -n) : (Word16)(a >> (n > 15 ? 15 : n)); }
FI Word32 up32(Word32 x, int n) { const int64_t r = (int64_t)x << (n > 31 ? 31 : n); return r > 2147483647LL ? (Word32)0x7fffffff : r < -2147483648LL ? (Word32)0x80000000u : (Word32)r; }
FI Word32 L_shl(Word32 x, Word16 n) { return n <= 0 ? x >> (n < -31 ? 31 : -n) : up32(x, n); }
FI Word32 L_shr(Word32 x, Word16 n) { return n < 0 ? up32(x, -n) : x >> (n > 31 ? 31 : n); }
__attribute__((always_inline)) inline Word32 L_macNs (Word32 L_var3, Word16 var1, Word16 var2);
__attribute__((always_inline)) inline Word32 L_msuNs (Word32 L_var3, Word16 var1, Word16 var2);
Word32 L_add_c (Word32 L_var1, Word32 L_var2);
Word32 L_sub_c (Word32 L_var1, Word32 L_var2);
Word16 shr_r (Word16 var1, Word16 var2);
Word16 mac_r (Word32 L_var3, Word16 var1, Word16 var2);
Word16 msu_r (Word32 L_var3, Word16 var1, Word16 var2);
Word32 L_shr_r (Word32 L_var1, Word16 var2);
Word32 L_sat (Word32 L_var1);
__attribute__((always_inline)) inline Word16 norm_s (Word16 var1);
Word16 div_s (Word16 var1, Word16 var2);
__attribute__((always_inline)) inline Word16 norm_l (Word32 L_var1);
#ifndef _MATH_SUB
#define _MATH_SUB
#define X05_Q15 16384
#define ONE_Q15 32767
Word16 cos_fxp(Word16 x);
Word16 sin_fxp(Word16 x);
Word32 L_mpy_ls(Word32 L_var2, Word16 var1);
Word16 Pow2 (Word32 x);
Word32 sqrt_l_exp (Word32 L_x, Word16 *exp);
Word32 Log2(Word16 x);
#endif
#ifndef _ENCODE
#define _ENCODE
#define PITCH_EST_BUF_SIZE 621
#if 0
void encode_init(void);
void encode(IMBE_PARAM *imbe_param, Word16 *frame_vector, Word16 *snd);
#endif
#endif
#ifndef _DECODE
#define _DECODE
#if 0
void decode_init(IMBE_PARAM *imbe_param);
void decode(IMBE_PARAM *imbe_param, Word16 *frame_vector, Word16 *snd);
#endif
#endif
class imbe_vocoder
{
public:
imbe_vocoder(void);
~imbe_vocoder() {}
void imbe_encode(int16_t *frame_vector, int16_t *snd) {
encode(&my_imbe_param, frame_vector, snd);
}
void imbe_decode(int16_t *frame_vector, int16_t *snd) {
decode(&my_imbe_param, frame_vector, snd);
}
const IMBE_PARAM* param(void) {return &my_imbe_param;}
void set_gain_adjust(float gain_adjust) {d_gain_adjust = gain_adjust;}
private:
public:
IMBE_PARAM my_imbe_param;
private:
Word16 prev_pitch, prev_prev_pitch, prev_e_p, prev_prev_e_p;
UWord32 seed ;
Word16 num_harms_prev1;
Word32 sa_prev1[NUM_HARMS_MAX + 2];
Word16 num_harms_prev2;
Word32 sa_prev2[NUM_HARMS_MAX + 2];
Word16 uv_mem[105];
UWord32 ph_mem[NUM_HARMS_MAX];
Word16 num_harms_prev3;
Word32 fund_freq_prev;
Word16 vu_dsn_prev[NUM_HARMS_MAX];
Word16 sa_prev3[NUM_HARMS_MAX];
Word32 th_max;
Word16 v_uv_dsn[NUM_BANDS_MAX];
Word16 wr_array[FFTLENGTH / 2 + 1];
Word16 wi_array[FFTLENGTH / 2 + 1];
Word16 pitch_est_buf[PITCH_EST_BUF_SIZE];
Word16 pitch_ref_buf[PITCH_EST_BUF_SIZE];
Word32 dc_rmv_mem;
Cmplx16 fft_buf[FFTLENGTH];
Word16 pe_lpf_mem[PE_LPF_ORD];
float d_gain_adjust;
void idct(Word16 *in, Word16 m_lim, Word16 i_lim, Word16 *out);
void dct(Word16 *in, Word16 m_lim, Word16 i_lim, Word16 *out);
void fft_init(void);
void fft(Word16 *datam1, Word16 nn, Word16 isign);
void encode(IMBE_PARAM *imbe_param, Word16 *frame_vector, Word16 *snd);
void parse(int argc, char **argv);
void pitch_est_init(void);
Word32 autocorr(Word16 *sigin, Word16 shift, Word16 scale_shift);
void e_p(Word16 *sigin, Word16 *res_buf);
void pitch_est(IMBE_PARAM *imbe_param, Word16 *frames_buf);
void sa_decode_init(void);
void sa_decode(IMBE_PARAM *imbe_param);
void sa_encode_init(void);
void sa_encode(IMBE_PARAM *imbe_param);
void uv_synt_init(void);
void uv_synt(IMBE_PARAM *imbe_param, Word16 *snd);
void v_synt_init(void);
void v_synt(IMBE_PARAM *imbe_param, Word16 *snd);
void pitch_ref_init(void);
Word16 voiced_sa_calc(Word32 num, Word16 den);
Word16 unvoiced_sa_calc(Word32 num, Word16 den);
void v_uv_det(IMBE_PARAM *imbe_param, Cmplx16 *fft_buf);
void decode_init(IMBE_PARAM *imbe_param);
void decode(IMBE_PARAM *imbe_param, Word16 *frame_vector, Word16 *snd);
void encode_init(void);
};
#endif

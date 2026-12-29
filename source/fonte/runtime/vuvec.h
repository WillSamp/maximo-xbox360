/* Quatro floats de uma vez: VMX no Xbox (e PowerPC), SSE2 no PC. A posicao i do vetor e o elemento i na memoria. */
#ifndef PS2RT_H
#include "ps2rt.h"                                      /* ele inclui este arquivo, ja com os tipos */
#endif
#ifndef VUVEC_H
#define VUVEC_H
#if defined(__ALTIVEC__)
#include <altivec.h>
#undef vector
#undef pixel
#undef bool
#include <stdbool.h>
#ifndef bool
#define bool _Bool   /* o altivec.h desfaz o do stdbool.h */
#endif
typedef __vector float V4;
typedef __vector unsigned int M4;
static inline V4 v_load(const float *p) { return vec_ld(0, p); }
static inline void v_store(float *p, V4 a) { vec_st(a, 0, p); }
static inline V4 v_set1(float x) { union { float f[4]; V4 v; } u; u.f[0] = u.f[1] = u.f[2] = u.f[3] = x; return u.v; }
static inline V4 v_add(V4 a, V4 b) { return vec_add(a, b); }
static inline V4 v_sub(V4 a, V4 b) { return vec_sub(a, b); }
static inline V4 v_mul(V4 a, V4 b) { 
#ifdef __VMX128__
    return a * b;                                       /* vmulfp128: nao gasta um registrador com o -0 */
#else
    return vec_madd(a, b, (V4)vec_sl(vec_splat_u32(-1), vec_splat_u32(-1)));   /* a*b + (-0) */
#endif
}
static inline V4 v_min(V4 a, V4 b) { return vec_min(a, b); }
static inline V4 v_max(V4 a, V4 b) { return vec_max(a, b); }
#ifdef __XSDK__   /* no console, a conta direta: as copias de inteiros (MAX de um registrador com ele mesmo) o tradutor ja trata */
static inline V4 v_bmax(V4 a, V4 b) { return vec_max(a, b); }
static inline V4 v_bmin(V4 a, V4 b) { return vec_min(a, b); }
#else
static inline V4 v_ordem(V4 a) { const __vector signed int i = (__vector signed int)a; return (V4)vec_xor((M4)i, vec_sr((M4)vec_sra(i, vec_splat_u32(-1)), vec_splat_u32(1))); }
static inline V4 v_bmax(V4 a, V4 b) { return vec_sel(b, a, vec_cmpgt((__vector signed int)v_ordem(a), (__vector signed int)v_ordem(b))); }
static inline V4 v_bmin(V4 a, V4 b) { return vec_sel(a, b, vec_cmpgt((__vector signed int)v_ordem(a), (__vector signed int)v_ordem(b))); }
#endif
static inline V4 v_abs(V4 a) { return vec_abs(a); }
static inline V4 v_neg(V4 a) { return (V4)vec_xor((M4)a, vec_sl(vec_splat_u32(-1), vec_splat_u32(-1))); }
/* Entrada das contas: expoente 255 (infinito/NaN) vira o maior numero com o mesmo sinal, como no PS2. Compara como inteiro. */
/* Duas instrucoes: como inteiro sem sinal, os negativos param em -max; como inteiro com sinal, os positivos param em +max. */
static inline V4 v_cl(V4 a, V4 big) { return (V4)vec_min((__vector signed int)vec_min((M4)a, (M4)v_set1(-3.402823466e38f)), (__vector signed int)big); }
static inline V4 v_sel(V4 a, V4 b, M4 m) { return vec_sel(a, b, m); }                                /* m ligado: b */
static inline M4 m_load(const u32 *p) { return vec_ld(0, p); }
static inline V4 v_bc(V4 a, int k) { switch (k) { case 0: return vec_splat(a, 0); case 1: return vec_splat(a, 1); case 2: return vec_splat(a, 2); } return vec_splat(a, 3); }
static inline V4 v_rot1(V4 a) { return vec_sld(a, a, 4); }                                           /* yzwx */
static inline V4 v_and(V4 a, V4 b) { return vec_and(a, b); }
static inline V4 v_srl4(V4 a) { return (V4)vec_sr((__vector unsigned int)a, vec_splat_u32(4)); }
/* R, G, B, A em palavras separadas -> 0xAARRGGBB na palavra 3, xyz da posicao nas outras. */
static inline V4 v_pos_argb(V4 pos, V4 rgba) { static const u8 o[16] __attribute__((aligned(16))) = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 31, 19, 23, 27 }; return (V4)vec_perm((__vector unsigned char)pos, (__vector unsigned char)rgba, vec_ld(0, o)); }
static inline V4 v_yzx(V4 a) { static const u8 o[16] __attribute__((aligned(16))) = { 4, 5, 6, 7, 8, 9, 10, 11, 0, 1, 2, 3, 12, 13, 14, 15 }; return (V4)vec_perm((__vector unsigned char)a, (__vector unsigned char)a, vec_ld(0, o)); }
static inline V4 v_zxy(V4 a) { static const u8 o[16] __attribute__((aligned(16))) = { 8, 9, 10, 11, 0, 1, 2, 3, 4, 5, 6, 7, 12, 13, 14, 15 }; return (V4)vec_perm((__vector unsigned char)a, (__vector unsigned char)a, vec_ld(0, o)); }
/* Bits do CLIP: +x -x +y -y +z -z contra |w| do segundo registrador. */
static inline u32 vu_clip(V4 a, V4 b) {
    static const u32 hi[4] __attribute__((aligned(16))) = { 1, 4, 16, 0 }, lo[4] __attribute__((aligned(16))) = { 2, 8, 32, 0 };
    union { u32 i[4]; V4 v; } u; V4 w = vec_abs(vec_splat(b, 3)), z = (V4)vec_splat_u32(0);
    __vector unsigned int m = vec_or(vec_and((__vector unsigned int)vec_cmpgt(a, w), vec_ld(0, hi)), vec_and((__vector unsigned int)vec_cmpgt(vec_sub(z, w), a), vec_ld(0, lo)));
    u.v = (V4)vec_or(m, vec_or(vec_splat(m, 1), vec_splat(m, 2))); return u.i[0];   /* vec_sums nao existe no Xenia */
}
/* O mesmo, com os bits na posicao 0 do vetor: para gravar e ler bem depois, sem esperar. */
static inline V4 v_clip(V4 a, V4 b) {
    static const u32 hi[4] __attribute__((aligned(16))) = { 1, 4, 16, 0 }, lo[4] __attribute__((aligned(16))) = { 2, 8, 32, 0 }; const V4 w = vec_abs(vec_splat(b, 3)), z = (V4)vec_splat_u32(0);
    const __vector unsigned int m = vec_or(vec_and((__vector unsigned int)vec_cmpgt(a, w), vec_ld(0, hi)), vec_and((__vector unsigned int)vec_cmpgt(vec_sub(z, w), a), vec_ld(0, lo)));
    return (V4)vec_or(m, vec_or(vec_splat(m, 1), vec_splat(m, 2)));
}
/* Faixas k de b (1 x, 2 y, 4 z, 8 w) em cima de a. Com -mvmx128 e uma instrucao so (vrlimi128), sem mascara para ler da memoria. */
#ifdef __VMX128__
#define v_poe(a, b, k) ((V4)__builtin_shuffle((M4)(a), (M4)(b), (M4){ (k) & 1 ? 4 : 0, (k) & 2 ? 5 : 1, (k) & 4 ? 6 : 2, (k) & 8 ? 7 : 3 }))
#else
#define v_poe(a, b, k) v_sel(a, b, M(k))
#endif
static inline V4 v_itof(V4 a) { return vec_ctf((__vector signed int)a, 0); }
static inline V4 v_ftoi(V4 a) { return (V4)vec_cts(a, 0); }
static const u8 v_le[16] __attribute__((aligned(16))) = { 3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12 };   /* uma tabela so: ler e gravar dividem o mesmo registrador */
static inline V4 v_troca(V4 a) { const __vector unsigned char x = (__vector unsigned char)a; return (V4)vec_perm(x, x, vec_ld(0, v_le)); }
static inline V4 v_loadle(const u8 *p) { return v_troca((V4)vec_ld(0, p)); }
static inline void v_storele(u8 *p, V4 a) { vec_st((__vector unsigned char)v_troca(a), 0, p); }
static inline u32 v_begin(void) { return 0; }                                                       /* VMX ja zera desnormais */
static inline void v_end(u32 s) { (void)s; }
#else
#include <emmintrin.h>
typedef __m128 V4;
typedef __m128 M4;
static inline V4 v_load(const float *p) { return _mm_load_ps(p); }
static inline void v_store(float *p, V4 a) { _mm_store_ps(p, a); }
static inline V4 v_set1(float x) { return _mm_set1_ps(x); }
static inline V4 v_add(V4 a, V4 b) { return _mm_add_ps(a, b); }
static inline V4 v_sub(V4 a, V4 b) { return _mm_sub_ps(a, b); }
static inline V4 v_mul(V4 a, V4 b) { return _mm_mul_ps(a, b); }
static inline V4 v_min(V4 a, V4 b) { return _mm_min_ps(a, b); }
static inline V4 v_max(V4 a, V4 b) { return _mm_max_ps(a, b); }
/* MAX e MINI da VU: o PS2 compara os bits (sinal e grandeza), entao inteiros pequenos guardados num registrador passam inteiros por eles; a conta de ponto flutuante os zera. */
static inline __m128i v_ordem(V4 a) { const __m128i i = _mm_castps_si128(a); return _mm_xor_si128(i, _mm_srli_epi32(_mm_srai_epi32(i, 31), 1)); }
static inline V4 v_bmax(V4 a, V4 b) { const __m128i m = _mm_cmpgt_epi32(v_ordem(a), v_ordem(b)); return _mm_castsi128_ps(_mm_or_si128(_mm_and_si128(m, _mm_castps_si128(a)), _mm_andnot_si128(m, _mm_castps_si128(b)))); }
static inline V4 v_bmin(V4 a, V4 b) { const __m128i m = _mm_cmpgt_epi32(v_ordem(a), v_ordem(b)); return _mm_castsi128_ps(_mm_or_si128(_mm_and_si128(m, _mm_castps_si128(b)), _mm_andnot_si128(m, _mm_castps_si128(a)))); }
static inline V4 v_cl(V4 a, V4 big) { __m128 sg = _mm_set1_ps(-0.0f), m = _mm_andnot_ps(sg, a), o = _mm_castsi128_ps(_mm_cmpgt_epi32(_mm_castps_si128(m), _mm_castps_si128(big))); return _mm_or_ps(_mm_and_ps(sg, a), _mm_or_ps(_mm_andnot_ps(o, m), _mm_and_ps(o, big))); }
static inline V4 v_neg(V4 a) { return _mm_xor_ps(_mm_set1_ps(-0.0f), a); }
static inline V4 v_abs(V4 a) { return _mm_andnot_ps(_mm_set1_ps(-0.0f), a); }
static inline V4 v_sel(V4 a, V4 b, M4 m) { return _mm_or_ps(_mm_andnot_ps(m, a), _mm_and_ps(m, b)); }
static inline M4 m_load(const u32 *p) { return _mm_load_ps((const float *)p); }
static inline V4 v_bc(V4 a, int k) { switch (k) { case 0: return _mm_shuffle_ps(a, a, 0x00); case 1: return _mm_shuffle_ps(a, a, 0x55); case 2: return _mm_shuffle_ps(a, a, 0xaa); } return _mm_shuffle_ps(a, a, 0xff); }
static inline V4 v_rot1(V4 a) { return _mm_shuffle_ps(a, a, 0x39); }
static inline V4 v_and(V4 a, V4 b) { return _mm_and_ps(a, b); }
static inline V4 v_srl4(V4 a) { return _mm_castsi128_ps(_mm_srli_epi32(_mm_castps_si128(a), 4)); }
static inline V4 v_pos_argb(V4 pos, V4 rgba) { union { V4 v; u32 i[4]; } p, c; p.v = pos; c.v = rgba; p.i[3] = (c.i[3] & 255) << 24 | (c.i[0] & 255) << 16 | (c.i[1] & 255) << 8 | (c.i[2] & 255); return p.v; }
static inline V4 v_yzx(V4 a) { return _mm_shuffle_ps(a, a, 0xc9); }
static inline V4 v_zxy(V4 a) { return _mm_shuffle_ps(a, a, 0xd2); }
static inline u32 vu_clip(V4 a, V4 b) {
    V4 w = v_abs(_mm_shuffle_ps(b, b, 0xff)); u32 p = (u32)_mm_movemask_ps(_mm_cmpgt_ps(a, w)), n = (u32)_mm_movemask_ps(_mm_cmplt_ps(a, _mm_sub_ps(_mm_setzero_ps(), w)));
    return (p & 1) | (n & 1) << 1 | (p & 2) << 1 | (n & 2) << 2 | (p & 4) << 2 | (n & 4) << 3;
}
static inline V4 v_clip(V4 a, V4 b) { return _mm_castsi128_ps(_mm_cvtsi32_si128((int)vu_clip(a, b))); }
#define v_poe(a, b, k) v_sel(a, b, M(k))
static inline V4 v_itof(V4 a) { return _mm_cvtepi32_ps(_mm_castps_si128(a)); }
static inline V4 v_ftoi(V4 a) { __m128 big = _mm_cmpge_ps(a, _mm_set1_ps(2147483648.0f)); return _mm_castsi128_ps(_mm_xor_si128(_mm_cvttps_epi32(a), _mm_castps_si128(big))); }
static inline V4 v_loadle(const u8 *p) { return _mm_load_ps((const float *)p); }
static inline void v_storele(u8 *p, V4 a) { _mm_store_ps((float *)p, a); }
static inline u32 v_begin(void) { u32 s = _mm_getcsr(); _mm_setcsr(s | 0x8040); return s; }
static inline void v_end(u32 s) { _mm_setcsr(s); }
#endif
/* Desempacotar do VIF: 16 bytes de qualquer endereco (le ate 15 bytes alem); a saida fica na ordem da memoria do PS2. */
#if defined(__ALTIVEC__)
typedef __vector unsigned char B16;
static inline B16 b_loadu(const u8 *p) { return vec_perm(vec_ld(0, p), vec_ld(15, p), vec_lvsl(0, p)); }
static inline void b_store(u8 *p, B16 a) { vec_st(a, 0, p); }
static inline B16 b_dup8(B16 a) { static const u8 o[16] __attribute__((aligned(16))) = { 0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 7 }; return vec_perm(a, a, vec_ld(0, o)); }
static inline B16 b_xyz0(B16 a) { static const u8 o[16] __attribute__((aligned(16))) = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 16, 16, 16, 16 }; return vec_perm(a, vec_splat_u8(0), vec_ld(0, o)); }
static const u8 b_wide4[16] __attribute__((aligned(16))) = { 0, 16, 16, 16, 1, 17, 17, 17, 2, 18, 18, 18, 3, 19, 19, 19 };
static inline B16 b_u8x4(B16 a) { return vec_perm(a, vec_splat_u8(0), vec_ld(0, b_wide4)); }
static inline B16 b_s8x4(B16 a) { return vec_perm(a, vec_and((B16)vec_cmpgt(vec_splat_s8(0), (__vector signed char)a), (B16)vec_splat_s8(-1)), vec_ld(0, b_wide4)); }
#else
typedef __m128i B16;
static inline B16 b_loadu(const u8 *p) { return _mm_loadu_si128((const __m128i *)p); }
static inline void b_store(u8 *p, B16 a) { _mm_store_si128((__m128i *)p, a); }
static inline B16 b_dup8(B16 a) { return _mm_unpacklo_epi64(a, a); }
static inline B16 b_xyz0(B16 a) { return _mm_srli_si128(_mm_slli_si128(a, 4), 4); }
static inline B16 b_u8x4(B16 a) { const __m128i z = _mm_setzero_si128(); return _mm_unpacklo_epi16(_mm_unpacklo_epi8(a, z), z); }
static inline B16 b_s8x4(B16 a) { const __m128i s = _mm_cmpgt_epi8(_mm_setzero_si128(), a), t = _mm_unpacklo_epi8(s, s); return _mm_unpacklo_epi16(_mm_unpacklo_epi8(a, s), t); }
#endif
/* Linha de cache de 128 bytes que sera toda sobrescrita: no Xenon, zera sem ler a memoria (dcbz128). */
#if defined(__XSDK__)
static inline void line_fresh(void *p) { __asm__ volatile("dcbzl 0,%0" : : "r"(p) : "memory"); }
static inline void line_ahead(const void *p) { __asm__ volatile("dcbt 0,%0" : : "r"(p)); }
#else
#ifdef ZERA_LINHA                                    /* no PC, imita o dcbzl: um uso errado apaga dados e aparece nas fotos */
#include <string.h>
static inline void line_fresh(void *p) { memset((void *)((size_t)p & ~(size_t)127), 0, 128); }
#else
static inline void line_fresh(void *p) { (void)p; }
#endif
static inline void line_ahead(const void *p) { __builtin_prefetch(p); }
#endif
#endif

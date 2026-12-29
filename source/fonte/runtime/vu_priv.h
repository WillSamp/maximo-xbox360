/* O que o interpretador da VU (vu.c) e os microprogramas traduzidos (vu_gerado.c, feito por recomp/vu.py) dividem. */
#ifndef VU_PRIV_H
#define VU_PRIV_H
#include <math.h>
#include "sistema.h"
#include "vuvec.h"
typedef struct { u32 when, mac, status, clip; } Flags;
typedef struct {
    float (*vf)[4]; float *acc; u32 vi[16]; u32 q, p, i, r, nq, np, q_when, p_when, q_busy, p_busy;
    u32 cycle, ready[32]; Flags hist[8]; int nh; u32 mac, status, clip;
    u8 *micro, *data; u32 mmask, dmask, top, itop; int is1; u32 end_pc; int b;   /* b: da segunda copia */
} Vu;
/* Programa traduzido: serve se os trechos "ranges" do microcodigo forem iguais a "code". Devolve ~0, ou o endereco onde o interpretador deve continuar. */
typedef struct { u32 pc; u32 (*fn)(Vu *v, u32 pc); const u16 *ranges; const u8 *code; } VuUnit;
extern const VuUnit vu_units[], vu0_units[]; extern const u32 vu_unit_count, vu0_unit_count;
void vu_kick(Vu *v, u32 a);
static inline u32 rd32(const u8 *p) { u32 x; memcpy(&x, p, 4); return LE32(x); }
static inline void wr32(u8 *p, u32 x) { x = LE32(x); memcpy(p, &x, 4); }
static inline float sum3(const float *f) { return cl(cl(f[0] * f[0]) + cl(f[1] * f[1]) + cl(f[2] * f[2])); }

#ifndef VU_BLOCOS
#define VU_BLOCOS 0                                 /* 1: lacos em blocos de quatro (recomp/lacos.py). Medido no console: 16% mais lentos que os soltos */
#endif
#define CL(x) v_max(v_min(x, big), neg)
/* Contas da VU1 cujo sinal ninguem testa. O PS2 nao tem infinito, e a referencia prende cada valor ao maior numero; como a VU1 so calcula imagem, o console faz a
 * conta sem prender o resultado, e so prende (V1_IN) o que veio da memoria: ali ha padroes de bits que o VMX le como NaN e leva adiante em min/max (chao preto; no PC
 * isso nao aparece). Assim a imagem no Xenia e identica a exata. No PC: exata, ou -DVU1_DIRETA para comparar imagens. A VU0, que e logica do jogo, nunca usa isto. */
/* v_fma/v_fnma: multiplica e soma numa instrucao so (12 ciclos em vez de 24). Vale para todos os programas da VU1, entao a mesma peca desenhada por dois deles cai no mesmo
 * ponto. No PC, -DVU1_DIRETA -DVU1_FMA -mfma faz a mesma conta fundida, para comparar imagens com a exata. */
#if defined(__XSDK__) || defined(VU1_DIRETA)
#if defined(__XSDK__) && !defined(VU_SEPARADA)
#define v_fma(c, a, b) vec_madd(a, b, c)
#define v_fnma(c, a, b) vec_nmsub(a, b, c)
#elif defined(VU1_FMA)
#include <immintrin.h>
#define v_fma(c, a, b) _mm_fmadd_ps(a, b, c)
#define v_fnma(c, a, b) _mm_fnmadd_ps(a, b, c)
#else
#define v_fma(c, a, b) v_add(c, v_mul(a, b))
#define v_fnma(c, a, b) v_sub(c, v_mul(a, b))
#endif
#define V1_IN(x) v_cl(x, big)
#define V1_OUT(x) (x)
#define V1_MADD(c, a, b) v_fma(c, a, b)
#define V1_MSUB(c, a, b) v_fnma(c, a, b)
#define V1_OUTX(x) v_cl(x, big)                    /* resultado com teste de sinal: preso como inteiro, 8 ciclos em vez de 24 */
#define V1_MADDX(c, a, b) V1_OUTX(v_fma(c, a, b))
#define V1_MSUBX(c, a, b) V1_OUTX(v_fnma(c, a, b))
#else
#define V1_IN(x) v_cl(x, big)
#define V1_OUT(x) CL(x)
#define V1_MADD(c, a, b) CL(v_add(c, CL(v_mul(a, b))))
#define V1_MSUB(c, a, b) CL(v_sub(c, CL(v_mul(a, b))))
#define V1_OUTX(x) CL(x)
#define V1_MADDX V1_MADD
#define V1_MSUBX V1_MSUB
#endif
#define VMEM(a) (d + (((a) & 0x3ff) << 4))
#define VMEM0(a) (d + (((a) & 0xff) << 4))         /* VU0: 4 KB */
static inline V4 vu0_div(V4 a, V4 b) { return v_set1(ps_div(v_lane(a, 0), v_lane(b, 0))); }   /* logica do jogo: sempre exata */
static inline void v_get(float *o, V4 a) { union { float f[4]; V4 v; } u; u.v = a; memcpy(o, u.f, 16); }
static inline u32 vu_mac(V4 r, int m) {
    union { u32 i[4]; V4 v; } x; u32 mac = 0; int i; x.v = r;
    for (i = 0; i < 4; i++) if (m >> i & 1) { const u32 u = x.i[i], a = u & 0x7fffffff; if (a < 0x00800000) mac |= 1u << (3 - i); if (u >> 31) mac |= 0x10u << (3 - i); if (a == 0x7f7fffff) mac |= 0x1000u << (3 - i); }
    return mac;
}
static inline u32 vu_macbits(V4 r, int m, u32 want) { return vu_mac(r, m) & want; }
static inline u32 vu_status(u32 mac) { return (mac & 15 ? 1 : 0) | (mac & 0xf0 ? 2 : 0) | (mac & 0xf000 ? 8 : 0); }
/* Divisao da VU1 (so desenho): no Xbox, estimativa e dois refinamentos em VMX, sem ir a memoria; nos testes, exata, para comparar com a referencia. */
static inline __attribute__((always_inline)) V4 vu_div(V4 a, V4 b) {
#ifdef __XSDK__
    const V4 one = v_set1(1); V4 r = vec_re(b), y; r = vec_madd(vec_nmsub(r, b, one), r, r); r = vec_madd(vec_nmsub(r, b, one), r, r); y = v_mul(a, r);
    const M4 sg = vec_sl(vec_splat_u32(-1), vec_splat_u32(-1)), bad = (M4)vec_cmpeq(b, (V4)vec_splat_u32(0));   /* por zero: o maior numero, com sinal */
    y = vec_sel(y, (V4)vec_or(vec_and(vec_xor((M4)a, (M4)b), sg), (M4)v_set1(3.402823466e38f)), bad);
    return v_cl(y, v_set1(3.402823466e38f));       /* igual a prender com min e max (24 ciclos), menos para NaN, que vira o maior numero */
#else
    return v_set1(ps_div(v_lane(a, 0), v_lane(b, 0)));
#endif
}
/* 1 / b: a mesma sequencia de vu_div; o produto por 1 e o corte em +-max nao mudam nada, porque b que nao e zero da no maximo 2^126. */
static inline __attribute__((always_inline)) V4 vu_inv(V4 b) {
#ifdef __XSDK__
    const V4 one = v_set1(1); V4 r = vec_re(b); r = vec_madd(vec_nmsub(r, b, one), r, r); r = vec_madd(vec_nmsub(r, b, one), r, r);
    return vec_sel(r, (V4)vec_or((M4)b, (M4)v_set1(3.402823466e38f)), vec_cmpeq(b, (V4)vec_splat_u32(0)));      /* por zero: o maior numero com o sinal de b */
#else
    return v_set1(ps_div(1, v_lane(b, 0)));
#endif
}
/* Conversoes com escala: uma instrucao no VMX (a escala e potencia de 2, exata). */
#ifdef __XSDK__
#define V1_FTOI(a, n) ((V4)vec_cts(a, n))
#define V1_ITOF(a, n) vec_ctf((__vector signed int)(a), n)
#else
#define V1_FTOI(a, n) v_ftoi(V1_OUT(v_mul(a, v_set1((float)(1 << (n))))))
#define V1_ITOF(a, n) v_mul(v_itof(a), v_set1(1.0f / (1 << (n))))
#endif
/* Testes de sinal e de zero sem passar pela memoria: a comparacao do VMX responde direto num campo de condicao. m: faixas (constante). */
#ifdef __VMX128__
#define VU_SO(r, m) __builtin_shuffle((M4)(r), (M4){ VU_F(m, 0), VU_F(m, 1), VU_F(m, 2), VU_F(m, 3) })      /* as faixas de fora viram copia de uma de dentro */
#define VU_F(m, k) ((m) >> (k) & 1 ? (k) : (m) & 1 ? 0 : (m) & 2 ? 1 : (m) & 4 ? 2 : 3)
#define vu_neg(r, m) vec_any_lt((__vector signed int)VU_SO(r, m), vec_splat_s32(0))
#define vu_zero(r, m) vec_any_eq((V4)VU_SO(r, m), (V4)vec_splat_u32(0))
#else
#define vu_neg(r, m) ((vu_mac(r, m) & 0xf0) != 0)
#define vu_zero(r, m) ((vu_mac(r, m) & 15) != 0)
#endif
/* Resultado de vetor que um inteiro vai usar: grava logo e le o mais tarde possivel. No Xenon, ler menos de ~40 ciclos depois de gravar para o nucleo inteiro. */
#define GEI(k, x) v_store(eig[k].f, x)
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define LEI(k, l) eig[k].h[(l) * 2 + 1]
#else
#define LEI(k, l) eig[k].h[(l) * 2]
#endif
typedef union { u32 i[4]; u16 h[8]; float f[4]; V4 v; } VuVai;
/* CLIP em vetor. Cada resultado sao 8 meias palavras: x y z z passaram de +w, x y z z passaram de -w (0 ou ffff). h0, h1 e h2 sao os tres ultimos; clh guarda os quatro ultimos, e o numero de
 * 24 bits do PS2 so e montado (CVI) se alguem pedir, ou no fim do programa: cv e o valor antes dos cvn resultados daqui. pl: os tres ultimos do lado de fora do mesmo plano, na memoria, para ler depois. */
#define CPL() v_store(pl.f, v_and(h0, v_and(h1, h2)))
#define FORA(k) (pl.h[k] & 1)
#define CPOE(p) (h2 = h1, h1 = h0, h0 = (p), v_store(clh[cvn & 3].f, h0), cvn++)
#define CCTE(k) (cv = (k), cvn = 0, h0 = cl_vet((k) & 63), h1 = cl_vet((k) >> 6 & 63), h2 = cl_vet((k) >> 12 & 63), pk = (k) & 0xfff)
#define CVI() cv_int(cv, cvn, clh)
#define CENTRA() (h0 = cl_vet(cv & 63), h1 = cl_vet(cv >> 6 & 63), h2 = cl_vet(cv >> 12 & 63))     /* so nos programas que testam recortes feitos antes deles */
#define CGR(k, x) v_store(clg[k].f, x)
#define CLE(k) clg[k].i[0]
static inline V4 cl_vet(u32 c) { VuVai u; int i; for (i = 0; i < 8; i++) u.h[i] = (u16)-(int)(c >> ((i & 3) == 3 ? 2 : i & 3) * 2 + (i >> 2) & 1); return u.v; }
static inline u32 cv_int(u32 cv, u32 n, const VuVai *h) {
    u32 k, i; for (k = n > 4 ? n - 4 : 0; k < n; k++) { const u16 *w = h[k & 3].h; u32 c = 0; for (i = 0; i < 3; i++) c |= ((w[i] & 1) | (w[i + 4] & 2)) << i * 2; cv = (cv << 6 | c) & 0xffffff; } return cv;
}
#ifdef __ALTIVEC__
/* Duas comparacoes e uma juncao (NaN: dentro, como antes). */
#ifdef __VMX128__
#define V_XYZZ(a) ((V4)__builtin_shuffle((M4)(a), (M4){ 0, 1, 2, 2 }))
#else
static const u8 v_xyzz[16] __attribute__((aligned(16))) = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 8, 9, 10, 11 };
#define V_XYZZ(a) ((V4)vec_perm((__vector unsigned char)(a), (__vector unsigned char)(a), vec_ld(0, v_xyzz)))
#endif
static inline V4 v_corte_(V4 a, V4 w, V4 mw) { a = V_XYZZ(a); return (V4)vec_pack((M4)vec_cmpgt(a, w), (M4)vec_cmpgt(mw, a)); }
static inline V4 v_corte(V4 a, V4 b) { const V4 w = vec_abs(vec_splat(b, 3)); return v_corte_(a, w, v_neg(w)); }
#define v_corte1(a) v_corte_(a, one, mone)
#define v_ou(a, b) ((V4)vec_or((M4)(a), (M4)(b)))
#define cr_algum(a) vec_any_ne((M4)(a), vec_splat_u32(0))
static inline V4 v_pacote(V4 h) {                    /* os 6 bits do PS2 na posicao 0 */
    static const u16 g[8] __attribute__((aligned(16))) = { 1, 4, 16, 0, 2, 8, 32, 0 }; const M4 m = vec_and((M4)h, vec_ld(0, (const u32 *)g)), n = vec_or(m, vec_sld(m, m, 8)), k = vec_or(n, vec_sld(n, n, 4));
    return (V4)vec_and(vec_or(k, vec_sr(k, vec_splat_u32(-16))), vec_splat_u32(-1));
}
#else
static inline V4 v_ou(V4 a, V4 b) { return _mm_or_ps(a, b); }
static inline V4 v_corte(V4 a, V4 b) {
    const V4 w = v_abs(_mm_shuffle_ps(b, b, 0xff)); a = _mm_shuffle_ps(a, a, 0xa4);
    return _mm_castsi128_ps(_mm_packs_epi32(_mm_castps_si128(_mm_cmpgt_ps(a, w)), _mm_castps_si128(_mm_cmplt_ps(a, _mm_sub_ps(_mm_setzero_ps(), w)))));
}
#define v_corte1(a) v_corte(a, vf0)
#define cr_algum(a) (_mm_movemask_epi8(_mm_castps_si128(a)) != 0)
static inline V4 v_pacote(V4 h) { const u32 k = (u32)_mm_movemask_epi8(_mm_castps_si128(h)); return _mm_castsi128_ps(_mm_cvtsi32_si128((int)((k & 1) | (k >> 2 & 1) << 2 | (k >> 4 & 1) << 4 | (k >> 8 & 1) << 1 | (k >> 10 & 1) << 3 | (k >> 12 & 1) << 5))); }
#endif
/* Grava so as faixas k; no VMX, a troca de bytes e feita uma vez. */
#ifdef __ALTIVEC__
#define v_parte(p, a, k) do { u8 *const q_ = (p); const M4 n_ = (M4)v_troca(a); vec_st((M4)v_poe((V4)vec_ld(0, (const u32 *)q_), (V4)n_, k), 0, (u32 *)q_); } while (0)
#else
#define v_parte(p, a, k) do { u8 *const q_ = (p); v_storele(q_, v_sel(v_loadle(q_), a, M(k))); } while (0)
#endif
/* No fim: com quatro recortes ou mais, os 24 bits saem dos quatro vetores sem passar pelos registradores inteiros. */
#ifdef __ALTIVEC__
static inline __attribute__((always_inline)) void cv_sai(u32 *p, u32 cv, u32 n, const VuVai *h) {
    if (n >= 4) {
        const M4 s6 = vec_splat_u32(6), a = (M4)v_pacote(h[n - 1 & 3].v), b = (M4)v_pacote(h[n - 2 & 3].v), c = (M4)v_pacote(h[n - 3 & 3].v), d = (M4)v_pacote(h[n & 3].v), m = vec_sr(vec_splat_u32(-1), vec_splat_u32(-16));
        vec_ste(vec_splat(vec_or(vec_or(vec_and(a, m), vec_sl(vec_and(b, m), s6)), vec_sl(vec_sl(vec_or(vec_and(c, m), vec_sl(vec_and(d, m), s6)), s6), s6)), 0), 0, p);
    } else *p = n ? cv_int(cv, n, h) : cv;
}
#define CSAI() cv_sai(&v->clip, cv, cvn, clh)
#else
#define CSAI() (v->clip = CVI())
#endif
static inline V4 vu_sqrt(V4 a) { return v_set1(sqrtf(fabsf(v_lane(a, 0)))); }
/* Q e I moram na memoria como um numero; no VMX eles entram e saem sem passar pelos outros registradores. */
#ifdef __ALTIVEC__
#define VU_LEQ(p) v_cl(vec_add(vec_splats(*(const float *)(p)), v_neg((V4)vec_splat_u32(0))), v_set1(3.402823466e38f))      /* somar -0 zera os pequenos demais, como cl() */
#define VU_POEQ(p, x) vec_ste(vec_splat(x, 0), 0, (float *)(p))
#else
#define VU_LEQ(p) v_set1(cl(u2f(*(p))))
#define VU_POEQ(p, x) (*(p) = v_lanei(x, 0))
#endif
#define QNOW() (qv = nq)
#define PNOW() (pr = np)
#define VU_LOCALS u8 *const d = v->data; const V4 big = v_set1(3.402823466e38f), neg = v_set1(-3.402823466e38f), one = v_set1(1), zero = v_set1(0), vf0 = v_load(v->vf[0]); \
    V4 acc = v_load(v->acc), ur, lr, qv = VU_LEQ(&v->q), nq = qv, iv = VU_LEQ(&v->i), mv = zero, m0 = zero, m1 = zero, m2 = zero, m3 = zero, h0 = zero, h1 = zero, h2 = zero, p0 = zero, p1 = zero, p2 = zero, p3 = zero, p4 = zero, p5 = zero, p6 = zero, p7 = zero; \
    u32 pr = v->p, np = pr, ivr = v->i, cv = v->clip, cvn = 0, pk = cv & 0xfff, ov = 0, jt = 0, res = ~0u; int t = 0; \
    VuVai clh[4], clg[8], eig[4], pl; const V4 mone = v_set1(-1); (void)mone; (void)pl; (void)clg; (void)clh; (void)eig; (void)one; (void)ur; (void)lr; (void)qv; (void)iv; (void)mv; (void)m0; (void)m1; (void)m2; (void)m3; (void)nq; (void)np; (void)cvn; (void)pk; (void)h0; (void)h1; (void)h2; (void)p0; (void)p1; (void)p2; (void)p3; (void)p4; (void)p5; (void)p6; (void)p7; (void)ov; (void)jt; (void)t
#define VU_SAVE v_store(v->acc, acc); VU_POEQ(&v->q, nq); v->p = np; v->i = ivr; v->q_busy = v->p_busy = 0; CSAI()
#endif

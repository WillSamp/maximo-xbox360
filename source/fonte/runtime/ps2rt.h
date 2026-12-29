/* Runtime do codigo recompilado: registradores, memoria e instrucoes do EE.
 * Memoria fica sempre em little-endian; funciona em PC (LE) e Xbox 360 (BE). */
#ifndef PS2RT_H
#define PS2RT_H
#include <stdint.h>
#include <string.h>
#include <math.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define LE16(x) __builtin_bswap16(x)
#define LE32(x) __builtin_bswap32(x)
#define LE64(x) __builtin_bswap64(x)
#else
#define LE16(x) (x)
#define LE32(x) (x)
#define LE64(x) (x)
#endif
#include "vuvec.h"
typedef union { struct { u64 lo, hi; }; V4 v; } Q;

/* f, facc e vq: o mesmo numero nas quatro posicoes do vetor. As contas ficam em registradores VMX: passar de inteiro para flutuante pela memoria trava o Xenon ~40 ciclos. */
typedef struct Ctx {
    Q r[32]; Q hi, lo; u32 sa;
    V4 f[32], facc; int fcc; u32 fcr31;
    u32 cop0[32];
    V4 vf[32], vacc, vq, vimm; u32 vi[32];
    u8 *ram, *spr;
} Ctx;
/* Funcao do jogo chamada por ponteiro: r29, r4 a r8, f12 a f14 vao em registradores (e tambem em Ctx); devolve r2. */
#define FN_ARGS u64 g29, u64 g4, u64 g5, u64 g6, u64 g7, u64 g8, __typeof__(((Ctx *)0)->f[0]) f12, __typeof__(((Ctx *)0)->f[0]) f13, __typeof__(((Ctx *)0)->f[0]) f14
typedef u64 (*Fn)(Ctx *, FN_ARGS);

u64 dispatch_r(Ctx *c, u32 addr, FN_ARGS); void dispatch(Ctx *c, u32 addr);
void hw_vif1_go(Ctx *c);
void air_step(Ctx *c); u32 air_push(u32 bits), air_pow(u32 bits), run_step(u32 now, u32 next, u32 top);   /* main.c: valores que o jogo soma ou multiplica uma vez por quadro, contando com 60 por segundo */
void logic_begin(Ctx *c, u32 ctx); void logic_end(Ctx *c); void cam_begin(Ctx *c, u32 cam); void cam_end(Ctx *c);   /* main.c: a camera anda por quadro do jogo; a 30, da duas voltas */
extern int start_level; void set_level(Ctx *c, u32 ctx);   /* teste: fase em que o proximo jogo novo comeca; -1: normal */
extern u32 title_text; extern int title_seen;        /* texto "APERTE START" no idioma atual; 1 depois que o jogo o montou (uma vez, ao abrir o titulo) */
u32 movie_play(Ctx *c, u32 which, u32 limit);         /* video.c: 0 nao tocou, 1 ate o fim (ou limite), 2 pulado */
u32 ps2_count(Ctx *c);                               /* contador de ciclos do EE */
u32 ps2_pcr_read(Ctx *c, int n);                    /* contadores de desempenho: o jogo mede o tempo com o 0 */
void ps2_pcr_write(Ctx *c, int n, u32 v);
void ps2_syscall(Ctx *c, u32 pc);
void ps2_trap(Ctx *c, u32 pc, u32 word, const char *why);
void ps2_vcallms(Ctx *c, u32 pc, u32 addr);
u64 mmio_read(Ctx *c, u32 a, int size);
void mmio_write(Ctx *c, u32 a, u64 v, int size);

#define UNLIKELY(x) __builtin_expect(!!(x), 0)
#define SX32(x) ((u64)(s64)(s32)(x))
#define R(n) c->r[n].lo
#define W(n) ((u32)c->r[n].lo)

static inline int is_mmio(u32 a) { return ((a >> 28) & 7) == 1; }   /* 0x1xxxxxxx e 0xBxxxxxxx */
static inline u8 *ptr(Ctx *c, u32 a) {
    return UNLIKELY((a >> 28) == 7) ? c->spr + (a & 0x3fff) : c->ram + (a & 0x1ffffff);
}
/* Memoria do jogo: sempre pela mesma uniao. O compilador sabe que acessos de tamanhos diferentes podem tocar o mesmo lugar (gravar 4 bytes e ler 16),
 * e que nada disso toca os registradores do Ctx (outra uniao, Q). Codigo gerado: -fstrict-aliasing. */
typedef union { u8 b; u16 h; u32 w; u64 d; V4 q; } Mem;
typedef Mem Mem1 __attribute__((aligned(1))); typedef Mem Mem2 __attribute__((aligned(2))); typedef Mem Mem4 __attribute__((aligned(4))); typedef Mem Mem8 __attribute__((aligned(8)));   /* mesmo tipo, alinhamento de cada tamanho */
/* Quase todo acesso e a memoria comum: um teste so. Registradores do hardware (1), scratchpad (7) e o espelho 3 vao por fora (main.c).
 * O espelho sem cache (0x2xxxxxxx), por onde o jogo monta as listas de desenho (~20 mil gravacoes por quadro), e a mesma memoria: RAM() ja tira o segmento. */
#define HOT static inline __attribute__((always_inline))
#define PLAIN(a) __builtin_expect(!((a) & 0x50000000u), 1)
#define RAM(a) (c->ram + ((a) & 0x1ffffff))
u32 key_skip(Ctx *c, u32 key, u32 i, u32 last, u32 t); u64 slow_ld(Ctx *c, u32 a, int n); void slow_st(Ctx *c, u32 a, u64 v, int n); V4 slow_ldv(Ctx *c, u32 a); void slow_stv(Ctx *c, u32 a, V4 v); Q slow_ldq(Ctx *c, u32 a); void slow_stq(Ctx *c, u32 a, Q q); V4 slow_ldq4(Ctx *c, u32 a); void slow_stq4(Ctx *c, u32 a, V4 v); V4 slow_ldw4(Ctx *c, u32 a); void slow_stw4(Ctx *c, u32 a, V4 v);
HOT u8 ld8(Ctx *c, u32 a) { return PLAIN(a) ? ((Mem1 *)RAM(a))->b : (u8)slow_ld(c, a, 1); }
HOT void st8(Ctx *c, u32 a, u8 v) { if (PLAIN(a)) ((Mem1 *)RAM(a))->b = v; else slow_st(c, a, v, 1); }
#define MEM(B, F, N) \
HOT u##B ld##B(Ctx *c, u32 a) { u##B v; if (!PLAIN(a)) return (u##B)slow_ld(c, a, B / 8); v = ((Mem##N *)RAM(a))->F; return LE##B(v); } \
HOT void st##B(Ctx *c, u32 a, u##B v) { if (!PLAIN(a)) { slow_st(c, a, v, B / 8); return; } ((Mem##N *)RAM(a))->F = LE##B(v); }
MEM(16, h, 2) MEM(32, w, 4) MEM(64, d, 8)
#define VZERO v_set1(0)
#ifdef TRACO
extern u32 trace_h;
#define TH(a, x) do { const u32 a_ = (a) & 0x1fffffff; if (a_ < 0x1f00000 || a_ >= 0x2000000) trace_h = (trace_h ^ a_ ^ (u32)(x)) * 0x01000193u; } while (0)
#define st8(c, a, v) do { const u32 q_ = (a); const u8 w_ = (v); TH(q_, w_); (st8)(c, q_, w_); } while (0)
#define st16(c, a, v) do { const u32 q_ = (a); const u16 w_ = (v); TH(q_, w_); (st16)(c, q_, w_); } while (0)
#define st32(c, a, v) do { const u32 q_ = (a), w_ = (v); TH(q_, w_); (st32)(c, q_, w_); } while (0)
#define st64(c, a, v) do { const u32 q_ = (a); const u64 w_ = (v); TH(q_, w_); (st64)(c, q_, w_); } while (0)
#endif
static inline float v_lane(V4 a, int k) { union { float f[4]; V4 v; } u; u.v = a; return u.f[k]; }
static inline u32 v_lanei(V4 a, int k) { union { u32 i[4]; V4 v; } u; u.v = a; return u.i[k]; }
static inline V4 v_seti(u32 x) { union { u32 i[4]; V4 v; } u; u.i[0] = u.i[1] = u.i[2] = u.i[3] = x; return u.v; }
static const u32 vu_masks[16][4] __attribute__((aligned(16), unused)) = {
#define MK(m) { (m) & 1 ? ~0u : 0, (m) & 2 ? ~0u : 0, (m) & 4 ? ~0u : 0, (m) & 8 ? ~0u : 0 }
    MK(0), MK(1), MK(2), MK(3), MK(4), MK(5), MK(6), MK(7), MK(8), MK(9), MK(10), MK(11), MK(12), MK(13), MK(14), MK(15) };
#define M(m) m_load(vu_masks[m])
/* 128 bits. Vetor: x, y, z, w na ordem da memoria. Q: duas metades de 64 bits do processador. */
#ifdef __ALTIVEC__
#define PERM_(name, ...) static inline V4 name(V4 a) { static const u8 o[16] __attribute__((aligned(16))) = { __VA_ARGS__ }; const __vector unsigned char p = *(const __vector unsigned char *)o; return (V4)vec_perm((__vector unsigned char)a, (__vector unsigned char)a, p); }
PERM_(v_swapw, 3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12) PERM_(v_swapd, 7, 6, 5, 4, 3, 2, 1, 0, 15, 14, 13, 12, 11, 10, 9, 8) PERM_(v_pairs, 4, 5, 6, 7, 0, 1, 2, 3, 12, 13, 14, 15, 8, 9, 10, 11)
#else
#define v_swapw(a) (a)
#define v_swapd(a) (a)
#define v_pairs(a) (a)
#endif
HOT Q ld128(Ctx *c, u32 a) { Q q; a &= ~15u; if (!PLAIN(a)) return slow_ldq(c, a); q.v = v_swapd(((Mem *)RAM(a))->q); return q; }
HOT void st128(Ctx *c, u32 a, Q q) { a &= ~15u; if (!PLAIN(a)) { slow_stq(c, a, q); return; } ((Mem *)RAM(a))->q = v_swapd(q.v); }
/* O mesmo, so em registrador vetorial: uma Q passada por valor vai e volta pela pilha, e o Xenon para uns 40 ciclos em cada volta (ver vetor() em recomp/regs.py). */
HOT V4 ld128v(Ctx *c, u32 a) { a &= ~15u; if (!PLAIN(a)) return slow_ldq4(c, a); return v_swapd(((Mem *)RAM(a))->q); }
HOT void st128v(Ctx *c, u32 a, V4 v) { a &= ~15u; if (!PLAIN(a)) { slow_stq4(c, a, v); return; } ((Mem *)RAM(a))->q = v_swapd(v); }
static inline V4 vget_q(Q q) { return v_pairs(q.v); }
static inline Q vget(Ctx *c, int n) { Q q; q.v = v_pairs(c->vf[n]); return q; }
HOT V4 v_ldq(Ctx *c, u32 a) { a &= ~15u; if (!PLAIN(a)) return slow_ldv(c, a); return v_swapw(((Mem *)RAM(a))->q); }
HOT void v_stq(Ctx *c, u32 a, V4 v) { a &= ~15u; if (!PLAIN(a)) { slow_stv(c, a, v); return; } ((Mem *)RAM(a))->q = v_swapw(v); }
/* Um float (ou inteiro cru) da memoria para as quatro posicoes, sem passar por registrador inteiro. */
HOT V4 v_ldw(Ctx *c, u32 a) {
    if (!PLAIN(a)) return slow_ldw4(c, a);
#ifdef __ALTIVEC__
    { static const u8 o[16] __attribute__((aligned(16))) = { 3, 2, 1, 0, 3, 2, 1, 0, 3, 2, 1, 0, 3, 2, 1, 0 }; const u8 *p = RAM(a); const __vector unsigned char k = vec_lvsl(0, p), s = *(const __vector unsigned char *)o;
      const V4 m = ((const Mem *)((size_t)p & ~(size_t)15))->q; return (V4)vec_perm((__vector unsigned char)m, (__vector unsigned char)m, vec_perm(k, k, s)); }
#else
    return _mm_castsi128_ps(_mm_set1_epi32((int)((Mem4 *)RAM(a))->w));
#endif
}
#ifdef TRACO
#define THF(a, v) TH(a, v_lanei(v, 0))
#define THQ(a, v) do { TH(a, v_lanei(v, 0) + v_lanei(v, 1) * 3 + v_lanei(v, 2) * 5 + v_lanei(v, 3) * 7); } while (0)
#else
#define THF(a, v) ((void)0)
#endif
HOT void v_stw(Ctx *c, u32 a, V4 v) {
    THF(a, v);
    if (!PLAIN(a)) { slow_stw4(c, a, v); return; }
#ifdef __ALTIVEC__
    { Mem4 *p = (Mem4 *)RAM(a); const V4 s = v_swapw(v); __asm__("stvewx %1,%y0" : "=Z"(p->w) : "v"(s)); }
#else
    ((Mem4 *)RAM(a))->w = (u32)_mm_cvtsi128_si32(_mm_castps_si128(v));
#endif
}
static inline u64 op_lwl(Ctx *c, u32 a, u64 rt) { u32 m = ld32(c, a & ~3u), s = (a & 3) * 8; return SX32(((u32)rt & (0x00ffffffu >> s)) | (m << (24 - s))); }
static inline u64 op_lwr(Ctx *c, u32 a, u64 rt) { u32 m = ld32(c, a & ~3u), s = (a & 3) * 8;
    if (!s) return SX32(m);
    return (rt & 0xffffffff00000000ull) | (((u32)rt & (0xffffff00u << (24 - s))) | (m >> s)); }
static inline void op_swl(Ctx *c, u32 a, u32 v) { u32 b = a & ~3u, s = (a & 3) * 8; st32(c, b, (ld32(c, b) & (u32)(0xffffff00ull << s)) | (v >> (24 - s))); }
static inline void op_swr(Ctx *c, u32 a, u32 v) { u32 b = a & ~3u, s = (a & 3) * 8; st32(c, b, (ld32(c, b) & ((1u << s) - 1)) | (v << s)); }
static inline u64 op_ldl(Ctx *c, u32 a, u64 rt) { u64 m = ld64(c, a & ~7u); u32 s = (a & 7) * 8; return (rt & (0x00ffffffffffffffull >> s)) | (m << (56 - s)); }
static inline u64 op_ldr(Ctx *c, u32 a, u64 rt) { u64 m = ld64(c, a & ~7u); u32 s = (a & 7) * 8; return s ? (rt & (~0ull << (64 - s))) | (m >> s) : m; }
static inline void op_sdl(Ctx *c, u32 a, u64 v) { u32 b = a & ~7u, s = (a & 7) * 8; u64 keep = s == 56 ? 0 : ~0ull << (s + 8); st64(c, b, (ld64(c, b) & keep) | (v >> (56 - s))); }
static inline void op_sdr(Ctx *c, u32 a, u64 v) { u32 b = a & ~7u, s = (a & 7) * 8; st64(c, b, (ld64(c, b) & ((1ull << s) - 1)) | (v << s)); }

/* multiplicacao / divisao; hl=0 usa HI/LO, hl=1 usa HI1/LO1 */
#define HLSET(h, l) do { if (p) { c->hi.hi = SX32(h); c->lo.hi = SX32(l); } else { c->hi.lo = SX32(h); c->lo.lo = SX32(l); } } while (0)
static inline u64 op_mult(Ctx *c, int p, u32 a, u32 b, int sg, int acc) {
    u64 v = sg ? (u64)((s64)(s32)a * (s32)b) : (u64)a * b;
    if (acc) v += p ? ((u64)(u32)c->hi.hi << 32 | (u32)c->lo.hi) : ((u64)(u32)c->hi.lo << 32 | (u32)c->lo.lo);
    HLSET((u32)(v >> 32), (u32)v); return SX32((u32)v);
}
static inline void op_div(Ctx *c, int p, u32 a, u32 b, int sg) {
    u32 q, r;
    if (!b) { q = sg && (s32)a < 0 ? 1 : 0xffffffffu; r = a; }
    else if (!sg) { q = a / b; r = a % b; }
    else if (a == 0x80000000u && b == 0xffffffffu) { q = a; r = 0; }
    else { q = (u32)((s32)a / (s32)b); r = (u32)((s32)a % (s32)b); }
    HLSET(r, q);
}

/* FPU: sem infinito/NaN, resultado satura no maior float */
static inline float u2f(u32 u) { float f; memcpy(&f, &u, 4); return f; }
static inline u32 f2u(float f) { u32 u; memcpy(&u, &f, 4); return u; }
static inline u32 clampu(u32 u) {
    if (UNLIKELY((u & 0x7f800000u) == 0x7f800000u)) return (u & 0x80000000u) | 0x7f7fffffu;
    return (u & 0x7f800000u) ? u : u & 0x80000000u;
}
static inline float cl(float f) { return u2f(clampu(f2u(f))); }
static inline float ps_div(float a, float b) { if (b == 0) return u2f(((f2u(a) ^ f2u(b)) & 0x80000000u) | 0x7f7fffffu); return cl(a / b); }
/* Contas de um numero, ja nas quatro posicoes. */
#define VBIG v_set1(3.402823466e38f)
/* Nao gera nada, mas o compilador conta 36 bytes (uma instrucao por linha): em xenia.h um mcrf vira quatro instrucoes, e em funcoes de mais de 32 KB um desvio curto passava do alcance por 8 bytes. */
#define FOLGA __asm__ volatile("\n\n\n\n\n\n\n\n");
#ifdef __ALTIVEC__
#define VCL(e) v_cl(e, VBIG)                         /* o mesmo resultado (as entradas nunca sao infinito nem NaN) em 8 ciclos: min e max de ponto flutuante levam 24 */
#else
#define VCL(e) v_max(v_min(e, VBIG), v_set1(-3.402823466e38f))
#endif
#define VIN(e) v_cl(e, VBIG)
#define VM(m) m_load(vu_masks[m])
static inline V4 vs_div(V4 a, V4 b) { return v_set1(ps_div(v_lane(a, 0), v_lane(b, 0))); }
static inline V4 vs_sqrt(V4 a) { return v_set1(cl(sqrtf(fabsf(v_lane(a, 0))))); }
#ifdef __ALTIVEC__
static inline int vs_lt(V4 a, V4 b) { return vec_all_lt(a, b); }
static inline int vs_le(V4 a, V4 b) { return vec_all_le(a, b); }
static inline int vs_eq(V4 a, V4 b) { return vec_all_eq(a, b); }
static inline void fp_mode(void) { union { u32 i[4]; __vector unsigned short v; } u = { { 0, 0, 0, 0x10000 } }; vec_mtvscr(u.v); }   /* desnormais viram zero, como no PS2 */
#else
static inline int vs_lt(V4 a, V4 b) { return _mm_comilt_ss(a, b); }
static inline int vs_le(V4 a, V4 b) { return _mm_comile_ss(a, b); }
static inline int vs_eq(V4 a, V4 b) { return _mm_comieq_ss(a, b); }
static inline void fp_mode(void) { _mm_setcsr(_mm_getcsr() | 0x8040); }
#endif
static inline u32 ftoi(float f) { return f >= 2147483648.0f ? 0x7fffffffu : f <= -2147483648.0f ? 0x80000000u : (u32)(s32)f; }

/* MMI */
static inline u32 qw(Q q, int i) { return (u32)((i & 2 ? q.hi : q.lo) >> ((i & 1) * 32)); }
static inline u16 qh(Q q, int i) { return (u16)((i & 4 ? q.hi : q.lo) >> ((i & 3) * 16)); }
static inline u8 qb(Q q, int i) { return (u8)((i & 8 ? q.hi : q.lo) >> ((i & 7) * 8)); }
static inline Q mkw(u32 a, u32 b, u32 d, u32 e) { Q q; q.lo = (u64)b << 32 | a; q.hi = (u64)e << 32 | d; return q; }
static inline Q mkh(const u16 *h) { Q q = {{0, 0}}; int i; for (i = 0; i < 4; i++) { q.lo |= (u64)h[i] << i * 16; q.hi |= (u64)h[i + 4] << i * 16; } return q; }
static inline Q mkb(const u8 *b) { Q q = {{0, 0}}; int i; for (i = 0; i < 8; i++) { q.lo |= (u64)b[i] << i * 8; q.hi |= (u64)b[i + 8] << i * 8; } return q; }
#define LH(name, expr) static inline Q name(Q s, Q t, int sa) { u16 o[8]; int i; (void)s; (void)sa; for (i = 0; i < 8; i++) { s16 a = (s16)qh(s, i), b = (s16)qh(t, i); (void)a; (void)b; o[i] = (u16)(expr); } return mkh(o); }
#define LB(name, expr) static inline Q name(Q s, Q t, int sa) { u8 o[16]; int i; (void)sa; for (i = 0; i < 16; i++) { int a = qb(s, i), b = qb(t, i); o[i] = (u8)(expr); } return mkb(o); }
#define LW(name, expr) static inline Q name(Q s, Q t, int sa) { u32 o[4]; int i; (void)sa; for (i = 0; i < 4; i++) { u32 a = qw(s, i), b = qw(t, i); o[i] = (u32)(expr); } return mkw(o[0], o[1], o[2], o[3]); }
LH(op_paddh, a + b) LH(op_psubh, a - b) LH(op_pcgth, a > b ? 0xffff : 0) LH(op_pminh, a < b ? a : b) LH(op_pmaxh, a > b ? a : b)
LH(op_psllh, (u16)b << (sa & 15)) LH(op_psrlh, (u16)b >> (sa & 15)) LH(op_psrah, b >> (sa & 15))
LB(op_psubb, a - b) LB(op_paddub, a + b > 255 ? 255 : a + b) LB(op_psubub, a < b ? 0 : a - b)
LW(op_psubw, a - b) LW(op_pcgtw, (s32)a > (s32)b ? ~0u : 0) LW(op_padduw, a + b < a ? ~0u : a + b)
static inline Q op_pand(Q s, Q t, int sa) { (void)sa; s.lo &= t.lo; s.hi &= t.hi; return s; }
static inline Q op_por(Q s, Q t, int sa) { (void)sa; s.lo |= t.lo; s.hi |= t.hi; return s; }
static inline Q op_pxor(Q s, Q t, int sa) { (void)sa; s.lo ^= t.lo; s.hi ^= t.hi; return s; }
static inline Q op_pnor(Q s, Q t, int sa) { (void)sa; s.lo = ~(s.lo | t.lo); s.hi = ~(s.hi | t.hi); return s; }
static inline Q op_pcpyld(Q s, Q t, int sa) { Q q; (void)sa; q.lo = t.lo; q.hi = s.lo; return q; }
static inline Q op_pcpyud(Q s, Q t, int sa) { Q q; (void)sa; q.lo = s.hi; q.hi = t.hi; return q; }
static inline Q op_pcpyh(Q s, Q t, int sa) { (void)s; (void)sa; t.lo = (t.lo & 0xffff) * 0x0001000100010001ull; t.hi = (t.hi & 0xffff) * 0x0001000100010001ull; return t; }
static inline Q op_pextlw(Q s, Q t, int sa) { (void)sa; return mkw(qw(t, 0), qw(s, 0), qw(t, 1), qw(s, 1)); }
static inline Q op_pextuw(Q s, Q t, int sa) { (void)sa; return mkw(qw(t, 2), qw(s, 2), qw(t, 3), qw(s, 3)); }
static inline Q op_prot3w(Q s, Q t, int sa) { (void)s; (void)sa; return mkw(qw(t, 1), qw(t, 2), qw(t, 0), qw(t, 3)); }
static inline Q op_pextlb(Q s, Q t, int sa) { u8 o[16]; int i; (void)sa; for (i = 0; i < 8; i++) { o[i * 2] = qb(t, i); o[i * 2 + 1] = qb(s, i); } return mkb(o); }
static inline Q op_pextub(Q s, Q t, int sa) { u8 o[16]; int i; (void)sa; for (i = 0; i < 8; i++) { o[i * 2] = qb(t, i + 8); o[i * 2 + 1] = qb(s, i + 8); } return mkb(o); }
static inline Q op_ppacb(Q s, Q t, int sa) { u8 o[16]; int i; (void)sa; for (i = 0; i < 8; i++) { o[i] = qb(t, i * 2); o[i + 8] = qb(s, i * 2); } return mkb(o); }
static inline Q op_qfsrv(Q s, Q t, u32 sa) { u8 o[16]; int i; for (i = 0; i < 16; i++) { u32 k = i + (sa & 15); o[i] = k < 16 ? qb(t, k) : qb(s, k - 16); } return mkb(o); }
/* As mesmas contas direto em vetor, para o texto trocado por vetor() em recomp/regs.py. Conferidas contra as op_* com entradas sorteadas nas duas ordens de bytes. */
#define VQ0 v_set1(0)
#ifdef __ALTIVEC__
#define PERM2_(name, ...) static inline V4 name(V4 s, V4 t) { static const u8 o[16] __attribute__((aligned(16))) = { __VA_ARGS__ }; return (V4)vec_perm((__vector unsigned char)s, (__vector unsigned char)t, *(const __vector unsigned char *)o); }
PERM2_(vq_pcpyld, 16, 17, 18, 19, 20, 21, 22, 23, 0, 1, 2, 3, 4, 5, 6, 7) PERM2_(vq_pcpyud, 8, 9, 10, 11, 12, 13, 14, 15, 24, 25, 26, 27, 28, 29, 30, 31)
PERM2_(vq_pextlw, 4, 5, 6, 7, 20, 21, 22, 23, 0, 1, 2, 3, 16, 17, 18, 19) PERM2_(vq_pextuw, 12, 13, 14, 15, 28, 29, 30, 31, 8, 9, 10, 11, 24, 25, 26, 27)
PERM2_(vq_pextlb, 4, 20, 5, 21, 6, 22, 7, 23, 0, 16, 1, 17, 2, 18, 3, 19) PERM2_(vq_pextub, 12, 28, 13, 29, 14, 30, 15, 31, 8, 24, 9, 25, 10, 26, 11, 27)
#define VQ_(name, T, e) static inline V4 name(V4 s_, V4 t_) { const __vector T s = (__vector T)s_, t = (__vector T)t_; return (V4)(e); }
VQ_(vq_pand, unsigned int, vec_and(s, t)) VQ_(vq_por, unsigned int, vec_or(s, t)) VQ_(vq_pxor, unsigned int, vec_xor(s, t)) VQ_(vq_pnor, unsigned int, vec_nor(s, t))
VQ_(vq_paddh, unsigned short, vec_add(s, t)) VQ_(vq_psubb, unsigned char, vec_sub(s, t)) VQ_(vq_paddub, unsigned char, vec_adds(s, t)) VQ_(vq_pminh, signed short, vec_min(s, t)) VQ_(vq_pmaxh, signed short, vec_max(s, t)) VQ_(vq_pcgth, signed short, vec_cmpgt(s, t))
#else
#define VQ_(name, e) static inline V4 name(V4 s_, V4 t_) { const __m128i s = _mm_castps_si128(s_), t = _mm_castps_si128(t_); return _mm_castsi128_ps(e); }
VQ_(vq_pcpyld, _mm_unpacklo_epi64(t, s)) VQ_(vq_pcpyud, _mm_unpackhi_epi64(s, t)) VQ_(vq_pextlw, _mm_unpacklo_epi32(t, s)) VQ_(vq_pextuw, _mm_unpackhi_epi32(t, s)) VQ_(vq_pextlb, _mm_unpacklo_epi8(t, s)) VQ_(vq_pextub, _mm_unpackhi_epi8(t, s))
VQ_(vq_pand, _mm_and_si128(s, t)) VQ_(vq_por, _mm_or_si128(s, t)) VQ_(vq_pxor, _mm_xor_si128(s, t)) VQ_(vq_pnor, _mm_xor_si128(_mm_or_si128(s, t), _mm_set1_epi32(-1)))
VQ_(vq_paddh, _mm_add_epi16(s, t)) VQ_(vq_psubb, _mm_sub_epi8(s, t)) VQ_(vq_paddub, _mm_adds_epu8(s, t)) VQ_(vq_pminh, _mm_min_epi16(s, t)) VQ_(vq_pmaxh, _mm_max_epi16(s, t)) VQ_(vq_pcgth, _mm_cmpgt_epi16(s, t))
#endif
static inline Q op_pmaddh(Ctx *c, Q s, Q t) {
    u32 p[8]; int i; for (i = 0; i < 8; i++) p[i] = (u32)((s32)(s16)qh(s, i) * (s16)qh(t, i));
    c->lo = mkw(qw(c->lo, 0) + p[0], qw(c->lo, 1) + p[1], qw(c->lo, 2) + p[4], qw(c->lo, 3) + p[5]);
    c->hi = mkw(qw(c->hi, 0) + p[2], qw(c->hi, 1) + p[3], qw(c->hi, 2) + p[6], qw(c->hi, 3) + p[7]);
    return mkw(qw(c->lo, 0), qw(c->hi, 0), qw(c->lo, 2), qw(c->hi, 2));
}
static inline Q op_pmfhl(Ctx *c, int k) {
    Q l = c->lo, h = c->hi;
    if (k == 0) return mkw(qw(l, 0), qw(h, 0), qw(l, 2), qw(h, 2));
    if (k == 1) return mkw(qw(l, 1), qw(h, 1), qw(l, 3), qw(h, 3));
    { u16 o[8]; o[0] = qh(l, 0); o[1] = qh(l, 2); o[2] = qh(h, 0); o[3] = qh(h, 2); o[4] = qh(l, 4); o[5] = qh(l, 6); o[6] = qh(h, 4); o[7] = qh(h, 6); return mkh(o); }
}

static inline void vset(Ctx *c, int n, Q q) { if (n) c->vf[n] = v_pairs(q.v); }
#ifdef TRACO
void trace_fn(Ctx *c, u32 a);
#define TRACE(c, a) trace_fn(c, a)
#endif
#endif

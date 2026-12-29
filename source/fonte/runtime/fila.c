/* Linha de montagem em tres nucleos: jogo -> VIF1 + VU1 -> GS (lotes). Cada passagem e um anel de um produtor e um consumidor. */
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include "sistema.h"
#include "gfx.h"
#include "vuvec.h"
#include "fila.h"
#ifdef __XSDK__
#include "xsdk/thread.h"
#define NAP() xsdk_thread_sleep(1)
#define SPINS 60000
#define SPIN() __asm__ volatile("or 31,31,31\n\tor 31,31,31\n\tor 31,31,31")   /* db16cyc: cede o nucleo a outra linha */
#else
#include <sched.h>
#define NAP() sched_yield()
#define SPINS 200
#define SPIN() ((void)0)
#endif
enum { SIZE = 8 << 20 };
enum { T_PAD, T_VIF, T_GIF, T_FLIP, T_MICRO, T_RESTO, T_REF, T_GIFR, T_GS };          /* T_GS + caminho */
typedef struct { u32 type, n; const u8 *ref; u32 pad[sizeof(void *) == 8 ? 0 : 1]; } Rec;
typedef struct { u8 *b; u32 head __attribute__((aligned(128))), tail __attribute__((aligned(128))), pad_[31]; } Ring;
/* Dois ou tres calculam: cada um le o anel A inteiro, mas so faz as contas dos quadros que sao seus (o T_FLIP diz de quem e o proximo) e os entrega no seu anel B; no outro quadro
 * so acompanha o que fica guardado na VU1 (vif_leve). Um quadro nao usa resultado de outro: 77 imagens iguais trocando de memoria a cada quadro. */
enum { CALC = 3 }; static Ring A, B[CALC]; static struct { u32 v __attribute__((aligned(128))); } tails[CALC];   /* tails: ate onde cada um ja leu A */
 static struct { u32 v __attribute__((aligned(128))); } refs_sent[CALC], refs_done[CALC]; static int nc = 1;   /* quantos calculam */
 int fila_dupla; static u32 flips_sent __attribute__((aligned(128))), flips_done __attribute__((aligned(128)));
static pthread_t ta, ta2, ta3, tb, tv; static int stop_all; static Ctx *ctx; int fila_on;
#define GET(x) __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define SET(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELEASE)
static void rest(u32 *n) { if (++*n < 2000) SPIN(); else NAP(); }
void fila_rest(u32 *n) { rest(n); }
void fila_nap(void) { NAP(); }
void fila_spin(u32 *n) { if (++*n < SPINS) SPIN(); else NAP(); }

static void copy16(u8 *d, const u8 *s, u32 n) {
    if ((size_t)s & 15) { memcpy(d, s, n); return; }
    for (; ((size_t)d & 127) && n >= 16; n -= 16, d += 16, s += 16) v_store((float *)d, v_load((const float *)s));
    for (; n >= 128; n -= 128) {
        int i; line_ahead(s + 768); line_ahead(s + 640); line_fresh(d);
        for (i = 0; i < 2; i++, d += 64, s += 64) {
        v_store((float *)d, v_load((const float *)s)); v_store((float *)(d + 16), v_load((const float *)(s + 16))); v_store((float *)(d + 32), v_load((const float *)(s + 32))); v_store((float *)(d + 48), v_load((const float *)(s + 48)));
        }
    }
    for (; n >= 16; n -= 16, d += 16, s += 16) v_store((float *)d, v_load((const float *)s));
    memcpy(d, s, n);
}
static u32 used(Ring *r, u32 h) { u32 a, b; int i; if (r != &A) return h - GET(r->tail); a = h - GET(tails[0].v); for (i = 1; i < nc; i++) { b = h - GET(tails[i].v); if (b > a) a = b; } return a; }
static void wait_room(Ring *r, u32 h, u32 *idle) { u64 t0; if (used(r, h) <= SIZE) return; t0 = ticks(); while (used(r, h) > SIZE) rest(idle); if (r == &A) { t0 = ticks() - t0; prof.wait += t0; prof.w_anel += t0; } }   /* a espera do jogo aparece no medidor */
/* Posicoes crescem sem parar (modulo 2^32); o indice no anel e o resto. */
/* Pacotes da VU1 (caminho 0): sao ate 12 mil por quadro, metade so uma etiqueta vazia. Vao colados num registro so, publicado ao passar de JUNTA bytes, antes de qualquer outra coisa entrar no
 * anel e quando quem calcula fica sem trabalho: um registro por pacote custava uma sincronia de cada lado e uma ida a gs_run. Cada monte e mexido so por quem enche o seu anel B. */
enum { JUNTA = 4096 }; static struct { u32 at, n, cabe, pad[29]; } monte[CALC] __attribute__((aligned(128)));
static void solta_b(int k) { const u32 n = monte[k].n; if (n) { monte[k].n = 0; ((Rec *)(B[k].b + (monte[k].at & (SIZE - 1))))->n = n; SET(B[k].head, monte[k].at + 16 + n); } }
static void put(Ring *r, u32 type, const void *p, u32 n, const u8 *ref) {
    if (r != &A) solta_b((int)(r - B));
    const u32 len = type == T_RESTO ? n & 0xfffffff : n, body = ref ? 0 : len + 15 & ~15u; u32 need = 16 + body, h = r->head, at = h & (SIZE - 1), idle = 0, a; Rec *q;
    if (at + need > SIZE) {                          /* nao cabe ate o fim: completa e recomeca */
        const u32 fill = SIZE - at;
        wait_room(r, h + fill, &idle);
        q = (Rec *)(r->b + at); q->type = T_PAD; q->n = fill - 16; q->ref = 0; h += fill; SET(r->head, h); at = 0;
    }
    wait_room(r, h + need + 128, &idle);             /* ate o fim da ultima linha: ela e toda nossa */
    /* Linhas de cache que este registro comeca e copy16 nao preenche inteiras: aparecem zeradas, sem esperar a memoria pelo que ja foi lido. */
    if (!(at & 127)) line_fresh(r->b + at);
    a = at + need - 1 & ~127u; if (a > at) line_fresh(r->b + a);
    q = (Rec *)(r->b + at); q->type = type; q->n = n; q->ref = ref; if (body) copy16((u8 *)(q + 1), p, len);
    SET(r->head, h + need);
}
static void junta(int k, const u8 *p, u32 n) {
    Ring *const r = &B[k]; u8 *d, *a;
    if (n == 16 && !(p[0] | p[1] & 0x7f)) return;    /* so uma etiqueta sem dados: nao muda nada no GS */
    if (monte[k].n && monte[k].n + n > monte[k].cabe) solta_b(k);
    if (!monte[k].n) {
        const u32 cabe = n > JUNTA ? n : JUNTA; u32 h = r->head, at = h & (SIZE - 1), idle = 0; Rec *q;
        if (at + 16 + cabe > SIZE) { const u32 fill = SIZE - at; wait_room(r, h + fill, &idle); q = (Rec *)(r->b + at); q->type = T_PAD; q->n = fill - 16; q->ref = 0; h += fill; SET(r->head, h); at = 0; }
        wait_room(r, h + 16 + cabe + 128, &idle); if (!(at & 127)) line_fresh(r->b + at);
        q = (Rec *)(r->b + at); q->type = T_GS; q->ref = 0; monte[k].at = h; monte[k].cabe = cabe;
    }
    d = r->b + (monte[k].at & (SIZE - 1)) + 16 + monte[k].n; a = (u8 *)((size_t)(d + n - 1) & ~(size_t)127); if (a >= d) line_fresh(a);   /* a ultima linha, se comeca aqui; as do meio, copy16 */
    copy16(d, p, n); monte[k].n += n;
}
enum { REFS = 256 }; static u32 ref_at[CALC][REFS]; extern int vif_leve, vif_leve_b, vif_leve_c, vif_soma; void vif_direct_b(Ctx *c, int u, const u8 *p, u32 n); void vif1_new_frame_b(void); void vif1_idle_b(void); void vu_micro(u32 id, u32 off); void vu_micro_b(u32 id, u32 off);
void vif_direct_c(Ctx *c, int u, const u8 *p, u32 n); void vif1_new_frame_c(void); void vu_micro_c(u32 id, u32 off);
static void (*const V_DIRECT[CALC])(Ctx *, int, const u8 *, u32) = { vif_direct, vif_direct_b, vif_direct_c }; static void (*const V_NOVO[CALC])(void) = { vif1_new_frame, vif1_new_frame_b, vif1_new_frame_c };
static void (*const V_MICRO[CALC])(u32, u32) = { vu_micro, vu_micro_b, vu_micro_c }; static int *const V_LEVE[CALC] = { &vif_leve, &vif_leve_b, &vif_leve_c };
/* Tempo de um quadro proprio e de um quadro so acompanhado, de cada um que calcula (media, em centesimos de ms). Quem mede e ele mesmo, em run_a. */
u32 fila_proprio[CALC], fila_segue[CALC];
static void *run_a(void *x) {
    const int w = (int)(size_t)x; u64 gasto = 0; u32 pos = 0, idle = 0, *const tail = &tails[w].v; int mine = !w, place = -1; fila_place(w == 2 ? 8 : w ? 6 : 1); fp_mode(); *V_LEVE[w] = !mine;
    for (;;) {
        Rec *q; u64 t0;
        if (GET(A.head) == pos) { if (!w) vif1_idle(); solta_b(w); }
        {   /* os trechos emprestados ao GS so sao liberados depois de lidos: ate o mais antigo ainda em uso. Antes esperava todos, a fila enchia e o jogo andava aos solavancos. */
            const u32 done = GET(refs_done[w].v), upto = done == refs_sent[w].v ? pos : ref_at[w][done % REFS]; if (*tail != upto) SET(*tail, upto); }
        if (GET(A.head) == pos) { if (GET(stop_all)) return 0; rest(&idle); continue; }
        idle = 0; q = (Rec *)(A.b + (pos & (SIZE - 1))); pos += 16 + (q->type == T_FLIP || q->type == T_MICRO || q->type == T_REF || q->type == T_GIFR ? 0 : (q->type == T_RESTO ? q->n & 0xfffffff : q->n) + 15 & ~15u); t0 = ticks();
        switch (q->type) {
        case T_VIF: V_DIRECT[w](ctx, 1, (u8 *)(q + 1), q->n); { t0 = ticks() - t0; gasto += t0; if (mine) prof.vif += t0; else prof.leve += t0; } break;
        case T_RESTO: { const u32 o = q->n >> 28, n = (q->n & 0xfffffff) - o; const u8 *p = (u8 *)(q + 1) + o; V_DIRECT[w](ctx, 1, p, n); { t0 = ticks() - t0; gasto += t0; if (mine) prof.vif += t0; else prof.leve += t0; } } break;
        case T_REF: { const Bloco *k = (const Bloco *)q->ref; const int so = !mine && k->leve && !vif_soma; const u8 *p = so ? k->leve : k->p; const u32 n = so ? k->nleve : k->n; V_DIRECT[w](ctx, 1, p, n); t0 = ticks() - t0; gasto += t0; if (mine) prof.vif += t0; else prof.leve += t0; } break;
        case T_MICRO: if (!w) vif1_idle(); V_MICRO[w](q->n >> 16, q->n & 0xffff); break;
        case T_GIF: if (!mine) break; if (!w) vif1_idle(); while (refs_sent[w].v - GET(refs_done[w].v) >= REFS) rest(&idle); ref_at[w][refs_sent[w].v % REFS] = pos - 16 - (q->n + 15 & ~15u); refs_sent[w].v++; put(&B[w], T_GS + 2, 0, q->n, (u8 *)(q + 1)); break;
        case T_GIFR: if (!mine) break; if (!w) vif1_idle(); while (refs_sent[w].v - GET(refs_done[w].v) >= REFS) rest(&idle); ref_at[w][refs_sent[w].v % REFS] = pos - 16; refs_sent[w].v++; put(&B[w], T_GS + 2, 0, q->n, q->ref); break;   /* textura que nao muda: o GS le direto da memoria do jogo */
        case T_FLIP: { u32 *const m = mine ? &fila_proprio[w] : &fila_segue[w], c = (u32)(gasto * 100 / 49875); if (c > 9000) c = 9000; SET(*m, *m ? (*m * 7 + c) / 8 : c); gasto = 0; } V_NOVO[w](); if (mine) put(&B[w], T_FLIP, 0, q->n, (u8 *)1);
            mine = (int)(q->n & 3) == w; *V_LEVE[w] = !mine; { const int l = w == 1 ? (int)(q->n >> 2 & 3) : (int)(q->n >> 4 & 3); if (w && place != l) { place = l; fila_place(6 + l); } } break;
        }
    }
}
static void *run_v(void *x) { (void)x; fila_place(5); fp_mode(); vu1_loop(ctx, &stop_all); return 0; }
static void *run_b(void *x) {
    u32 at[CALC] = { 0 }, idle = 0; int k = 0; (void)x; fila_place(2); fp_mode();
    for (;;) {
        Rec *q;
        if (GET(B[k].head) == at[k]) { if (GET(stop_all)) return 0; rest(&idle); continue; }
        idle = 0; q = (Rec *)(B[k].b + (at[k] & (SIZE - 1)));
        if (q->type == T_FLIP) { const int next = (int)(q->n & 3); at[k] += 16; gfx_flip(); SET(flips_done, flips_done + 1); SET(B[k].tail, at[k]); k = next; continue; }
        if (q->type >= T_GS) { gs_run(q->type - T_GS, q->ref ? q->ref : (u8 *)(q + 1), q->n / 16); if (q->ref) SET(refs_done[k].v, refs_done[k].v + 1); }
        at[k] += 16 + (q->ref ? 0 : q->n + 15 & ~15u); SET(B[k].tail, at[k]);
    }
}
static u8 *ring_mem(void) { u8 *p = malloc(SIZE + 512); return p ? p + (128 - ((size_t)p & 127)) : 0; }
int fila_start(Ctx *c) {
    pthread_attr_t a; ctx = c; if (!(A.b = ring_mem()) || !(B[0].b = ring_mem())) return 0;
    pthread_attr_init(&a); pthread_attr_setstacksize(&a, 512 << 10);
    if (fila_dupla && (B[1].b = ring_mem())) { nc = 2; if (fila_dupla > 3 && (B[2].b = ring_mem())) nc = 3; } if (nc < 3 && fila_dupla > 3) fila_dupla = nc - 1;
    if (pthread_create(&ta, &a, run_a, 0) || pthread_create(&tb, &a, run_b, 0) || nc > 1 && pthread_create(&ta2, &a, run_a, (void *)1) || nc > 2 && pthread_create(&ta3, &a, run_a, (void *)2)) return 0;
    if (getenv("PS2_VUSEPARADA") && !pthread_create(&tv, &a, run_v, 0)) vu1_line = vu1_split = 1;
    fila_on = 1; return 1;
}
void fila_stop(void) { if (!fila_on) return; fila_drain(); SET(stop_all, 1); pthread_join(ta, 0); pthread_join(tb, 0); if (nc > 1) pthread_join(ta2, 0); if (nc > 2) pthread_join(ta3, 0); if (vu1_line) pthread_join(tv, 0); vu1_line = 0; fila_on = 0; }
/* Pedacos curtos do VIF1 (a etiqueta de cada DMA traz 8 bytes, e sao mais de 2 mil por quadro) esperam aqui e viajam num registro so: cada registro custa ao jogo e a todos os que calculam.
 * Tudo que entra no anel A solta antes o que espera, entao a ordem e a mesma; no fim de cada DMA tambem. So a linha do jogo mexe aqui. */
static u8 curto[1024] __attribute__((aligned(16))); static u32 n_curto;
void fila_solta(void) { if (n_curto) { const u32 n = n_curto; n_curto = 0; put(&A, T_VIF, curto, n, 0); } }
static void put_a(u32 type, const void *p, u32 n, const u8 *ref) { fila_solta(); put(&A, type, p, n, ref); }
void fila_drain(void) { u32 idle = 0; if (fila_on) fila_solta(); if (!fila_on) { vif1_idle(); return; } { int i; for (i = 0; i < nc; i++) while (GET(tails[i].v) != A.head) rest(&idle); for (i = 0; i < nc; i++) while (GET(B[i].tail) != GET(B[i].head)) rest(&idle); } }
void fila_vif(const u8 *p, u32 n) {
    if (n <= 64 && !(n & 7)) { u32 i; u8 *d; if (n_curto + n > sizeof curto) fila_solta(); d = curto + n_curto; for (i = 0; i < n; i += 8) { u64 v; memcpy(&v, p + i, 8); memcpy(d + i, &v, 8); } n_curto += n; return; }
    put_a(T_VIF, p, n, 0);
}
/* Dados que nao mudam (vif1_bloco): so o endereco. */
void fila_ref(const void *bloco) { put_a(T_REF, 0, 0, bloco); }
/* Pedaco que comeca no meio de uma transferencia: vai com o mesmo alinhamento que tinha na memoria do jogo. */
void fila_resto(const u8 *p, u32 n) { const u32 o = (u32)((size_t)p & 15); if (!n) return; if (!o) { put_a(T_VIF, p, n, 0); return; } put_a(T_RESTO, p - o, n + o | o << 28, 0); }
/* Devolve 0 se nao der para mandar pelo numero. O conteudo e conferido de tempos em tempos: muda quando outra fase e carregada. */
Micro micros[MICROS]; static u32 n_micros;
void fila_confere(void) { u32 k; for (k = 1; k <= n_micros; k++) micros[k].frame = flips_sent - 100; }   /* leitura de disco: outro conteudo pode chegar no mesmo endereco */
int fila_micro(const u8 *p, u32 off, u32 n) {
    static u16 at[1024]; const u32 h = (u32)((size_t)p >> 3) * 2654435761u >> 22; u32 k = at[h]; Micro *m = &micros[k];
    if (off + n > 0x4000 || off & 7) return 0;
    if (k && m->src == p && m->n == n) { if (flips_sent - m->frame < 8 + (k & 7)) goto manda;   /* ~240 KB por quadro so de conferencia: cada um a cada 8 a 15 quadros, e sempre depois de ler o disco */
        if (!memcmp(m->data, p, n)) { m->frame = flips_sent; goto manda; } }
    for (k = 1; k <= n_micros; k++) if (micros[k].src == p && micros[k].n == n && !memcmp(micros[k].data, p, n)) { at[h] = (u16)k; micros[k].frame = flips_sent; goto manda; }
    if (n_micros + 1 >= MICROS) return 0;
    m = &micros[k = n_micros + 1]; if (!(m->data = malloc(n + 16))) return 0; memcpy(m->data, p, n); m->src = p; m->n = n; m->frame = flips_sent; n_micros = k; at[h] = (u16)k;
manda: put_a(T_MICRO, 0, k << 16 | off, (u8 *)1); return 1;
}
/* Caminho 2 vem do jogo; 0 e 1 saem da linha da VU1. */
void fila_gs(int path, const u8 *p, u32 qwc) { if (path == 2) { if (qwc >= 256 && (size_t)(p - ctx->ram) < 0x2000000 && fixo(p, qwc * 16)) put_a(T_GIFR, 0, qwc * 16, p); else put_a(T_GIF, p, qwc * 16, 0); } else if (path || vu1_line) put(&B[0], T_GS + path, p, qwc * 16, 0); else junta(0, p, qwc * 16); }
void gs_packet_b(int path, const u8 *p, u32 qwc) { if (path) put(&B[1], T_GS + path, p, qwc * 16, 0); else junta(1, p, qwc * 16); }
void gs_packet_c(int path, const u8 *p, u32 qwc) { if (path) put(&B[2], T_GS + path, p, qwc * 16, 0); else junta(2, p, qwc * 16); }
/* fila_dupla: 0 um so calcula; 1, 2, 3 dois, com o segundo em cada um dos lugares de fila_place(6 a 8); 4 e 5 tres, o segundo em 6 e o terceiro em 8 ou 7; 6 automatico (decide). */
u32 fila_quadro; int fila_teste;                                      /* 1: reveza os modos 4, 5 e 6 a cada 128 quadros e soma o tempo de cada um */
static struct { u64 t; u32 n; } soma[7];
int fila_texto(char *s, int n, double por_ms) { int i, p = 0; for (i = 1; i < 7; i++) if (soma[i].n) p += snprintf(s + p, (size_t)(n - p), " M%d %.2f ms (%u)", i, soma[i].n ? (double)soma[i].t / por_ms / soma[i].n : 0, soma[i].n); return p; }
static void reveza(void) {
    static u32 f; static u64 last; const u64 t = ticks(); const u32 k = f++ & 127; if (k >= 12 && last && t - last < 60 * 49875ull) { soma[fila_dupla].t += t - last; soma[fila_dupla].n++; } last = t; if (k == 127) fila_dupla = fila_dupla == 4 ? 5 : fila_dupla == 5 ? 6 : 4;
}
/* Automatico. O terceiro divide um nucleo com o jogo ou com os lotes, e quem divide anda a uns 70%: a logica custava 12,8 ms por quadro com o nucleo so para ela e 18 com o terceiro ao lado.
 * Entao ele so recebe quadros (um em cada cinco, quatro ou tres) quando dois nao dao conta, e vai para o lado que estiver mais folgado. Medias de uns oito quadros, em ms. */
u32 fila_terceiro[3];                                 /* quadros sem ele, dele ao lado dos lotes, dele ao lado do jogo */
static int decide(int *lugar) {
    /* Quadros do terceiro: um em cada tantos. Ele e mais lento que os outros (divide o nucleo, e ao lado do desenho perde a vez): com partes iguais, na FOREST5, ele levava 22 ms por quadro
     * mostrado e os outros dois, 13, e todos esperavam por ele. Escolhe a divisao em que o mais ocupado dos tres fica menos ocupado. */
    static const u8 cada[6] = { 0, 8, 6, 5, 4, 3 }; static struct { u64 t, wait, gs; } a; static float g = 12, b = 9; static int k, conta, par, onde = 1; u64 t = ticks(); float carga[6]; int i, melhor;
    if (a.t) {
        const float ms = 1000.0f / 49875000.0f; float x[2] = { (float)(s64)(t - a.t - (prof.wait - a.wait)) * ms, (float)(s64)(prof.gs - a.gs) * ms }; float *const m[2] = { &g, &b };
        for (i = 0; i < 2; i++) *m[i] += ((x[i] < 0 ? 0 : x[i] > 80 ? 80 : x[i]) - *m[i]) * 0.12f;
    }
    a.t = t; a.wait = prof.wait; a.gs = prof.gs;
    {
        const float p = (float)(GET(fila_proprio[0]) + GET(fila_proprio[1])) * 0.005f, q = (float)(GET(fila_segue[0]) + GET(fila_segue[1])) * 0.005f; float p3 = (float)GET(fila_proprio[2]) * 0.01f, q3 = (float)GET(fila_segue[2]) * 0.01f;
        if (p3 < p * 1.2f || k == 0) p3 = p * 1.5f;     /* sem medida recente dele: supoe 50% mais lento */
        for (i = 0; i < 6; i++) { const float s = cada[i] ? 1.0f / cada[i] : 0, um = (1 - s) * 0.5f, d = p * um + q * (1 - um), c = p3 * s + q3 * (1 - s); carga[i] = d > c ? d : c; }
    }
    for (melhor = 0, i = 1; i < 6 && carga[melhor] > 14; i++) if (carga[i] < carga[melhor]) melhor = i;
    if (melhor != k && (carga[melhor] < carga[k] * 0.95f || carga[k] <= 14 && carga[melhor] <= 13.2f && melhor < k)) { k = melhor; }
    if (g > b + 1) onde = 1; else if (b > g + 1) onde = 2;
    *lugar = onde; if (cada[k] && ++conta >= cada[k]) { conta = 0; fila_terceiro[onde]++; return 2; }
    fila_terceiro[0]++; return par ^= 1;
}
void fila_flip(void) {
    static u32 owner; u32 idle = 0; u64 t0; fila_quadro++; if (fila_teste) reveza(); const int d = nc > 1 ? fila_dupla : 0; int quem = d > 3 ? 3 : d ? 2 : 1, lugar = d == 5 ? 1 : 2; if (d == 6) { static int sem; owner = (u32)decide(&lugar); sem = owner == 2 ? 0 : sem + 1; if (sem > 8) quem = 2; } else owner = owner + 1 < (u32)quem ? owner + 1 : 0;
    put_a(T_FLIP, 0, owner | (u32)(d && d < 4 ? d - 1 : 0) << 2 | (u32)lugar << 4, (u8 *)1); flips_sent++; t0 = ticks(); while (flips_sent - GET(flips_done) > (quem > 1 ? (u32)quem + 1 : 1u)) rest(&idle); t0 = ticks() - t0; prof.wait += t0; prof.w_flip += t0;
}

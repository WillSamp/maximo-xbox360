/* Toca os videos PSS do disco no lugar de 0x131de0: separa o fluxo, decodifica (mpeg2.c), entrega o som ao misturador e desenha um quadro por vez.
 * Uma linha separa e decodifica com dois ajudantes e deixa quadros prontos em reserva; a do jogo, parada aqui como no original, so mostra.
 * O relogio e o som ja tocado; sem som, os quadros de 60 Hz. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include "sistema.h"
#include "gfx.h"
#include "fila.h"
#include "som.h"
#include "mpeg2.h"
enum { CHUNK = 64, VCAP = 3 << 20 };                 /* setores por leitura; imagens comprimidas a espera */
static struct { u32 lsn, left; u8 *in; u32 at, n; u8 *v; u32 va, vn; u8 a[1024]; int an, head; u32 skip; s64 apts, vpts; int done; } P;
static int refill(void) {                            /* junta o resto com mais um trecho do disco */
    const u32 s = P.left < CHUNK * 2048 ? (P.left + 2047) / 2048 : CHUNK; if (!P.left) return 0;
    memmove(P.in, P.in + P.at, P.n - P.at); P.n -= P.at; P.at = 0;
    if (!disc_read(P.lsn, P.in + P.n, s)) return 0; P.lsn += s; P.n += P.left < s * 2048 ? P.left : s * 2048; P.left -= P.left < s * 2048 ? P.left : s * 2048; return 1;
}
static s64 stamp(const u8 *h) { return h[7] & 0x80 ? (s64)(h[9] >> 1 & 7) << 30 | (s64)h[10] << 22 | (s64)(h[11] >> 1) << 15 | (s64)h[12] << 7 | h[13] >> 1 : -1; }
static void audio(const u8 *p, u32 n) {              /* 4 bytes de canal; no comeco, SShd (24) e SSbd (8); depois PCM de 16 bits, 512 bytes por lado */
    if (n < 4) return; p += 4; n -= 4; if (P.head < 40) { const u32 k = 40 - (u32)P.head < n ? 40 - (u32)P.head : n; P.head += (int)k; p += k; n -= k; }
    while (n) { const u32 k = 1024 - (u32)P.an < n ? 1024 - (u32)P.an : n; memcpy(P.a + P.an, p, k); P.an += (int)k; p += k; n -= k;
        if (P.an == 1024) { s16 o[512]; int i; for (i = 0; i < 256; i++) { o[i * 2] = (s16)(P.a[i * 2] | P.a[i * 2 + 1] << 8); o[i * 2 + 1] = (s16)(P.a[512 + i * 2] | P.a[513 + i * 2] << 8); } som_movie_push(o, 256); P.an = 0; } }
}
/* Mais um pacote do fluxo; 0 no fim. */
static int demux(void) {
    for (;;) {
        const u8 *p; u32 len; if (P.n - P.at < 6 + 65536 && P.left) refill();
        p = P.in + P.at; if (P.n - P.at < 16) return 0;
        if (p[0] || p[1] || p[2] != 1) { P.at++; continue; }
        if (p[3] == 0xba) { P.at += 14 + (p[13] & 7u); continue; } if (p[3] == 0xb9) return 0; if (p[3] < 0xbb) { P.at += 4; continue; }
        len = (u32)p[4] << 8 | p[5]; if (P.at + 6 + len > P.n) return 0; P.at += 6 + len; if (len < 3 || (p[3] >> 4 != 0xe && p[3] != 0xbd)) continue;
        { const u32 h = 9u + p[8]; if (h > 6 + len) continue;
          if (p[3] == 0xbd) { if (P.apts < 0) P.apts = stamp(p); audio(p + h, 6 + len - h); }
          else { const u32 k = 6 + len - h; if (P.vpts < 0) P.vpts = stamp(p); if (P.va + P.vn + k + 16 > VCAP) { memmove(P.v, P.v + P.va, P.vn); P.va = 0; } if (P.vn + k + 16 > VCAP) return 0; memcpy(P.v + P.va + P.vn, p + h, k); P.vn += k; } }
        return 1;
    }
}
/* Tamanho da proxima imagem inteira em v (ate o codigo que comeca a seguinte), ou 0 se ainda falta fluxo. */
static u32 picture(void) {
    static u32 from; static int seen; const u8 *v = P.v + P.va; u32 i; if (P.skip) { P.skip = 0; from = 0; seen = 0; }
    for (i = from; i + 4 <= P.vn; i++) {
        if (v[i + 2] > 1) { i += 2; continue; } if (v[i] || v[i + 1] || v[i + 2] != 1) continue;
        if (v[i + 3] == 0 || v[i + 3] == 0xb3 || v[i + 3] == 0xb8 || v[i + 3] == 0xb7) { if (seen) { P.skip = 1; return i; } if (v[i + 3] == 0) seen = 1; }
    }
    from = i; if (P.done && seen && P.vn) { P.skip = 1; return P.vn; } return 0;
}

#define GET(x) __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define SET(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELEASE)
/* Ajudantes: cada tarefa tem n partes, e quem estiver livre pega a proxima. */
static struct { void (*fn)(void *, int); void *x; int n; } J; static int j_next, j_done, j_gen, j_in, quit_all;
static void work(void) { int i; while ((i = __atomic_fetch_add(&j_next, 1, __ATOMIC_ACQ_REL)) < J.n) { J.fn(J.x, i); __atomic_fetch_add(&j_done, 1, __ATOMIC_ACQ_REL); } }
static void *helper(void *w) {
    int seen = 0; u32 idle = 0; fila_place((int)(size_t)w); fp_mode();
    for (;;) { const int g = GET(j_gen); if (GET(quit_all)) return 0; if (g == seen) { fila_rest(&idle); continue; } idle = 0; seen = g; __atomic_fetch_add(&j_in, 1, __ATOMIC_ACQ_REL); if (GET(j_gen) == g) work(); __atomic_fetch_sub(&j_in, 1, __ATOMIC_ACQ_REL); }
}
static void share(void (*fn)(void *, int), void *x, int n) {
    u32 idle = 0; SET(j_gen, j_gen + 1); while (GET(j_in)) fila_rest(&idle);   /* ninguem mais na tarefa anterior */
    J.fn = fn; J.x = x; J.n = n; SET(j_done, 0); SET(j_next, 0); SET(j_gen, j_gen + 1); work(); idle = 0; while (GET(j_done) < n) fila_rest(&idle); SET(j_next, 1 << 20);
}
#ifdef __XSDK__
enum { REAL = 1 };                                   /* hw_vblank anda no relogio de verdade */
#else
enum { REAL = 0 };
#endif
enum { READY = 6 }; static struct { u32 *px; int w, h; } frm[READY]; static u32 q_w, q_r; static int d_done, d_stop; static Mpeg2 *m2;
static void *decoder(void *unused) {
    (void)unused; fila_place(3); fp_mode();
    while (!GET(d_stop)) {
        const MFrame *f; u32 n, idle = 0;
        while (!(n = picture())) { if (P.done) break; if (!demux()) P.done = 1; }
        if (n) { u8 keep[8]; u8 *e = P.v + P.va + n; memcpy(keep, e, 8); memset(e, 0, 8); f = m2_picture(m2, P.v + P.va, n); memcpy(e, keep, 8); P.va += n; P.vn -= n; if (!f) continue; }
        else f = m2_last(m2);
        while (!P.done && som_movie_ahead() < 48000 && P.vn < VCAP / 2) if (!demux()) P.done = 1;   /* som sempre a frente da imagem */
        while (q_w - GET(q_r) >= READY) { if (GET(d_stop)) return 0; fila_rest(&idle); }
        if (f) { m2_argb(f, frm[q_w % READY].px); frm[q_w % READY].w = f->w; frm[q_w % READY].h = f->h; SET(q_w, q_w + 1); } if (!n) break;
    }
    SET(d_done, 1); return 0;
}
/* Legenda do quadro n: registros {texto, inicio e duracao em quadros, marcas} a partir do indice da tabela 0x260d10, no idioma atual (0x345590). */
static const char *caption(Ctx *c, u32 which, u32 n) {
    const u32 first = ld32(c, 0x260d10 + which * 4), root = ld32(c, 0x345590) & 0x1fffffff; u32 a, i; if (!first || root < 0x100000 || root > 0x300000) return 0;
    for (a = root + first * 12, i = 0; i < 80; i++, a += 12) {
        const u32 w = ld32(c, a + 4), at = w & 0xffff, len = w >> 16, flags = ld32(c, a + 8), last = flags >> 8 & 1; if (w == 0xfe700000u) return 0;
        if (n >= at && n < (len ? at + len : last ? at + 90 : ld32(c, a + 16) & 0xffff)) return (const char *)c->ram + (ld32(c, a) & 0x1ffffff); if (last) return 0;
    }
    return 0;
}
int movies_off;                                      /* repeticao de partidas gravadas antes de haver filmes */
u32 movie_play(Ctx *c, u32 which, u32 limit) {
    static const char *const name[] = { "INSERTA", "INSERTB", "INSERTC", "BONUS1", "BONUS2", "BONUS3" };
    char path[64]; u32 lsn, size, shown = 0, dropped = 0, slot = 0, r = 1, still = 0, last = 0, base = 0, i, tip = 0, idle = 0; const u32 v0 = hw_stats.vblanks; s64 skew = 0, clock = 0; u16 old, now; pthread_t t[3]; pthread_attr_t at; int nt = 0, ok = 1, font;
#ifndef __XSDK__
    if (getenv("PS2_SEMVIDEO")) return 0;
#endif
    if (which > 5 || movies_off) return 0; snprintf(path, sizeof path, "\\PSXDATA\\MOVIES\\%s.PSS", name[which]); if (!gs_mode || !disc_find(path, &lsn, &size)) return 0;
    memset(&P, 0, sizeof P); P.lsn = lsn; P.left = size; P.apts = P.vpts = -1; P.skip = 1; P.in = malloc(CHUNK * 2048 + 65536 * 2 + 2048); P.v = malloc(VCAP); m2 = m2_open(); q_w = q_r = 0; d_done = d_stop = quit_all = 0; j_next = 1 << 20; j_in = 0; J.n = 0;
    for (i = 0; i < READY; i++) if (!(frm[i].px = malloc(720 * 576 * 4))) ok = 0;
    if (!P.in || !P.v || !m2 || !ok) { printf("VIDEO sem memoria\n"); r = 0; goto release; }
    printf("VIDEO %s, limite %u, quadro %u\n", path, limit, v0); fila_drain(); hw_film = 1; som_movie_start(); font = images_font && gfx_video(GFX_VIDEO, 512, 256, images_font);
    pthread_attr_init(&at); pthread_attr_setstacksize(&at, 128 << 10); m2_parallel = share;
    if (pthread_create(&t[0], &at, decoder, 0)) { r = 0; goto stop; } nt = 1; for (i = 1; i < 3; i++) if (!pthread_create(&t[nt], &at, helper, (void *)(size_t)i)) nt++;
    old = pads[0].buttons; while (GET(q_w) < READY - 1 && !GET(d_done)) { if (REAL && ++idle % 16 == 0) hw_vblank(c); else fila_nap(); }
    if (P.apts >= 0 && P.vpts >= 0) skew = (P.apts - P.vpts) * 48000 / 90000; if (skew < -24000 || skew > 24000) skew = 0; som_movie_go(); base = last = som_movie_played();
    for (;;) {
        s64 due; int have; const char *text; while (!REAL && GET(q_w) == q_r && !GET(d_done)) fila_nap();
        hw_vblank(c); hw_missed = 0; now = pads[0].buttons; if (now & ~old & PAD_SELECT) { r = 2; break; } if (now & ~old) tip = hw_stats.vblanks + 180; old = now;
        { const u32 p = som_movie_played(); still = p == last ? still + 1 : 0; last = p; if (!som_on || still > 8) skew += 800; clock = (s64)(p - base) + skew; }
        have = (int)(GET(q_w) - q_r); if (!have) { if (GET(d_done)) break; continue; }
        due = (s64)shown * 48048 / 30; if (clock + 400 < due) continue;   /* 29,97 quadros por segundo */
        while (have > 1 && clock - due > 1700) { SET(q_r, q_r + 1); shown++; dropped++; have--; due = (s64)shown * 48048 / 30; }   /* atrasado: vai para o quadro certo */
        if (limit && shown >= limit) break;
        text = font ? caption(c, which, shown) : 0; fila_drain(); if (!gfx_video((int)slot, frm[q_r % READY].w, frm[q_r % READY].h, frm[q_r % READY].px)) break;
        gfx_video_frame((int)slot, frm[q_r % READY].w, frm[q_r % READY].h, c->ram + 0x250ba0, text, font && hw_stats.vblanks < tip ? (ld32(c, 0x345590) == ld32(c, 0x250b94) ? "Aperte BACK para pular" : "Press BACK to skip") : 0); slot = (slot + 1) % GFX_VIDEO; SET(q_r, q_r + 1); shown++;
    }
stop:
    SET(d_stop, 1); if (nt) pthread_join(t[0], 0); SET(quit_all, 1); for (i = 1; i < (u32)nt; i++) pthread_join(t[i], 0);
    hw_film = 0; som_movie_stop(); for (i = 0; i < 4; i++) { fila_drain(); gfx_video_frame(-1, 0, 0, 0, 0, 0); hw_vblank(c); } gfx_video(-1, 0, 0, 0);
    printf("VIDEO fim: %u quadros, %u pulados, %u campos, resultado %u\n", shown, dropped, hw_stats.vblanks - v0, r);
release:
    for (i = 0; i < READY; i++) { free(frm[i].px); frm[i].px = 0; } free(P.in); free(P.v); m2_close(m2); return r;
}

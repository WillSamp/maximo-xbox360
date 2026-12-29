#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include "hd.h"
#include "gfx.h"
#define XXH_INLINE_ALL
#define XXH_VECTOR 0
#include "xxhash.h"
enum { MAXE = 2048, WANT = 2048, BUDGET = 180u << 20 };
typedef struct { u64 t, p; u32 bits, w, h, lv, sec, len; } Ent;
static Ent *ent; static u32 ents; static FILE *f; static u8 *buf; static u32 cap; int hd_on; HdStats hd_stats;
/* Por vaga: 0 sem HD, 1 pedida, 2 pronta, 3 tirada por falta de memoria. serial muda quando a vaga troca de dono. */
static struct { u8 state; u32 serial, used, bytes; int e; } S[GFX_TEXTURES]; static struct { int slot; u32 serial; } q[WANT]; static u32 q_w, q_r; static u32 now;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static u32 rd(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
u64 hd_blocks(const u8 *v, const u32 *block, u32 n) {
    static XXH3_state_t s; u32 i; XXH3_64bits_reset(&s); for (i = 0; i < n; i++) XXH3_64bits_update(&s, v + (block[i] & 16383) * 256, 256); return XXH3_64bits_digest(&s);
}
u64 hd_palette(const u32 *c, u32 n) { u32 b[256], i; for (i = 0; i < n; i++) b[i] = LE32(c[i]); return XXH3_64bits(b, n * 4); }
int hd_open(const char *path) {
    u8 h[8], b[48]; u32 i; if (!(f = fopen(path, "rb"))) { printf("HD: sem %s\n", path); return 0; }
    if (fread(h, 1, 8, f) != 8 || memcmp(h, "HDT1", 4) || (ents = rd(h + 4)) > MAXE || !(ent = malloc(ents * sizeof *ent))) { printf("HD: arquivo invalido\n"); fclose(f); f = 0; return 0; }
    for (i = 0; i < ents && fread(b, 1, 48, f) == 48; i++) { Ent *e = &ent[i]; e->t = (u64)rd(b) << 32 | rd(b + 4); e->p = (u64)rd(b + 8) << 32 | rd(b + 12); e->bits = rd(b + 16); e->w = rd(b + 20); e->h = rd(b + 24); e->lv = rd(b + 28); e->sec = rd(b + 32); e->len = rd(b + 36); if (e->len > cap) cap = e->len; }
    if (i != ents || cap > 8u << 20 || !(buf = malloc(cap + 128))) { printf("HD: arquivo cortado\n"); return 0; } buf += 128 - ((size_t)buf & 127);
    hd_on = 1; printf("HD: %u texturas\n", ents); return 1;
}
static int look(const HdKey *k) {
    int a = 0, b = (int)ents - 1; while (a <= b) { const int m = (a + b) / 2; const Ent *e = &ent[m]; const int c = e->t != k->tex ? e->t < k->tex ? -1 : 1 : e->p != k->pal ? e->p < k->pal ? -1 : 1 : e->bits != k->bits ? e->bits < k->bits ? -1 : 1 : 0; if (!c) return m; if (c < 0) a = m + 1; else b = m - 1; } return -1;
}
static void want(int slot) { if (q_w - q_r < WANT) { S[slot].state = 1; q[q_w % WANT].slot = slot; q[q_w % WANT].serial = S[slot].serial; q_w++; } }
void hd_request(int slot, const HdKey *k, u32 frame) {
    int e; if (!hd_on) return; e = look(k); if (e < 0) { hd_stats.missing++; return; } hd_stats.found++;
    pthread_mutex_lock(&mu); now = frame; S[slot].serial++; S[slot].e = e; S[slot].used = frame; want(slot); pthread_mutex_unlock(&mu);
#ifndef __XSDK__
    while (hd_load()) { }                            /* no PC, na hora: as fotos saem sempre iguais */
#endif
}
void hd_cancel(int slot) { if (!S[slot].state) return; pthread_mutex_lock(&mu); S[slot].serial++; if (S[slot].state == 2) { gfx_hd_drop(slot); hd_stats.bytes -= S[slot].bytes; } S[slot].state = 0; pthread_mutex_unlock(&mu); }
void hd_touch(int slot, u32 frame) { if (!S[slot].state || S[slot].used == frame) return; S[slot].used = now = frame; if (S[slot].state == 3) { pthread_mutex_lock(&mu); if (S[slot].state == 3) want(slot); pthread_mutex_unlock(&mu); } }
/* Tira a menos usada, parada ha 90 quadros ou mais. */
static int drop_oldest(void) {
    int i, o = -1; for (i = 0; i < GFX_TEXTURES; i++) if (S[i].state == 2 && now - S[i].used > 90 && (o < 0 || S[i].used < S[o].used)) o = i;
    if (o < 0) return 0; S[o].state = 3; gfx_hd_drop(o); hd_stats.bytes -= S[o].bytes; hd_stats.dropped++; return 1;
}
int hd_load(void) {
    int slot; u32 serial, k; const Ent *e; if (!hd_on) return 0;
    pthread_mutex_lock(&mu); if (q_r == q_w) { pthread_mutex_unlock(&mu); return 0; } slot = q[q_r % WANT].slot; serial = q[q_r % WANT].serial; q_r++; if (S[slot].serial != serial || S[slot].state != 1) { pthread_mutex_unlock(&mu); return 1; } e = &ent[S[slot].e]; pthread_mutex_unlock(&mu);
    if (fseek(f, (long)e->sec * 2048, SEEK_SET)) return 1;
    for (k = 0; k < e->len; ) { const u32 n = e->len - k < 65536 ? e->len - k : 65536; if (fread(buf + k, 1, n, f) != n) return 1; k += n; }   /* aos poucos: a musica usa o mesmo disco */
    pthread_mutex_lock(&mu); while (hd_stats.bytes + e->len > BUDGET && drop_oldest()) { }
    if (S[slot].serial == serial && S[slot].state == 1) {
        int ok = 0; if (hd_stats.bytes + e->len <= BUDGET) while (!(ok = gfx_hd_put(slot, (int)e->w, (int)e->h, (int)e->lv, buf, e->len)) && drop_oldest()) { }
        S[slot].state = ok ? 2 : 3; if (ok) { S[slot].bytes = e->len; hd_stats.bytes += e->len; hd_stats.loaded++; } else S[slot].used = now;
    }
    pthread_mutex_unlock(&mu); return 1;
}

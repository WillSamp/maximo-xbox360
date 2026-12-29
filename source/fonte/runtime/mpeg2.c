/* Decodificador MPEG-2 minimo (ISO 13818-2), escrito para os PSS do jogo; ver mpeg2.h. Conferido com o ffmpeg em build/tvideo. */
#include <stdlib.h>
#include <string.h>
#include "mpeg2.h"
typedef struct { const u8 *p; u32 pos, end; } Bits;
struct Mpeg2 { int w, h, mw, mh, have, next; MFrame f[3]; u8 qi[64], qn[64]; MFrame *fwd, *bwd; int refs, type, fcode[2][2], dcp, nl, b15; struct { const u8 *p; u32 n; int row; } job[128]; int jobs; MFrame *out; };
typedef struct { s8 run, level; u8 len; } Coef;                       /* run 64: fim; 65: escape; len 0: invalido */
static Coef c8[2][256], c16[2][1024]; static struct { u8 v, len; } vinc[2048], vcbp[512], vmv[1024], vdc[2][1024]; static int ready;
static const u8 zig[64] = { 0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63 };
static const u8 intra0[64] = { 8,16,19,22,26,27,29,34,16,16,22,24,27,29,34,37,19,22,26,27,29,34,34,38,22,22,26,27,29,34,37,40,22,26,27,29,32,35,40,48,26,27,29,32,35,40,48,58,26,27,29,34,38,46,56,69,27,29,35,38,46,56,69,83 };
static const u8 nonlin[32] = { 0,1,2,3,4,5,6,7,8,10,12,14,16,18,20,22,24,28,32,36,40,44,48,52,56,64,72,80,88,96,104,112 };
static const u8 levels[32] = { 40,18,5,4,3,3,3,2,2,2,2,2,2,2,2,2,2,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1 };
static const u8 t14[113][2] = { {3,2},{4,4},{5,5},{6,7},{0x26,8},{0x21,8},{10,10},{0x1d,12},{0x18,12},{0x13,12},{0x10,12},{0x1a,13},{0x19,13},{0x18,13},{0x17,13},{0x1f,14},{0x1e,14},{0x1d,14},{0x1c,14},{0x1b,14},{0x1a,14},{0x19,14},{0x18,14},{0x17,14},{0x16,14},{0x15,14},{0x14,14},{0x13,14},{0x12,14},{0x11,14},{0x10,14},{0x18,15},{0x17,15},{0x16,15},{0x15,15},{0x14,15},{0x13,15},{0x12,15},{0x11,15},{0x10,15},
    {3,3},{6,6},{0x25,8},{12,10},{0x1b,12},{0x16,13},{0x15,13},{0x1f,15},{0x1e,15},{0x1d,15},{0x1c,15},{0x1b,15},{0x1a,15},{0x19,15},{0x13,16},{0x12,16},{0x11,16},{0x10,16},{5,4},{4,7},{11,10},{0x14,12},{0x14,13},{7,5},{0x24,8},{0x1c,12},{0x13,13},{6,5},{15,10},{0x12,12},{7,6},{9,10},{0x12,13},{5,6},{0x1e,12},{0x14,16},{4,6},{0x15,12},{7,7},{0x11,12},{5,7},{0x11,13},{0x27,8},{0x10,13},{0x23,8},{0x1a,16},{0x22,8},{0x19,16},{0x20,8},{0x18,16},{14,10},{0x17,16},{13,10},{0x16,16},{8,10},{0x15,16},
    {0x1f,12},{0x1a,12},{0x19,12},{0x17,12},{0x16,12},{0x1f,13},{0x1e,13},{0x1d,13},{0x1c,13},{0x1b,13},{0x1f,16},{0x1e,16},{0x1d,16},{0x1c,16},{0x1b,16},{1,6},{2,2} };
static const u8 t15[113][2] = { {2,2},{6,3},{7,4},{0x1c,5},{0x1d,5},{5,6},{4,6},{0x7b,7},{0x7c,7},{0x23,8},{0x22,8},{0xfa,8},{0xfb,8},{0xfe,8},{0xff,8},{0x1f,14},{0x1e,14},{0x1d,14},{0x1c,14},{0x1b,14},{0x1a,14},{0x19,14},{0x18,14},{0x17,14},{0x16,14},{0x15,14},{0x14,14},{0x13,14},{0x12,14},{0x11,14},{0x10,14},{0x18,15},{0x17,15},{0x16,15},{0x15,15},{0x14,15},{0x13,15},{0x12,15},{0x11,15},{0x10,15},
    {2,3},{6,5},{0x79,7},{0x27,8},{0x20,8},{0x16,13},{0x15,13},{0x1f,15},{0x1e,15},{0x1d,15},{0x1c,15},{0x1b,15},{0x1a,15},{0x19,15},{0x13,16},{0x12,16},{0x11,16},{0x10,16},{5,5},{7,7},{0xfc,8},{12,10},{0x14,13},{7,5},{0x26,8},{0x1c,12},{0x13,13},{6,6},{0xfd,8},{0x12,12},{7,6},{4,9},{0x12,13},{6,7},{0x1e,12},{0x14,16},{4,7},{0x15,12},{5,7},{0x11,12},{0x78,7},{0x11,13},{0x7a,7},{0x10,13},{0x21,8},{0x1a,16},{0x25,8},{0x19,16},{0x24,8},{0x18,16},{5,9},{0x17,16},{7,9},{0x16,16},{13,10},{0x15,16},
    {0x1f,12},{0x1a,12},{0x19,12},{0x17,12},{0x16,12},{0x1f,13},{0x1e,13},{0x1d,13},{0x1c,13},{0x1b,13},{0x1f,16},{0x1e,16},{0x1d,16},{0x1c,16},{0x1b,16},{1,6},{6,4} };
static const u8 tcbp[64][2] = { {1,9},{11,5},{9,5},{13,6},{13,4},{23,7},{19,7},{31,8},{12,4},{22,7},{18,7},{30,8},{19,5},{27,8},{23,8},{19,8},{11,4},{21,7},{17,7},{29,8},{17,5},{25,8},{21,8},{17,8},{15,6},{15,8},{13,8},{3,9},{15,5},{11,8},{7,8},{7,9},
    {10,4},{20,7},{16,7},{28,8},{14,6},{14,8},{12,8},{2,9},{16,5},{24,8},{20,8},{16,8},{14,5},{10,8},{6,8},{6,9},{18,5},{26,8},{22,8},{18,8},{13,5},{9,8},{5,8},{5,9},{12,5},{8,8},{4,8},{4,9},{7,3},{10,5},{8,5},{12,6} };
static const u8 tinc[34][2] = { {1,1},{3,3},{2,3},{3,4},{2,4},{3,5},{2,5},{7,7},{6,7},{11,8},{10,8},{9,8},{8,8},{7,8},{6,8},{23,10},{22,10},{21,10},{20,10},{19,10},{18,10},{35,11},{34,11},{33,11},{32,11},{31,11},{30,11},{29,11},{28,11},{27,11},{26,11},{25,11},{24,11},{8,11} };
static const u8 tmv[17][2] = { {1,1},{1,2},{1,3},{1,4},{3,6},{5,7},{4,7},{3,7},{11,9},{10,9},{9,9},{17,10},{16,10},{15,10},{14,10},{13,10},{12,10} };
static const u16 tdc[2][12][2] = { { {4,3},{0,2},{1,2},{5,3},{6,3},{14,4},{30,5},{62,6},{126,7},{254,8},{510,9},{511,9} }, { {0,2},{1,2},{2,2},{6,3},{14,4},{30,5},{62,6},{126,7},{254,8},{510,9},{1022,10},{1023,10} } };
static void tables(void) {
    int t, i, r, l, k; if (ready) return; ready = 1;
    for (t = 0; t < 2; t++) for (i = r = 0, l = 1; i < 113; i++) {
        const u8 *e = t ? t15[i] : t14[i]; Coef c; c.run = (s8)(i == 111 ? 65 : i == 112 ? 64 : r); c.level = (s8)l; c.len = e[1];
        if (e[1] <= 8) for (k = 0; k < 1 << (8 - e[1]); k++) c8[t][e[0] << (8 - e[1]) | k] = c; else for (k = 0; k < 1 << (16 - e[1]); k++) c16[t][(e[0] << (16 - e[1]) | k) & 1023] = c;
        if (i < 111 && ++l > levels[r]) { r++; l = 1; }
    }
#define FILL(T, N, code, bits, val) for (k = 0; k < 1 << (N - (bits)); k++) { T[(code) << (N - (bits)) | k].v = (u8)(val); T[(code) << (N - (bits)) | k].len = (u8)(bits); }
    for (i = 0; i < 34; i++) FILL(vinc, 11, tinc[i][0], tinc[i][1], i + 1)
    for (i = 0; i < 64; i++) FILL(vcbp, 9, tcbp[i][0], tcbp[i][1], i)
    for (i = 0; i < 17; i++) FILL(vmv, 10, tmv[i][0], tmv[i][1], i)
    for (t = 0; t < 2; t++) for (i = 0; i < 12; i++) FILL(vdc[t], 10, tdc[t][i][0], tdc[t][i][1], i)
}
static inline u32 look(const Bits *b) {              /* 25 bits validos, alinhados em cima */
    const u8 *q = b->p + (b->pos >> 3); u32 v;
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    memcpy(&v, q, 4);
#else
    v = (u32)q[0] << 24 | (u32)q[1] << 16 | (u32)q[2] << 8 | q[3];
#endif
    return v << (b->pos & 7);
}
static inline u32 bits(Bits *b, int n) { if (!n) return 0; { const u32 v = look(b) >> (32 - n); b->pos += (u32)n; if (b->pos > b->end) b->pos = b->end; return v; } }
Mpeg2 *m2_open(void) { tables(); return calloc(1, sizeof(Mpeg2)); }
void m2_close(Mpeg2 *m) { int i; if (!m) return; for (i = 0; i < 3; i++) free(m->f[i].y); free(m); }
static int sequence(Mpeg2 *m, Bits *b) {
    const int w = (int)bits(b, 12), h = (int)bits(b, 12); int i; bits(b, 8); bits(b, 18); bits(b, 12);
    if (bits(b, 1)) for (i = 0; i < 64; i++) m->qi[zig[i]] = (u8)bits(b, 8); else memcpy(m->qi, intra0, 64);
    if (bits(b, 1)) for (i = 0; i < 64; i++) m->qn[zig[i]] = (u8)bits(b, 8); else memset(m->qn, 16, 64);
    if (m->have) return w == m->w && h == m->h; if (w < 16 || h < 16 || w > 720 || h > 576) return 0;
    m->w = w; m->h = h; m->mw = (w + 15) / 16; m->mh = (h + 15) / 16;
    for (i = 0; i < 3; i++) { const u32 a = (u32)(m->mw * 16), n = a * (u32)m->mh * 16; MFrame *f = &m->f[i]; if (!(f->y = calloc(1, n + n / 2))) return 0; memset(f->y + n, 128, n / 2); f->cb = f->y + n; f->cr = f->cb + n / 4; f->w = w; f->h = h; f->stride = (int)a; }
    m->have = 1; return 1;
}
/* IDCT inteira de Chen-Wang, a da implementacao de referencia. */
enum { W1 = 2841, W2 = 2676, W3 = 2408, W5 = 1609, W6 = 1108, W7 = 565 };
static inline u8 clip(int v) { return (u8)(v & ~255 ? (v < 0 ? 0 : 255) : v); }
static void idct(s32 *z, u8 *d, int st, int add, int rows) {
    int i, x0, x1, x2, x3, x4, x5, x6, x7, x8; s32 *b;
    for (i = 0, b = z; i < 8; i++, b += 8) {
        if (!(rows >> i & 1)) continue;              /* linha toda zero */
        x1 = b[4] * 2048; x2 = b[6]; x3 = b[2]; x4 = b[1]; x5 = b[7]; x6 = b[5]; x7 = b[3];
        if (!(x1 | x2 | x3 | x4 | x5 | x6 | x7)) { b[0] = b[1] = b[2] = b[3] = b[4] = b[5] = b[6] = b[7] = b[0] * 8; continue; }
        x0 = b[0] * 2048 + 128; x8 = W7 * (x4 + x5); x4 = x8 + (W1 - W7) * x4; x5 = x8 - (W1 + W7) * x5; x8 = W3 * (x6 + x7); x6 = x8 - (W3 - W5) * x6; x7 = x8 - (W3 + W5) * x7;
        x8 = x0 + x1; x0 -= x1; x1 = W6 * (x3 + x2); x2 = x1 - (W2 + W6) * x2; x3 = x1 + (W2 - W6) * x3; x1 = x4 + x6; x4 -= x6; x6 = x5 + x7; x5 -= x7;
        x7 = x8 + x3; x8 -= x3; x3 = x0 + x2; x0 -= x2; x2 = (181 * (x4 + x5) + 128) >> 8; x4 = (181 * (x4 - x5) + 128) >> 8;
        b[0] = (x7 + x1) >> 8; b[1] = (x3 + x2) >> 8; b[2] = (x0 + x4) >> 8; b[3] = (x8 + x6) >> 8; b[4] = (x8 - x6) >> 8; b[5] = (x0 - x4) >> 8; b[6] = (x3 - x2) >> 8; b[7] = (x7 - x1) >> 8;
    }
    for (i = 0, b = z; i < 8; i++, b++, d++) {
        int o[8], k; u8 *q = d;
        x1 = b[32] * 256; x2 = b[48]; x3 = b[16]; x4 = b[8]; x5 = b[56]; x6 = b[40]; x7 = b[24]; x0 = b[0] * 256 + 8192;
        x8 = W7 * (x4 + x5) + 4; x4 = (x8 + (W1 - W7) * x4) >> 3; x5 = (x8 - (W1 + W7) * x5) >> 3; x8 = W3 * (x6 + x7) + 4; x6 = (x8 - (W3 - W5) * x6) >> 3; x7 = (x8 - (W3 + W5) * x7) >> 3;
        x8 = x0 + x1; x0 -= x1; x1 = W6 * (x3 + x2) + 4; x2 = (x1 - (W2 + W6) * x2) >> 3; x3 = (x1 + (W2 - W6) * x3) >> 3; x1 = x4 + x6; x4 -= x6; x6 = x5 + x7; x5 -= x7;
        x7 = x8 + x3; x8 -= x3; x3 = x0 + x2; x0 -= x2; x2 = (181 * (x4 + x5) + 128) >> 8; x4 = (181 * (x4 - x5) + 128) >> 8;
        o[0] = (x7 + x1) >> 14; o[1] = (x3 + x2) >> 14; o[2] = (x0 + x4) >> 14; o[3] = (x8 + x6) >> 14; o[4] = (x8 - x6) >> 14; o[5] = (x0 - x4) >> 14; o[6] = (x3 - x2) >> 14; o[7] = (x7 - x1) >> 14;
        if (add) for (k = 0; k < 8; k++, q += st) *q = clip(*q + o[k]); else for (k = 0; k < 8; k++, q += st) *q = clip(o[k]);
    }
}
static int block(Mpeg2 *m, Bits *b, int intra, int comp, int *dc, int qs, u8 *d, int st) {
    s32 z[64]; int i = 0, rows = 0, sum = 0; const int t = intra && m->b15; const u8 *W = intra ? m->qi : m->qn; memset(z, 0, sizeof z);
    if (intra) {
        const u32 v = look(b) >> 22; const int n = vdc[comp != 0][v].v; b->pos += vdc[comp != 0][v].len;
        if (n) { int x = (int)bits(b, n); if (!(x >> (n - 1))) x -= (1 << n) - 1; dc[comp] += x; }
        z[0] = dc[comp] * (8 >> m->dcp); sum = z[0]; rows = 1; i = 1;
    }
    for (;;) {
        const u32 v = look(b); const Coef *c; int level, neg;
        if (!intra && !i && v >> 31) { b->pos++; level = 1; neg = v >> 30 & 1; b->pos++; }   /* primeiro coeficiente: codigo curto proprio */
        else {
            c = v >> 26 ? &c8[t][v >> 24] : &c16[t][v >> 16 & 1023]; if (!c->len || b->pos >= b->end) return 0; b->pos += c->len;
            if (c->run == 64) break;
            if (c->run == 65) { const u32 e = bits(b, 18); i += (int)(e >> 12); level = (int)(e & 4095); neg = level >> 11; if (neg) level = 4096 - level; }
            else { i += c->run; level = c->level; neg = (int)(v << c->len >> 31); b->pos++; }
        }
        if (i > 63) return 0;
        { const int p = zig[i++]; level = intra ? (level * qs * W[p]) >> 4 : ((2 * level + 1) * qs * W[p]) >> 5; if (level > 2047 + neg) level = 2047 + neg; if (neg) level = -level; z[p] = level; sum += level; rows |= 1 << (p >> 3); }
    }
    if (!(sum & 1)) { z[63] ^= 1; rows |= 128; }
    idct(z, d, st, !intra, rows); return 1;
}
static void predict(const u8 *s, int ss, u8 *d, int ds, int w, int h, int hx, int hy, int avg) {
    int x, y;
#define EACH(E) for (y = 0; y < h; y++, s += ss, d += ds) { if (avg) for (x = 0; x < w; x++) d[x] = (u8)((d[x] + (E) + 1) >> 1); else for (x = 0; x < w; x++) d[x] = (u8)(E); }
    if (!hx && !hy) { if (avg) EACH(s[x]) else for (y = 0; y < h; y++, s += ss, d += ds) memcpy(d, s, (size_t)w); } else if (!hy) EACH((s[x] + s[x + 1] + 1) >> 1) else if (!hx) EACH((s[x] + s[x + ss] + 1) >> 1) else EACH((s[x] + s[x + 1] + s[x + ss] + s[x + ss + 1] + 2) >> 2)
}
static void motion(Mpeg2 *m, const MFrame *r, MFrame *o, int mx, int my, const int *v, int avg) {
    int c; for (c = 0; c < 3; c++) {
        const int S = c ? 8 : 16, st = c ? r->stride / 2 : r->stride, W = m->mw * S, H = m->mh * S, vx = c ? v[0] / 2 : v[0], vy = c ? v[1] / 2 : v[1]; int x = mx * S + (vx >> 1), y = my * S + (vy >> 1); const int hx = vx & 1, hy = vy & 1;
        const u8 *s = c == 0 ? r->y : c == 1 ? r->cb : r->cr; u8 *d = (c == 0 ? o->y : c == 1 ? o->cb : o->cr) + my * S * st + mx * S;
        if (x < 0) x = 0; if (y < 0) y = 0; if (x > W - S - hx) x = W - S - hx; if (y > H - S - hy) y = H - S - hy;   /* fluxo com defeito nao sai da memoria */
        predict(s + y * st + x, st, d, st, S, S, hx, hy, avg);
    }
}
static void vector(Mpeg2 *m, Bits *b, int s, int *pmv) {
    int k; for (k = 0; k < 2; k++) {
        const u32 v = look(b) >> 22; const int code = vmv[v].v, r = m->fcode[s][k] - 1, lim = 16 << r; b->pos += vmv[v].len;
        if (code) { const int neg = (int)bits(b, 1); int d = ((code - 1) << r) + (int)bits(b, r) + 1; if (neg) d = -d; pmv[k] += d; if (pmv[k] >= lim) pmv[k] -= 2 * lim; else if (pmv[k] < -lim) pmv[k] += 2 * lim; }
    }
}
enum { INTRA = 1, PAT = 2, BWD = 4, FWD = 8, QUANT = 16 };
static int mbtype(Bits *b, int type) {
    static const u8 P[6][2] = { { FWD | PAT, 1 }, { PAT, 2 }, { FWD, 3 }, { 0, 0 }, { 0, 0 }, { INTRA | QUANT, 6 } };
    const u32 v = look(b) >> 26;
    if (type == 1) { if (v >> 5) { b->pos++; return INTRA; } b->pos += 2; return v >> 4 ? INTRA | QUANT : 0; }
    if (type == 2) { int z = 0; while (z < 6 && !(v >> (5 - z) & 1)) z++; if (z == 6) return 0; if (z == 3) { b->pos += 5; return v >> 1 & 1 ? INTRA : FWD | PAT | QUANT; } if (z == 4) { b->pos += 5; return PAT | QUANT; } b->pos += P[z][1]; return P[z][0]; }
    if (v >> 5) { b->pos += 2; return FWD | BWD | (v >> 4 & 1 ? PAT : 0); }
    if (v >> 4) { b->pos += 3; return BWD | (v >> 3 & 1 ? PAT : 0); }
    if (v >> 3) { b->pos += 4; return FWD | (v >> 2 & 1 ? PAT : 0); }
    if (v >> 2) { b->pos += 5; return v >> 1 & 1 ? INTRA : FWD | BWD | PAT | QUANT; }
    if (v >> 1) { b->pos += 6; return (v & 1 ? FWD : BWD) | PAT | QUANT; }
    b->pos += 6; return v ? INTRA | QUANT : 0;
}
static void slice(Mpeg2 *m, Bits *b, int row, MFrame *o) {
    int qs, addr = row * m->mw - 1, first = 1, dc[3], pmv[2][2] = { { 0 } }, last = 0, i; const int end = m->mw * m->mh;
#define SCALE() (i = (int)bits(b, 5), m->nl ? nonlin[i] : i * 2)
#define DC0() (dc[0] = dc[1] = dc[2] = 128 << m->dcp)
    qs = SCALE(); if (bits(b, 1)) { bits(b, 8); while (bits(b, 1)) { bits(b, 8); if (b->pos >= b->end) return; } } DC0();
    while (b->pos + 1 < b->end && look(b) >> 9) {    /* 23 zeros: acabou a fatia */
        int inc = 0, t, mx, my, cbp; u32 v;
        for (;;) { v = look(b) >> 21; if (!vinc[v].len) return; b->pos += vinc[v].len; if (vinc[v].v != 34) { inc += vinc[v].v; break; } inc += 33; if (b->pos >= b->end) return; }
        if (!first && inc > 1) {
            DC0(); if (m->type == 2) memset(pmv, 0, sizeof pmv);
            while (--inc && ++addr < end) { mx = addr % m->mw; my = addr / m->mw; if (m->type == 2) motion(m, m->fwd, o, mx, my, pmv[0], 0); else { if (last & FWD) motion(m, m->fwd, o, mx, my, pmv[0], 0); if (last & BWD) motion(m, m->bwd, o, mx, my, pmv[1], (last & FWD) != 0); } }
            inc = 1;
        }
        first = 0; addr += inc; if (addr >= end) return; mx = addr % m->mw; my = addr / m->mw;
        t = mbtype(b, m->type); if (!t) return; if (t & QUANT) qs = SCALE();
        if (t & INTRA) memset(pmv, 0, sizeof pmv);
        else {
            DC0(); if (m->type == 2 && !(t & FWD)) memset(pmv, 0, sizeof pmv);
            if (t & FWD) vector(m, b, 0, pmv[0]); if (t & BWD) vector(m, b, 1, pmv[1]);
            if (t & FWD || m->type == 2) motion(m, m->fwd, o, mx, my, pmv[0], 0); if (t & BWD) motion(m, m->bwd, o, mx, my, pmv[1], (t & FWD) != 0);
        }
        last = t & (FWD | BWD); cbp = t & INTRA ? 63 : 0; if (t & PAT) { v = look(b) >> 23; if (!vcbp[v].len) return; cbp = vcbp[v].v; b->pos += vcbp[v].len; }
        for (i = 0; i < 6; i++) if (cbp >> (5 - i) & 1) {
            const int st = i < 4 ? o->stride : o->stride / 2; u8 *d = i < 4 ? o->y + (my * 16 + (i >> 1) * 8) * st + mx * 16 + (i & 1) * 8 : (i == 4 ? o->cb : o->cr) + my * 8 * st + mx * 8;
            if (!block(m, b, t & INTRA, i < 4 ? 0 : i - 3, dc, qs, d, st)) return;
        }
    }
}
static void one_slice(void *x, int i) { Mpeg2 *m = x; Bits b = { m->job[i].p, 0, m->job[i].n }; slice(m, &b, m->job[i].row, m->out); }
static void serial(void (*fn)(void *, int), void *x, int n) { int i; for (i = 0; i < n; i++) fn(x, i); }
void (*m2_parallel)(void (*fn)(void *, int), void *x, int n) = serial;
const MFrame *m2_picture(Mpeg2 *m, const u8 *p, u32 n) {
    u32 i = 0, k; MFrame *o = 0; const MFrame *show = 0; int ok = 0; m->jobs = 0;
    while (i + 4 < n) {
        const u8 *z = p + i; if (z[0] || z[1] || z[2] != 1) { z = memchr(z + 1, 0, n - i - 1); if (!z) break; i = (u32)(z - p); continue; }
        for (k = i + 4; k + 2 < n; k++) { if (p[k + 2] > 1) { k += 2; continue; } if (!p[k] && !p[k + 1] && p[k + 2] == 1) break; } if (k + 2 >= n) k = n;
        { Bits b = { p + i + 4, 0, (k - i - 4) * 8 }; const int code = p[i + 3];
        if (code == 0xb3) { if (!sequence(m, &b)) return 0; }
        else if (code == 0 && m->have) {
            bits(&b, 10); m->type = (int)bits(&b, 3); ok = m->type == 1 || m->type == 2 && m->refs > 0 || m->type == 3 && m->refs > 1; if (!ok) return 0;
            if (m->type == 3) { for (k = 0; &m->f[k] == m->fwd || &m->f[k] == m->bwd; k++) { } o = &m->f[k]; k = i + 4; while (k + 3 < n && (p[k] || p[k + 1] || p[k + 2] != 1)) k++; }
            else { MFrame *old = m->bwd; for (k = 0; &m->f[k] == m->bwd; k++) { } if (old) { MFrame *x = m->fwd; o = x ? x : &m->f[k]; } else o = &m->f[0];
                /* a referencia nova ocupa o lugar da mais velha: exibe agora a anterior, que segue valendo como passado */
                m->fwd = old; m->bwd = o; show = old; if (m->refs < 2) m->refs++; k = i + 4; while (k + 3 < n && (p[k] || p[k + 1] || p[k + 2] != 1)) k++; }
        } else if (code == 0xb5) { if (bits(&b, 4) == 8) { int s, d; u32 v; for (s = 0; s < 2; s++) for (d = 0; d < 2; d++) m->fcode[s][d] = (int)bits(&b, 4); m->dcp = (int)bits(&b, 2); v = bits(&b, 10); /* estrutura(2) tff fpfd conc qtipo vlc alt */ m->nl = (int)(v >> 4 & 1); m->b15 = (int)(v >> 3 & 1); if (v >> 8 != 3 || !(v >> 6 & 1) || v >> 5 & 1 || v >> 2 & 1) ok = 0; } }
        else if (code >= 1 && code <= 0xaf && ok && o && code <= m->mh && m->jobs < 128) { m->job[m->jobs].p = b.p; m->job[m->jobs].n = b.end; m->job[m->jobs++].row = code - 1; } }
        i = k;
    }
    m->out = o; if (m->jobs) m2_parallel(one_slice, m, m->jobs);   /* cada fatia so le os quadros anteriores: podem ir em nucleos diferentes */
    return m->type == 3 && ok ? o : show;
}
const MFrame *m2_last(Mpeg2 *m) { return m->bwd; }
static s32 rv[256], gu[256], gv[256], bu[256], yy[256];
typedef struct { const MFrame *f; u32 *out; } Conv;
static void rows(void *q, int n) {                   /* 16 linhas */
    const MFrame *f = ((Conv *)q)->f; int x, y, i; const int end = n * 16 + 16 < f->h ? n * 16 + 16 : f->h;
    for (y = n * 16; y < end; y++) {
        const u8 *Y = f->y + y * f->stride, *U = f->cb + (y >> 1) * (f->stride / 2), *V = f->cr + (y >> 1) * (f->stride / 2); u32 *o = ((Conv *)q)->out + y * f->w;
        for (x = 0; x < f->w; x += 2, U++, V++) { const int r = rv[*V], g = gu[*U] + gv[*V], b = bu[*U]; for (i = 0; i < 2; i++) { const int l = yy[Y[x + i]]; o[x + i] = 0x80000000u | (u32)clip((l + r) >> 16) << 16 | (u32)clip((l + g) >> 16) << 8 | clip((l + b) >> 16); } }
    }
}
void m2_argb(const MFrame *f, u32 *out) {
    static int have; int i; Conv q = { f, out };
    if (!have) { have = 1; for (i = 0; i < 256; i++) { yy[i] = 76309 * (i - 16) + 32768; rv[i] = 104597 * (i - 128); gu[i] = -25675 * (i - 128); gv[i] = -53279 * (i - 128); bu[i] = 132201 * (i - 128); } }
    m2_parallel(rows, &q, (f->h + 15) / 16);
}

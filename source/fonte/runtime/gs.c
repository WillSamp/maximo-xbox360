/* GS em software: memoria de video de 4 MB, transferencia de imagens e desenho de primitivas. Referencia para a versao em GPU. */
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include "sistema.h"
#include "gfx.h"
#include "vuvec.h"
#include "fila.h"
#include "hd.h"
GsStats gs_stats; int gs_draw = 1, gs_trace;
static u8 *vm;                                       /* little-endian, no arranjo embaralhado do GS */

/* ---- enderecamento ---- */
static const u8 b32[4][8] = {{0,1,4,5,16,17,20,21},{2,3,6,7,18,19,22,23},{8,9,12,13,24,25,28,29},{10,11,14,15,26,27,30,31}};
static const u8 b16[8][4] = {{0,2,8,10},{1,3,9,11},{4,6,12,14},{5,7,13,15},{16,18,24,26},{17,19,25,27},{20,22,28,30},{21,23,29,31}};
static const u8 b16s[8][4] = {{0,2,16,18},{1,3,17,19},{8,10,24,26},{9,11,25,27},{4,6,20,22},{5,7,21,23},{12,14,28,30},{13,15,29,31}};
static const u8 c8a[4][16] = {{0,4,16,20,32,36,48,52,2,6,18,22,34,38,50,54},{8,12,24,28,40,44,56,60,10,14,26,30,42,46,58,62},
    {33,37,49,53,1,5,17,21,35,39,51,55,3,7,19,23},{41,45,57,61,9,13,25,29,43,47,59,63,11,15,27,31}};
static const u8 c4a[4][32] = {{0,8,32,40,64,72,96,104,2,10,34,42,66,74,98,106,4,12,36,44,68,76,100,108,6,14,38,46,70,78,102,110},
    {16,24,48,56,80,88,112,120,18,26,50,58,82,90,114,122,20,28,52,60,84,92,116,124,22,30,54,62,86,94,118,126},
    {65,73,97,105,1,9,33,41,67,75,99,107,3,11,35,43,69,77,101,109,5,13,37,45,71,79,103,111,7,15,39,47},
    {81,89,113,121,17,25,49,57,83,91,115,123,19,27,51,59,85,93,117,125,21,29,53,61,87,95,119,127,23,31,55,63}};
static u8 c32[8][8], c16[8][16], c8[16][16]; static u16 c4[16][32]; static int ready;
enum { CT32 = 0, CT24 = 1, CT16 = 2, CT16S = 10, T8 = 19, T4 = 20, T8H = 27, T4HL = 36, T4HH = 44, Z32 = 48, Z24 = 49, Z16 = 50, Z16S = 58 };

static void init(void) {
    vm = calloc(1, (4 << 20) + 16);
    static const u8 r32[8] = {0,1,4,5,8,9,12,13}, r16[16] = {0,2,8,10,16,18,24,26,1,3,9,11,17,19,25,27}; int x, y;
    for (y = 0; y < 8; y++) { for (x = 0; x < 8; x++) c32[y][x] = (y >> 1) * 16 + r32[x] + (y & 1) * 2; for (x = 0; x < 16; x++) c16[y][x] = (y >> 1) * 32 + r16[x] + (y & 1) * 4; }
    for (y = 0; y < 8; y++) {
        for (x = 0; x < 16; x++) c8[y][x] = y < 4 ? c8a[y][x] : y < 6 ? c8a[y - 2][x] + 63 : c8a[y - 6][x] + 65;
        for (x = 0; x < 32; x++) c4[y][x] = y < 4 ? c4a[y][x] : y < 6 ? c4a[y - 2][x] + 127 : c4a[y - 6][x] + 129;
    }
    for (y = 8; y < 16; y++) { for (x = 0; x < 16; x++) c8[y][x] = c8[y - 8][x] + 128; for (x = 0; x < 32; x++) c4[y][x] = c4[y - 8][x] + 256; }
    ready = 1;
}
static inline u32 a32(u32 bp, u32 bw, u32 x, u32 y, u32 z) { return (((bp + ((y >> 5) * bw + (x >> 6)) * 32 + (b32[y >> 3 & 3][x >> 3 & 7] ^ z)) << 6) + c32[y & 7][x & 7]) << 2 & 0x3fffff; }
static inline u32 a16(u32 bp, u32 bw, u32 x, u32 y, u32 z, int s) { return (((bp + ((y >> 6) * bw + (x >> 6)) * 32 + ((s ? b16s : b16)[y >> 3 & 7][x >> 4 & 3] ^ z)) << 7) + c16[y & 7][x & 15]) << 1 & 0x3fffff; }
static inline u32 a8(u32 bp, u32 bw, u32 x, u32 y) { return ((bp + ((y >> 6) * (bw >> 1) + (x >> 7)) * 32 + b32[y >> 4 & 3][x >> 4 & 7]) << 8) + c8[y & 15][x & 15] & 0x3fffff; }
static inline u32 a4(u32 bp, u32 bw, u32 x, u32 y) { return ((bp + ((y >> 7) * (bw >> 1) + (x >> 7)) * 32 + b16[y >> 4 & 7][x >> 5 & 3]) << 9) + c4[y & 15][x & 31] & 0x7fffff; }
static inline u32 g32(u32 a) { u32 v; memcpy(&v, vm + a, 4); return LE32(v); }
static inline void p32(u32 a, u32 v) { v = LE32(v); memcpy(vm + a, &v, 4); }
static inline u32 g16(u32 a) { u16 v; memcpy(&v, vm + a, 2); return LE16(v); }
static inline void p16(u32 a, u32 x) { u16 v = (u16)x; v = LE16(v); memcpy(vm + a, &v, 2); }

static u32 get(u32 bp, u32 bw, u32 psm, u32 x, u32 y) {   /* valor cru do pixel */
    u32 a;
    switch (psm) {
    case CT32: return g32(a32(bp, bw, x, y, 0)); case CT24: return g32(a32(bp, bw, x, y, 0)) & 0xffffff;
    case CT16: return g16(a16(bp, bw, x, y, 0, 0)); case CT16S: return g16(a16(bp, bw, x, y, 0, 1));
    case T8: return vm[a8(bp, bw, x, y)]; case T4: a = a4(bp, bw, x, y); return vm[a >> 1] >> (a & 1) * 4 & 15;
    case T8H: return vm[a32(bp, bw, x, y, 0) + 3]; case T4HL: return vm[a32(bp, bw, x, y, 0) + 3] & 15; case T4HH: return vm[a32(bp, bw, x, y, 0) + 3] >> 4;
    case Z32: return g32(a32(bp, bw, x, y, 24)); case Z24: return g32(a32(bp, bw, x, y, 24)) & 0xffffff;
    case Z16: return g16(a16(bp, bw, x, y, 24, 0)); case Z16S: return g16(a16(bp, bw, x, y, 24, 1));
    }
    return 0;
}
static void put(u32 bp, u32 bw, u32 psm, u32 x, u32 y, u32 v) {
    u32 a;
    switch (psm) {
    case CT32: p32(a32(bp, bw, x, y, 0), v); break; case CT24: a = a32(bp, bw, x, y, 0); p32(a, (g32(a) & 0xff000000u) | (v & 0xffffff)); break;
    case CT16: p16(a16(bp, bw, x, y, 0, 0), v); break; case CT16S: p16(a16(bp, bw, x, y, 0, 1), v); break;
    case T8: vm[a8(bp, bw, x, y)] = (u8)v; break;
    case T4: a = a4(bp, bw, x, y); vm[a >> 1] = a & 1 ? (vm[a >> 1] & 15) | (v & 15) << 4 : (vm[a >> 1] & 0xf0) | (v & 15); break;
    case T8H: vm[a32(bp, bw, x, y, 0) + 3] = (u8)v; break;
    case T4HL: a = a32(bp, bw, x, y, 0) + 3; vm[a] = (vm[a] & 0xf0) | (v & 15); break; case T4HH: a = a32(bp, bw, x, y, 0) + 3; vm[a] = (vm[a] & 15) | (v & 15) << 4; break;
    case Z32: p32(a32(bp, bw, x, y, 24), v); break; case Z24: a = a32(bp, bw, x, y, 24); p32(a, (g32(a) & 0xff000000u) | (v & 0xffffff)); break;
    case Z16: p16(a16(bp, bw, x, y, 24, 0), v); break; case Z16S: p16(a16(bp, bw, x, y, 24, 1), v); break;
    }
}

/* ---- estado ---- */
static u64 R[256]; static u32 clut[512] __attribute__((aligned(16))); static u32 prim; static float cur_q = 1, st_q = 1; static u32 fogv;
#define HOLD(t) __asm__ volatile("" : "+m"(t))        /* tudo gravado antes de ler: uma espera do Xenon em vez de uma por numero */
typedef struct { float x, y, s, t, q, u, v, r, g, b, a, f; double z; u32 argb; } Vtx;
static Vtx vq[3] __attribute__((aligned(16))); static int nv;   /* 64 bytes cada; x y s t sao lidos de uma vez em smoke_triangle */
static struct { u32 x, y, w, h, sx, sy, dbp, dbw, dpsm, on; u32 acc, nacc; } tx;

static int touches_pending(u32 bp, u32 bw, u32 psm, u32 x0, u32 y0, u32 w, u32 h); static void apply_area(u32 bp, u32 bw, u32 psm, u32 w, u32 h); static void upload_begin(void); static void image_gather(const u8 *p, u32 n); static void state_changed(void); 
#define bw0(t) 1
static u32 expand16(u32 v) { u64 ta = R[0x3b]; u32 a = v >> 15 ? (u32)(ta >> 32) & 255 : ((ta >> 15 & 1) && !(v & 0x7fff)) ? 0 : (u32)ta & 255;
    return (v & 31) << 3 | (v >> 5 & 31) << 11 | (v >> 10 & 31) << 19 | a << 24; }
/* Paletas: o jogo recarrega as mesmas o tempo todo. clut_from[g] diz de onde vieram as 16 cores do grupo g (0: nao se sabe); clut_ver muda quando alguma cor muda. */
static u64 clut_from[32]; static u32 clut_ver = 1, clut_skips, clut_loads; static u64 clut_source(u32 bp, u32 psm, u32 n); static u64 clut_hash(u32 csa, u32 n);
static struct { u32 ver; u64 h; } had[32][2];        /* resumo das cores a partir do grupo g, 16 ou 256 */
enum { PALS = 256 }; static struct { u64 from, h, ta; u32 n, c[256] __attribute__((aligned(16))); } pals[PALS];   /* paletas ja lidas, pela origem */
static u32 expand24(u32 v) { u64 ta = R[0x3b]; return (v & 0xffffff) | (((ta >> 15 & 1) && !(v & 0xffffff)) ? 0 : ((u32)ta & 255) << 24); }
static void load_colors(u32 cbp, u32 cpsm, u32 csm, u32 csa, u32 n) {
    u32 i; for (i = 0; i < n; i++) {
        u32 x, y, bw = 1, v;
        if (csm) { x = ((u32)(R[0x1c] >> 6) & 63) * 16 + i; y = (u32)(R[0x1c] >> 12) & 0x3ff; bw = (u32)R[0x1c] & 63; }
        else if (n == 256) { u32 k = (i & ~0x18u) | (i & 8) << 1 | (i & 16) >> 1; x = k & 15; y = k >> 4; } else { x = i & 7; y = i >> 3; }
        v = get(cbp, bw, cpsm, x, y); clut[(csa * 16 + i) & 511] = cpsm == CT32 ? v : cpsm == CT24 ? expand24(v) : expand16(v);
    }
}
static void load_clut(u64 t) {
    u32 psm = t >> 20 & 63, cbp = t >> 37 & 0x3fff, cpsm = t >> 51 & 15, csm = t >> 55 & 1, csa = t >> 56 & 31, cld = t >> 61 & 7, n, i;
    if (gs_mode && touches_pending(cbp, bw0(t), cpsm, 0, 0, 16, 16)) apply_area(cbp, bw0(t), cpsm, 16, 16);
    if (!cld || !(psm == T8 || psm == T4 || psm == T8H || psm == T4HL || psm == T4HH)) return;
    n = psm == T8 || psm == T8H ? 256 : 16;
    if (gs_mode && !csm) {
        const u64 from = clut_source(cbp, cpsm, n); u32 g; for (g = 0; g < n / 16; g++) if (clut_from[(csa + g) & 31] != from + g) break;
        if (g == n / 16) { clut_skips++; return; }
        for (g = 0; g < n / 16; g++) clut_from[(csa + g) & 31] = from + g;
        if (csa + n / 16 <= 32) {
            const u32 at0 = (u32)(from >> 8 ^ from >> 40) & (PALS / 4 - 1), k = n == 256; u32 at = at0 * 4; static u8 vez[PALS / 4]; clut_loads++; clut_ver++;   /* quatro lugares para cada posicao: com um so, metade das paletas de um quadro se expulsava */
            for (g = 0; g < 4 && (pals[at + g].from != from || pals[at + g].n != n || pals[at + g].ta != R[0x3b]); g++); at += g < 4 ? g : vez[at0]++ & 3;
            if (pals[at].from != from || pals[at].n != n || pals[at].ta != R[0x3b]) { load_colors(cbp, cpsm, csm, csa, n); pals[at].from = from; pals[at].n = n; pals[at].ta = R[0x3b]; pals[at].h = clut_hash(csa * 16, n); memcpy(pals[at].c, clut + csa * 16, n * 4); }
            else { memcpy(clut + csa * 16, pals[at].c, n * 4); had[csa][k].ver = clut_ver; had[csa][k].h = pals[at].h; }
            return;
        }
    } else for (i = 0; i < n / 16; i++) clut_from[(csa + i) & 31] = 0;
    clut_loads++; clut_ver++; load_colors(cbp, cpsm, csm, csa, n);
}
static inline int wrap(int v, int size, u32 mode, int lo, int hi) {
    switch (mode) { case 0: return v & (size - 1); case 1: return v < 0 ? 0 : v >= size ? size - 1 : v; case 2: return v < lo ? lo : v > hi ? hi : v; default: return (v & lo) | hi; }
}
typedef struct { u32 bp, bw, psm, csa, wms, wmt; int w, h, minu, maxu, minv, maxv; } Tex;
static inline u32 texel(const Tex *t, int u, int v) {
    u32 p; u = wrap(u, t->w, t->wms, t->minu, t->maxu); v = wrap(v, t->h, t->wmt, t->minv, t->maxv); p = get(t->bp, t->bw, t->psm, (u32)u, (u32)v);
    switch (t->psm) { case CT32: case Z32: return p; case CT24: case Z24: return expand24(p); case CT16: case CT16S: case Z16: case Z16S: return expand16(p); }
    return clut[(t->csa + p) & 511];
}

typedef struct { u32 fbp, fbw, fpsm, fbmsk, zbp, zpsm, zmsk, at, atst, aref, afail, date, datm, zte, ztst, tme, fge, abe, fst, tfx, tcc, linear, fba, colclamp; u64 alpha; Tex t; int x0, y0, x1, y1; float ox, oy; } Draw;
static void setup(Draw *d) {
    int c = prim >> 9 & 1; u64 fr = R[0x4c + c], z = R[0x4e + c], te = R[0x47 + c], sc = R[0x40 + c], t0 = R[6 + c], cp = R[8 + c], t1 = R[0x14 + c];
    d->fbp = ((u32)fr & 511) * 32; d->fbw = fr >> 16 & 63; d->fpsm = fr >> 24 & 63; d->fbmsk = (u32)(fr >> 32);
    d->zbp = ((u32)z & 511) * 32; d->zpsm = (z >> 24 & 15) | 48; d->zmsk = z >> 32 & 1;
    d->at = te & 1; d->atst = te >> 1 & 7; d->aref = te >> 4 & 255; d->afail = te >> 12 & 3; d->date = te >> 14 & 1; d->datm = te >> 15 & 1; d->zte = te >> 16 & 1; d->ztst = te >> 17 & 3;
    d->x0 = sc & 0x7ff; d->x1 = sc >> 16 & 0x7ff; d->y0 = sc >> 32 & 0x7ff; d->y1 = sc >> 48 & 0x7ff;
    d->ox = (float)(R[0x18 + c] & 0xffff) / 16; d->oy = (float)(R[0x18 + c] >> 32 & 0xffff) / 16;
    d->tme = prim >> 4 & 1; d->fge = prim >> 5 & 1; d->abe = prim >> 6 & 1; d->fst = prim >> 8 & 1; d->alpha = R[0x42 + c]; d->fba = R[0x4a + c] & 1; d->colclamp = R[0x46] & 1;
    d->t.bp = t0 & 0x3fff; d->t.bw = t0 >> 14 & 63; d->t.psm = t0 >> 20 & 63; d->t.w = 1 << (t0 >> 26 & 15); d->t.h = 1 << (t0 >> 30 & 15); d->tcc = t0 >> 34 & 1; d->tfx = t0 >> 35 & 3; d->t.csa = (t0 >> 56 & 31) * 16;
    d->t.wms = cp & 3; d->t.wmt = cp >> 2 & 3; d->t.minu = cp >> 4 & 0x3ff; d->t.maxu = cp >> 14 & 0x3ff; d->t.minv = cp >> 24 & 0x3ff; d->t.maxv = cp >> 34 & 0x3ff; d->linear = t1 >> 5 & 1;
}
static inline int clampi(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static void pixel(const Draw *d, int x, int y, double z, float u, float v, float r, float g, float b, float a, float f) {
    int c[4], i, fbw = 1, fba = 1, zbw = !d->zmsk; u32 zi, dst = 0, out, mask = d->fbmsk;
    c[0] = clampi((int)r); c[1] = clampi((int)g); c[2] = clampi((int)b); c[3] = clampi((int)a);
    if (d->tme) {
        int t[4];
        if (d->linear) {
            int fu, fv, iu, iv; u32 p[4]; u -= 0.5f; v -= 0.5f; iu = (int)floorf(u); iv = (int)floorf(v); fu = (int)((u - iu) * 16); fv = (int)((v - iv) * 16);
            p[0] = texel(&d->t, iu, iv); p[1] = texel(&d->t, iu + 1, iv); p[2] = texel(&d->t, iu, iv + 1); p[3] = texel(&d->t, iu + 1, iv + 1);
            for (i = 0; i < 4; i++) t[i] = ((int)(p[0] >> i * 8 & 255) * (16 - fu) * (16 - fv) + (int)(p[1] >> i * 8 & 255) * fu * (16 - fv) + (int)(p[2] >> i * 8 & 255) * (16 - fu) * fv + (int)(p[3] >> i * 8 & 255) * fu * fv) >> 8;
        } else { u32 p = texel(&d->t, (int)floorf(u), (int)floorf(v)); for (i = 0; i < 4; i++) t[i] = p >> i * 8 & 255; }
        switch (d->tfx) {
        case 0: for (i = 0; i < 3; i++) c[i] = clampi(t[i] * c[i] >> 7); if (d->tcc) c[3] = clampi(t[3] * c[3] >> 7); break;
        case 1: for (i = 0; i < 3; i++) c[i] = t[i]; if (d->tcc) c[3] = t[3]; break;
        default: { int k = c[3]; for (i = 0; i < 3; i++) c[i] = clampi((t[i] * c[i] >> 7) + k); if (d->tcc) c[3] = d->tfx == 2 ? clampi(t[3] + k) : t[3]; }
        }
    }
    if (d->fge) { int k = clampi((int)f); for (i = 0; i < 3; i++) { int fc = (int)(R[0x3d] >> i * 8 & 255); c[i] = (c[i] * k + fc * (256 - k)) >> 8; c[i] = clampi(c[i]); } }
    if (d->at) {
        int ok, A = c[3], ref = (int)d->aref;
        switch (d->atst) { case 0: ok = 0; break; case 1: ok = 1; break; case 2: ok = A < ref; break; case 3: ok = A <= ref; break; case 4: ok = A == ref; break; case 5: ok = A >= ref; break; case 6: ok = A > ref; break; default: ok = A != ref; }
        if (!ok) { if (d->afail == 0) return; if (d->afail == 1) zbw = 0; else if (d->afail == 2) fbw = 0; else { zbw = 0; fba = 0; } }
    }
    zi = z <= 0 ? 0 : z >= 4294967295.0 ? 0xffffffffu : (u32)z;
    if (d->zpsm == Z24) { if (zi > 0xffffff) zi = 0xffffff; } else if (d->zpsm == Z16 || d->zpsm == Z16S) { if (zi > 0xffff) zi = 0xffff; }
    if (d->zte && d->ztst != 1) { u32 old; if (!d->ztst) return; old = get(d->zbp, d->fbw, d->zpsm, (u32)x, (u32)y); if (d->ztst == 2 ? zi < old : zi <= old) return; }
    if (!d->zte) zbw = 0;
    dst = get(d->fbp, d->fbw, d->fpsm, (u32)x, (u32)y);
    { u32 full = d->fpsm == CT16 || d->fpsm == CT16S ? (dst & 31) << 3 | (dst >> 5 & 31) << 11 | (dst >> 10 & 31) << 19 | (dst >> 15) << 31 : d->fpsm == CT24 ? dst | 0x80000000u : dst;
      if (d->date && d->fpsm != CT24 && (full >> 31) != d->datm) return;
      if (d->abe && !(R[0x49] & 1 && !(c[3] & 128))) {
          u32 A = d->alpha & 3, B = d->alpha >> 2 & 3, C = d->alpha >> 4 & 3, D = d->alpha >> 6 & 3; int fix = (int)(d->alpha >> 32 & 255), k = C == 0 ? c[3] : C == 1 ? (int)(full >> 24) : fix;
          for (i = 0; i < 3; i++) { int s = c[i], q = (int)(full >> i * 8 & 255), va = A == 0 ? s : A == 1 ? q : 0, vb = B == 0 ? s : B == 1 ? q : 0, vd = D == 0 ? s : D == 1 ? q : 0; int o = ((va - vb) * k >> 7) + vd; c[i] = d->colclamp ? clampi(o) : o & 255; }
      } }
    if (d->fba) c[3] |= 128;
    if (zbw) put(d->zbp, d->fbw, d->zpsm, (u32)x, (u32)y, zi);
    if (!fbw) return;
    if (!fba) mask |= 0xff000000u;
    if (d->fpsm == CT16 || d->fpsm == CT16S) { out = (u32)c[0] >> 3 | (u32)(c[1] >> 3) << 5 | (u32)(c[2] >> 3) << 10 | (u32)(c[3] >> 7) << 15; mask = (mask >> 3 & 31) | (mask >> 11 & 31) << 5 | (mask >> 19 & 31) << 10 | (mask >> 31) << 15; }
    else out = (u32)c[0] | (u32)c[1] << 8 | (u32)c[2] << 16 | (u32)c[3] << 24;
    put(d->fbp, d->fbw, d->fpsm, (u32)x, (u32)y, (out & ~mask) | (dst & mask)); gs_stats.pixels++;
}
static int imax(int a, int b) { return a > b ? a : b; }
static int imin(int a, int b) { return a < b ? a : b; }
static void sprite(const Draw *d, const Vtx *a, const Vtx *b) {
    float x0 = a->x - d->ox, y0 = a->y - d->oy, x1 = b->x - d->ox, y1 = b->y - d->oy, u0, v0, u1, v1, du, dv; int x, y, xs, xe, ys, ye;
    if (d->fst) { u0 = a->u; v0 = a->v; u1 = b->u; v1 = b->v; } else { float qa = b->q ? b->q : 1; u0 = a->s / qa * d->t.w; v0 = a->t / qa * d->t.h; u1 = b->s / qa * d->t.w; v1 = b->t / qa * d->t.h; }
    if (x0 > x1) { float t = x0; x0 = x1; x1 = t; t = u0; u0 = u1; u1 = t; } if (y0 > y1) { float t = y0; y0 = y1; y1 = t; t = v0; v0 = v1; v1 = t; }
    if (x1 <= x0 || y1 <= y0) return;
    du = (u1 - u0) / (x1 - x0); dv = (v1 - v0) / (y1 - y0);
    xs = imax((int)ceilf(x0), d->x0); xe = imin((int)ceilf(x1) - 1, d->x1); ys = imax((int)ceilf(y0), d->y0); ye = imin((int)ceilf(y1) - 1, d->y1);
    for (y = ys; y <= ye; y++) for (x = xs; x <= xe; x++) pixel(d, x, y, b->z, u0 + (x - x0) * du, v0 + (y - y0) * dv, b->r, b->g, b->b, b->a, b->f);
}
static void triangle(const Draw *d, const Vtx *v0, const Vtx *v1, const Vtx *v2) {
    float x0 = v0->x - d->ox, y0 = v0->y - d->oy, x1 = v1->x - d->ox, y1 = v1->y - d->oy, x2 = v2->x - d->ox, y2 = v2->y - d->oy, area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0), inv; int x, y, xs, xe, ys, ye, flat = !(prim >> 3 & 1);
    if (area == 0 || area != area) return;
    if (area < 0) { const Vtx *t = v1; float k; v1 = v2; v2 = t; k = x1; x1 = x2; x2 = k; k = y1; y1 = y2; y2 = k; area = -area; }
    inv = 1 / area;
    xs = imax((int)ceilf(fminf(x0, fminf(x1, x2))), d->x0); xe = imin((int)floorf(fmaxf(x0, fmaxf(x1, x2))), d->x1); ys = imax((int)ceilf(fminf(y0, fminf(y1, y2))), d->y0); ye = imin((int)floorf(fmaxf(y0, fmaxf(y1, y2))), d->y1);
#define EDGE(ax, ay, bx, by) (((bx) - (ax)) * (py - (ay)) - ((by) - (ay)) * (px - (ax)))
#define INSIDE(w, ax, ay, bx, by) ((w) > 0 || ((w) == 0 && ((by) < (ay) || ((by) == (ay) && (bx) > (ax)))))
    for (y = ys; y <= ye; y++) for (x = xs; x <= xe; x++) {
        float px = (float)x, py = (float)y, w0 = EDGE(x1, y1, x2, y2), w1 = EDGE(x2, y2, x0, y0), w2 = EDGE(x0, y0, x1, y1), u = 0, v = 0; const Vtx *c = &vq[2];
        if (!INSIDE(w0, x1, y1, x2, y2) || !INSIDE(w1, x2, y2, x0, y0) || !INSIDE(w2, x0, y0, x1, y1)) continue;
        w0 *= inv; w1 *= inv; w2 *= inv;
#define MIX(k) (v0->k + (v1->k - v0->k) * w1 + (v2->k - v0->k) * w2)   /* exato quando os tres valores sao iguais */
        if (d->tme) { if (d->fst) { u = MIX(u); v = MIX(v); } else { float q = MIX(q); if (q == 0) q = 1; u = MIX(s) / q * d->t.w; v = MIX(t) / q * d->t.h; } }
        pixel(d, x, y, v0->z + (v1->z - v0->z) * (double)w1 + (v2->z - v0->z) * (double)w2, u, v, flat ? c->r : MIX(r), flat ? c->g : MIX(g), flat ? c->b : MIX(b), flat ? c->a : MIX(a), MIX(f));
    }
}
static void line(const Draw *d, const Vtx *a, const Vtx *b) {
    float dx = b->x - a->x, dy = b->y - a->y; int n = (int)ceilf(fmaxf(fabsf(dx), fabsf(dy))), i; if (n > 4096) return; if (!n) n = 1;
    for (i = 0; i < n; i++) { float k = (float)i / n; int x = (int)floorf(a->x + dx * k - d->ox + 0.5f), y = (int)floorf(a->y + dy * k - d->oy + 0.5f);
        if (x >= d->x0 && x <= d->x1 && y >= d->y0 && y <= d->y1) pixel(d, x, y, a->z + (b->z - a->z) * k, a->u, a->v, a->r + (b->r - a->r) * k, a->g + (b->g - a->g) * k, a->b + (b->b - a->b) * k, a->a + (b->a - a->a) * k, a->f); }
}

/* ---- modo de lotes: texturas identificadas pelo conteudo, desenho entregue a plataforma ---- */
int gs_mode; GfxStats gfx_stats;
static u64 tag[16384];   /* conteudo de cada bloco de 256 bytes */
typedef struct { u32 bp, bw, psm, x, y, w, h, n; u8 *data, *raw; u32 cap, id; u64 soma; } Upload;
enum { UPS = 128 }; static Upload up[UPS]; static int nup; static Upload cur_up;
/* Estado que os lotes ainda nao sabem desenhar: conta, e registra a primeira vez de cada um. */
static void odd(int where) { static int seen_at[32], n; int i; gfx_stats.odd++; for (i = 0; i < n; i++) if (seen_at[i] == where) return; if (n < 32) { seen_at[n++] = where; printf("LOTES: caso novo na linha %d, vblank %u, prim %03x, FRAME %08x%08x, TEST %08x, ALPHA %08x%08x, TEX0 %08x%08x\n", where, hw_stats.vblanks, prim, (u32)(R[0x4c + (prim >> 9 & 1)] >> 32), (u32)R[0x4c + (prim >> 9 & 1)], (u32)R[0x47 + (prim >> 9 & 1)], (u32)(R[0x42 + (prim >> 9 & 1)] >> 32), (u32)R[0x42 + (prim >> 9 & 1)], (u32)(R[6 + (prim >> 9 & 1)] >> 32), (u32)R[6 + (prim >> 9 & 1)]); } }
static u64 mix64(u64 a, u64 b) { a = (a ^ b) * 0x9e3779b97f4a7c15ull; return a ^ a >> 29; }
static u32 block_of(u32 bp, u32 bw, u32 psm, u32 x, u32 y) {
    switch (psm) {
    case CT16: return a16(bp, bw, x, y, 0, 0) >> 8; case CT16S: return a16(bp, bw, x, y, 0, 1) >> 8; case T8: return a8(bp, bw, x, y) >> 8; case T4: return a4(bp, bw, x, y) >> 9;
    case Z32: case Z24: return a32(bp, bw, x, y, 24) >> 8; case Z16: return a16(bp, bw, x, y, 24, 0) >> 8; case Z16S: return a16(bp, bw, x, y, 24, 1) >> 8;
    } return a32(bp, bw, x, y, 0) >> 8;
}
static void block_size(u32 psm, u32 *w, u32 *h) { *w = psm == T4 ? 32 : psm == T8 || psm == CT16 || psm == CT16S || psm == Z16 || psm == Z16S ? 16 : 8; *h = psm == T4 || psm == T8 ? 16 : 8; }
static u32 psm_bits(u32 psm) { switch (psm) { case CT32: case Z32: return 32; case CT24: case Z24: return 24; case CT16: case CT16S: case Z16: case Z16S: return 16; case T8: case T8H: return 8; } return 4; }
/* Envios em espera, controlados por bloco de 256 bytes; cada envio tem um numero crescente. Bloco b: last[b] = ultimo envio que o toca; cover[b] = ultimo que o
 * cobre por inteiro (os anteriores nao importam mais); done[b] = ate onde a memoria ja esta em dia. So se grava o que alguem vai ler. */
static u32 last[16384], cover[16384], done[16384], up_id;
static u32 tag_ver = 1, page_ver[512];              /* page_ver[b >> 5]: quando algum resumo dessa pagina mudou */
static inline void tag_set(u32 b, u64 v) { if (tag[b] != v) { tag[b] = v; page_ver[b >> 5] = ++tag_ver; } }
static int whole(const Upload *u) {                  /* cobre por inteiro todos os blocos em que toca */
    u32 bx, by; if (u->psm == CT24 || u->psm == Z24 || u->psm == T8H || u->psm == T4HL || u->psm == T4HH) return 0;
    block_size(u->psm, &bx, &by); return !(u->x % bx | u->y % by | u->w % bx | u->h % by);
}
/* Os blocos de uma area, na ordem de EACH_BLOCK: sao sempre as mesmas areas, e a conta de cada bloco custa mais que ler o numero pronto. */
static struct { u64 a, b; u32 n; u16 *l; } areas[512];
static const u16 *blocos(u32 bp, u32 bw, u32 psm, u32 x0, u32 y0, u32 w, u32 h, u32 *n) {
    const u64 a = (u64)bp | (u64)bw << 14 | (u64)psm << 20 | (u64)w << 26 | (u64)h << 40, b = (u64)x0 | (u64)y0 << 16 | 1ull << 63; const u32 at = (u32)((a ^ a >> 9 ^ a >> 23 ^ a >> 37 ^ b ^ b >> 13) & 511); u32 bx, by, x, y, k = 0; u16 *l;
    if (areas[at].a == a && areas[at].b == b) { *n = areas[at].n; return areas[at].l; }
    block_size(psm, &bx, &by); { const u32 xi = x0 - x0 % bx, yi = y0 - y0 % by, q = ((x0 + w - xi + bx - 1) / bx) * ((y0 + h - yi + by - 1) / by); free(areas[at].l); areas[at].b = 0; areas[at].l = l = malloc(q * 2 + 2); if (!l) return 0;
        for (y = yi; y < y0 + h; y += by) for (x = xi; x < x0 + w; x += bx) l[k++] = (u16)(block_of(bp, bw, psm, x, y) & 16383); }
    areas[at].a = a; areas[at].b = b; *n = areas[at].n = k; return l;
}
/* A parte do envio que cai no bloco b, que comeca em (x0, y0). */
static void write_block(const Upload *u, u32 b, u32 x0, u32 y0, u32 bx, u32 by) {
    const u32 bits = psm_bits(u->psm); u32 x, y; const u32 ox = x0 - u->x, oy = y0 - u->y; u8 *q = vm + b * 256;
    if (x0 >= u->x && y0 >= u->y && x0 + bx <= u->x + u->w && y0 + by <= u->y + u->h) {
        if (u->psm == T8) { for (y = 0; y < 16; y++) { const u8 *p = u->data + (oy + y) * u->w + ox, *t = c8[y]; for (x = 0; x < 16; x++) q[t[x]] = p[x]; } return; }
        if (u->psm == CT32) { for (y = 0; y < 8; y++) { const u8 *p = u->data + ((oy + y) * u->w + ox) * 4; for (x = 0; x < 8; x++) memcpy(q + c32[y][x] * 4, p + x * 4, 4); } return; }
        if (u->psm == T4 && !(u->w & 1)) {
            memset(q, 0, 256);
            for (y = 0; y < 16; y++) { const u8 *p = u->data + ((oy + y) * u->w + ox) / 2; const u16 *t = c4[y]; for (x = 0; x < 32; x += 2, p++) { const u32 a = t[x], c = t[x + 1]; q[a >> 1] |= (u8)((*p & 15) << (a & 1) * 4); q[c >> 1] |= (u8)((*p >> 4) << (c & 1) * 4); } }
            return;
        }
    }
    for (y = y0 > u->y ? y0 : u->y; y < y0 + by && y < u->y + u->h; y++) for (x = x0 > u->x ? x0 : u->x; x < x0 + bx && x < u->x + u->w; x++) {
        const u32 k = (y - u->y) * u->w + x - u->x; const u8 *p = u->data + (bits == 4 ? k >> 1 : k * (bits >> 3)); u32 v = p[0];
        if (bits == 4) v = k & 1 ? v >> 4 : v & 15; else if (bits > 8) { v |= p[1] << 8; if (bits > 16) v |= p[2] << 16; if (bits > 24) v |= (u32)p[3] << 24; }
        put(u->bp, u->bw, u->psm, x, y, v);
    }
}
#define EACH_BLOCK(U, B) for (y = (U)->y - (U)->y % by; y < (U)->y + (U)->h; y += by) for (x = (U)->x - (U)->x % bx; x < (U)->x + (U)->w; x += bx) { u32 B = block_of((U)->bp, (U)->bw, (U)->psm, x, y) & 16383;
/* want: so os blocos marcados; 0: todos. */
static void write_live(const Upload *u, const u8 *want) {
    u32 bx, by, x, y; block_size(u->psm, &bx, &by);
    EACH_BLOCK(u, b) if ((!want || want[b]) && u->id > done[b] && u->id >= cover[b]) { write_block(u, b, x, y, bx, by); gfx_stats.applied++; } }
}
static void apply_area(u32 bp, u32 bw, u32 psm, u32 w, u32 h) {
    static u8 want[16384]; const Upload area = { bp, bw, psm, 0, 0, w, h }; int i; u32 x, y, bx, by;
    block_size(psm, &bx, &by); EACH_BLOCK(&area, b) want[b] = 1; }
    for (i = 0; i < nup; i++) write_live(&up[i], want);
    EACH_BLOCK(&area, b) want[b] = 0; done[b] = last[b] > done[b] ? last[b] : done[b]; }
}
static int touches_pending(u32 bp, u32 bw, u32 psm, u32 x0, u32 y0, u32 w, u32 h) {
    u32 bx, by, x, y; if (!nup) return 0; block_size(psm, &bx, &by);
    for (y = y0; y < y0 + h; y += by) for (x = x0; x < x0 + w; x += bx) { const u32 b = block_of(bp, bw, psm, x, y) & 16383; if (last[b] > done[b]) return 1; }
    return 0;
}
static void upload_begin(void) {
    cur_up.bp = tx.dbp; cur_up.bw = tx.dbw; cur_up.psm = tx.dpsm; cur_up.x = tx.sx; cur_up.y = tx.sy; cur_up.w = tx.w; cur_up.h = tx.h; cur_up.n = 0;
}
static void target_covered(u32 bp);
/* Resumo de 128 em 128 bytes com soma, giro e xor lado a lado (870 KB de texturas por quadro; sem multiplicar: o Xenia pula vmladduhm). Devolve quanto leu. */
u32 gs_hash(const u8 *p, u32 n, u64 *h) {
    u32 k = 0, i; u64 o[8] __attribute__((aligned(16)));
#ifdef __ALTIVEC__
    typedef __vector unsigned int H; const H m = { 0x9e3779b9, 0x85ebca6b, 0xc2b327d5, 0x1657d6e9 }, r = vec_splat_u32(7); H a = m, b = vec_sld(m, m, 2), c = vec_sld(m, m, 4), d = vec_sld(m, m, 6);
#define MIX_(x, q) x = vec_xor(x, vec_ld(q, (const unsigned int *)(p + k))); x = vec_rl(vec_add(x, m), r); x = vec_sld(x, x, 5)
#define PUT_(x, q) vec_st(x, q, (unsigned int *)o)
#else
    typedef __m128i H; const H m = _mm_set_epi32(0x1657d6e9, (int)0xc2b327d5, (int)0x85ebca6b, (int)0x9e3779b9); H a = m, b = _mm_srli_si128(m, 2), c = _mm_srli_si128(m, 4), d = _mm_srli_si128(m, 6);
#define MIX_(x, q) x = _mm_add_epi32(_mm_xor_si128(x, _mm_loadu_si128((const __m128i *)(p + k + (q)))), m); x = _mm_or_si128(_mm_slli_epi32(x, 7), _mm_srli_epi32(x, 25)); x = _mm_or_si128(_mm_slli_si128(x, 5), _mm_srli_si128(x, 11))
#define PUT_(x, q) _mm_store_si128((__m128i *)((u8 *)o + (q)), x)
#endif
    if (((size_t)p & 15) || n < 128) return 0;
    for (; k + 128 <= n; k += 128) { line_ahead(p + k + 1024); MIX_(a, 0); MIX_(b, 16); MIX_(c, 32); MIX_(d, 48); MIX_(a, 64); MIX_(b, 80); MIX_(c, 96); MIX_(d, 112); }
    PUT_(a, 0); PUT_(b, 16); PUT_(c, 32); PUT_(d, 48); for (i = 0; i < 8; i++) *h = mix64(*h, o[i]);
    return k;
}
static void upload_room(u32 total) { if (cur_up.cap < total + 16) { cur_up.cap = total + 16; free(cur_up.raw); cur_up.raw = malloc(cur_up.cap + 16); cur_up.data = cur_up.raw + (16 - ((size_t)cur_up.raw & 15)); } }   /* so cresce no comeco de uma imagem */
enum { SOBRAS = 64 }; static Upload sobra[SOBRAS]; static u64 sobra_h[SOBRAS];
static void upload_end(const u8 *src) {   /* src: a imagem inteira, ainda onde o jogo a pos; 0: ja esta em cur_up */
    u32 bx, by, x, y, i = 0, k, nb; static u32 vez; u64 h = cur_up.n; const u8 *p = src ? src : cur_up.data; const u16 *lb; int small = cur_up.n <= 1024, partial = cur_up.psm == CT24 || cur_up.psm == T8H || cur_up.psm == T4HL || cur_up.psm == T4HH; Upload t;
    k = gs_hash(p, cur_up.n, &h); for (; k + 8 <= cur_up.n; k += 8) { u64 v; memcpy(&v, p + k, 8); h = mix64(h, v); }
    gfx_stats.uploads++; target_covered(cur_up.bp); block_size(cur_up.psm, &bx, &by);
    cur_up.id = ++up_id; const int all = whole(&cur_up);
    cur_up.soma = h; if (small) {                       /* paletas: gravadas ja; o que estava em espera nesses blocos vai antes */
        static u8 want[16384]; u8 *const d0 = cur_up.data; cur_up.data = (u8 *)p;
        if (!all) { EACH_BLOCK(&cur_up, b) want[b] = last[b] > done[b]; i |= want[b]; } if (i) for (k = 0; k < (u32)nup; k++) write_live(&up[k], want); i = 0; }
        EACH_BLOCK(&cur_up, b) want[b] = 0; write_block(&cur_up, b, x, y, bx, by); done[b] = up_id; }
        cur_up.data = d0;
    }
    if ((lb = blocos(cur_up.bp, cur_up.bw, cur_up.psm, cur_up.x, cur_up.y, cur_up.w, cur_up.h, &nb))) for (; i < nb; i++) { const u32 b = lb[i]; tag_set(b, partial ? mix64(tag[b], h + i) : mix64(h, i + 1)); if (!small) { last[b] = up_id; if (all) cover[b] = up_id; } }
    else EACH_BLOCK(&cur_up, b) tag_set(b, partial ? mix64(tag[b], h + i) : mix64(h, i + 1)); i++; if (!small) { last[b] = up_id; if (all) cover[b] = up_id; } }
    if (small) return;
    for (k = 0; k < (u32)nup; k++) if (up[k].bp == cur_up.bp && up[k].bw == cur_up.bw && up[k].psm == cur_up.psm && up[k].w == cur_up.w && up[k].h == cur_up.h && up[k].x == cur_up.x && up[k].y == cur_up.y) break;
    if (k < (u32)nup && up[k].soma == h && up[k].n == cur_up.n) {   /* a mesma imagem no mesmo lugar (quase todas, todo quadro): fica a copia que ja existe, so com o numero novo */
        const u32 id = cur_up.id; t = up[k]; t.id = id; memmove(&up[k], &up[k + 1], sizeof up[0] * (nup - k - 1)); up[nup - 1] = t; return;
    }
    if (src) {                                       /* varias texturas se revezam no mesmo lugar: a copia de antes costuma estar entre as que sairam */
        for (i = 0; i < SOBRAS; i++) if (sobra_h[i] == h && sobra[i].n == cur_up.n) break;
        if (i < SOBRAS) { t = sobra[i]; sobra[i].data = cur_up.data; sobra[i].raw = cur_up.raw; sobra[i].cap = cur_up.cap; sobra_h[i] = 0; cur_up.data = t.data; cur_up.raw = t.raw; cur_up.cap = t.cap; }
        else { upload_room(cur_up.n); memcpy(cur_up.data, src, cur_up.n); }
    }
    if (k == (u32)nup && nup == UPS) { write_live(&up[0], 0); k = 0; }   /* cheia: sai o mais antigo */
    if (k < (u32)nup) { t = up[k]; memmove(&up[k], &up[k + 1], sizeof up[0] * (nup - k - 1)); up[nup - 1] = cur_up; i = vez++ % SOBRAS; cur_up = sobra[i]; sobra[i] = t; sobra_h[i] = t.soma; }   /* o anterior foi coberto por inteiro */
    else { t = up[nup]; up[nup++] = cur_up; cur_up = t; }
}

static void image_gather(const u8 *p, u32 n) {
    u32 total = (tx.w * tx.h * psm_bits(tx.dpsm) + 7) / 8;
    if (!cur_up.n && total && n >= total && !((size_t)p & 15)) { const u64 t0 = ticks(); cur_up.n = total; tx.on = 0; upload_end(p); state_changed(); prof.up += ticks() - t0; return; }   /* veio inteira: sem copiar */
    upload_room(total);
    if (n > total - cur_up.n) n = total - cur_up.n;
    memcpy(cur_up.data + cur_up.n, p, n); cur_up.n += n; if (cur_up.n >= total) { const u64 t0 = ticks(); tx.on = 0; upload_end(0); state_changed(); prof.up += ticks() - t0; }
}

static struct { u64 key; u32 used; int on; } cache[GFX_TEXTURES]; static u8 slot_kind[GFX_TEXTURES], slot_big[GFX_TEXTURES];   /* o que e cada textura; 512 de largura: logotipos */ static u32 frame_no = 1;
static struct { int on; u32 bp; float su, ou, sv, ov; } scene;   /* copia da tela usada como textura */
static GFrame *fr;
static u64 clut_source(u32 bp, u32 psm, u32 n) {   /* 16 cores (8x2) cabem no primeiro bloco; 256 (16x16) */
    u64 h = mix64(psm | n << 8, psm == CT32 ? 0 : R[0x3b]); u32 bx, by, x, y; const u32 side = n == 256 ? 16 : 1; block_size(psm, &bx, &by);
    for (y = 0; y < side; y += by) for (x = 0; x < side; x += bx) { const u32 b = block_of(bp, 1, psm, x, y) & 16383; h = mix64(h, tag[b] ^ (u64)b << 48); }
    return h & ~31ull | 1ull << 63;
}
static u64 clut_hash(u32 csa, u32 n) {
    const u32 g = csa >> 4 & 31, k = n == 256; u64 h = n; u32 i;
    if (had[g][k].ver == clut_ver) return had[g][k].h; for (i = 0; i < n; i++) h = mix64(h, clut[(csa + i) & 511]);
    had[g][k].ver = clut_ver; had[g][k].h = h; return h;
}
static int oldest(void) { int old = 0, i; for (i = 1; i < GFX_TEXTURES; i++) if (cache[i].on && cache[i].used + 4 < frame_no && (!old || cache[i].used < cache[old].used)) old = i; return old; }   /* a usada ha mais tempo, fora dos quadros em voo; 0: nenhuma */
static int free_slot(u64 k) { int i = 1 + (int)(k % (GFX_TEXTURES - 1)), x; for (x = 0; x < GFX_TEXTURES - 1; x++, i = i % (GFX_TEXTURES - 1) + 1) if (!cache[i].on) return i; return 0; }
#ifdef __XSDK__
#define HD_LIST 0
#else
#define HD_LIST getenv("PS2_HDLISTA")
#endif
static int log2_of(int v) { int n = 0; while (1 << n < v) n++; return n; }
static int hd_key_of(const Tex *t, int pal, HdKey *k) {
    static u32 b[16384], pc[256]; u32 bx, by, x, y, n = 0, i; const u32 np = t->psm == T8 || t->psm == T8H ? 256 : 16; block_size(t->psm, &bx, &by);
    if (t->psm != T8 && t->psm != T4 && t->psm != CT32 || (u32)t->w < bx || (u32)t->h < by) return 0;
    for (y = 0; y < (u32)t->h; y += by) for (x = 0; x < (u32)t->w; x += bx) { if (n == 16384) return 0; b[n++] = block_of(t->bp, t->bw, t->psm, x, y); }
    k->tex = hd_blocks(vm, b, n); k->pal = 0; if (pal) { for (i = 0; i < np; i++) pc[i] = clut[(t->csa + i) & 511]; k->pal = hd_palette(pc, np); }
    k->bits = t->psm | (u32)log2_of(t->w) << 6 | (u32)log2_of(t->h) << 10; return 1;
}
static void hd_seen(const HdKey *k, int w, int h) {
#ifndef __XSDK__
    static FILE *f; static int tried; if (!tried) { tried = 1; if (getenv("PS2_HDLISTA")) f = fopen(getenv("PS2_HDLISTA"), "w"); } if (f) { fprintf(f, "%llx-%llx-%08x %dx%d\n", (unsigned long long)k->tex, (unsigned long long)k->pal, k->bits, w, h); fflush(f); }
#endif
}
/* Resumo dos blocos de uma textura: refeito so se alguma pagina dela mudou desde a ultima conta (eram ate 256 blocos por troca de estado). */
static u64 texture_key(const Tex *t) {
    static struct { u64 where, k; u32 ver, p0, p1; } memo[256]; u32 bx, by, x, y, p, p0 = 511, p1 = 0; u64 k = (u64)t->psm << 40 | (u64)t->w << 20 | (u64)t->h;
    const u64 id = (u64)t->bp | (u64)t->bw << 14 | (u64)t->psm << 20 | (u64)t->w << 26 | (u64)t->h << 38 | 1ull << 63; const u32 at = (t->bp ^ t->bp >> 6 ^ t->psm << 3 ^ (u32)t->w >> 4) & 255;
    if (memo[at].where == id) { for (p = memo[at].p0; p <= memo[at].p1; p++) if (page_ver[p] > memo[at].ver) break; if (p > memo[at].p1) return memo[at].k; }
    block_size(t->psm, &bx, &by);
    { u32 n, i; const u16 *const l = blocos(t->bp, t->bw, t->psm, 0, 0, (u32)t->w, (u32)t->h, &n);
    if (l) for (i = 0; i < n; i++) { const u32 b = l[i]; p = b >> 5; if (p < p0) p0 = p; if (p > p1) p1 = p; k = mix64(k, tag[b]); }
    else for (y = 0; y < (u32)t->h; y += by) for (x = 0; x < (u32)t->w; x += bx) { const u32 b = block_of(t->bp, t->bw, t->psm, x, y) & 16383; p = b >> 5; if (p < p0) p0 = p; if (p > p1) p1 = p; k = mix64(k, tag[b]); } }
    memo[at].where = id; memo[at].k = k; memo[at].ver = tag_ver; memo[at].p0 = p0; memo[at].p1 = p1; return k;
}
/* Os valores crus da textura inteira, bloco por bloco: o mesmo que get() ponto a ponto, sem refazer a conta do endereco em cada um. */
static void crus(const Tex *t, u32 *out) {
    const u32 w = (u32)t->w, h = (u32)t->h, psm = t->psm; u32 bx, by, x, y, i, j; block_size(psm, &bx, &by);
    if (psm != T4 && psm != T8 && psm != CT32 && psm != CT24 && psm != CT16 && psm != CT16S) { for (y = 0; y < h; y++) for (x = 0; x < w; x++) out[y * w + x] = get(t->bp, t->bw, psm, x, y); return; }
    for (y = 0; y < h; y += by) for (x = 0; x < w; x += bx) {
        const u8 *const q = vm + (block_of(t->bp, t->bw, psm, x, y) & 16383) * 256; const u32 nx = w - x < bx ? w - x : bx, ny = h - y < by ? h - y : by;
        for (j = 0; j < ny; j++) {
            u32 *const o = out + (y + j) * w + x;
            if (psm == T4) { const u16 *const c = c4[j]; for (i = 0; i < nx; i++) { const u32 a = c[i]; o[i] = q[a >> 1] >> (a & 1) * 4 & 15; } }
            else if (psm == T8) { const u8 *const c = c8[j]; for (i = 0; i < nx; i++) o[i] = q[c[i]]; }
            else if (psm == CT32 || psm == CT24) { const u8 *const c = c32[j]; const u32 m = psm == CT24 ? 0xffffff : ~0u; for (i = 0; i < nx; i++) { u32 v; memcpy(&v, q + c[i] * 4, 4); o[i] = LE32(v) & m; } }
            else { const u8 *const c = c16[j]; for (i = 0; i < nx; i++) { u16 v; memcpy(&v, q + c[i] * 2, 2); o[i] = LE16(v); } }
        }
    }
}
static int texture_slot(const Draw *d) {
    static u32 px[1024 * 1024]; static u64 last_key; static int last_slot = -1; static u32 last_frame;
    const Tex *t = &d->t; u32 x, y; u64 k; int i, victim = -1, pal = t->psm == T8 || t->psm == T4 || t->psm == T8H || t->psm == T4HL || t->psm == T4HH;
    if (t->w > 1024 || t->h > 1024) { odd(__LINE__); return GTEX_WHITE; }
    k = mix64(texture_key(t), pal ? clut_hash(t->csa, t->psm == T8 || t->psm == T8H ? 256 : 16) : R[0x3b]);
    if (k == last_key && last_slot >= 0 && last_frame == frame_no) return last_slot;
    for (i = 1 + (int)(k % (GFX_TEXTURES - 1)), x = 0; x < GFX_TEXTURES - 1; x++, i = i % (GFX_TEXTURES - 1) + 1) if (cache[i].on && cache[i].key == k) break; else if (!cache[i].on && !cache[i].key) { x = GFX_TEXTURES; break; }
    if (x < GFX_TEXTURES - 1) { gfx_stats.hits++; cache[i].used = frame_no; hd_touch(i, frame_no); last_key = k; last_slot = i; last_frame = frame_no; return i; }
    gfx_stats.misses++;
    if (touches_pending(t->bp, t->bw, t->psm, 0, 0, (u32)t->w, (u32)t->h)) apply_area(t->bp, t->bw, t->psm, (u32)t->w, (u32)t->h);
    HdKey hk; const int has_key = (hd_on || HD_LIST) && hd_key_of(t, pal, &hk); if (has_key) hd_seen(&hk, t->w, t->h);
    crus(t, px); { const u64 ta = R[0x3b]; const u32 a1 = (u32)(ta >> 32) & 255, a0 = (u32)ta & 255, aem = (u32)(ta >> 15) & 1, tipo = pal ? 0 : t->psm == CT24 || t->psm == Z24 ? 1 : t->psm != CT32 && t->psm != Z32 ? 2 : 3; for (y = 0; y < (u32)t->h; y++) for (x = 0; x < (u32)t->w; x++) {
        u32 p = px[y * t->w + x];
        if (!tipo) p = clut[(t->csa + p) & 511]; else if (tipo == 1) p = expand24(p); else if (tipo == 2) p = (p & 31) << 3 | (p >> 5 & 31) << 11 | (p >> 10 & 31) << 19 | (p >> 15 ? a1 : aem && !(p & 0x7fff) ? 0 : a0) << 24;   /* expand16 */
        px[y * t->w + x] = (p & 0xff00ff00u) | (p & 255) << 16 | (p >> 16 & 255);
    } }
    const int kind = images_patch((u32)t->w, (u32)t->h, px);
    while (gfx_stats.live > GFX_TEXTURES * 3 / 4 || !(victim = free_slot(k)) || !gfx_tex_create(victim, t->w, t->h, px)) {   /* sem espaco: solta a textura usada ha mais tempo, fora dos quadros em voo */
        const int old = oldest();
        if (!old) { odd(__LINE__); return GTEX_WHITE; }
        hd_cancel(old); gfx_tex_free(old); cache[old].on = 0; gfx_stats.live--;
    }
    slot_kind[victim] = (u8)kind; slot_big[victim] = t->w == 512; cache[victim].on = 1; cache[victim].key = k; cache[victim].used = frame_no; gfx_stats.live++; last_key = k; last_slot = victim; last_frame = frame_no; if (has_key && !(kind & IMG_NEW)) hd_request(victim, &hk, frame_no); return victim;
}
/* Tabela da neblina: 128 distancias (bits 8 a 14 da profundidade) -> cor e forca, em 128x32. tab 0: a forma simples, forca 128 - distancia. */
static struct { int slot; u64 key; } fogs[16]; static u32 fog_n;   /* tabelas da neblina: 16 no maximo. Na luta final muda a cada quadro e, sem devolver as velhas, enchia as 1023 texturas (fundo preto) */
static int fog_slot(const u32 *tab, u64 key) {
#ifndef __XSDK__
    if (tab && getenv("PS2_NEVOA")) key = mix64(key, frame_no);   /* ensaio: uma tabela nova por quadro, como na luta final */
#endif
    static u32 px[128 * 32]; const u64 k = mix64(0xf09ull, key) | 1; int i, x, y, victim;
    for (i = 1 + (int)(k % (GFX_TEXTURES - 1)), x = 0; x < GFX_TEXTURES - 1; x++, i = i % (GFX_TEXTURES - 1) + 1) { if (cache[i].on && cache[i].key == k) { cache[i].used = frame_no; return i; } if (!cache[i].on && !cache[i].key) break; }
    for (y = 0; y < 32; y++) for (x = 0; x < 128; x++) { const u32 p = tab ? tab[x] : (u32)(128 - x) << 24 | 0x808080; px[y * 128 + x] = (p & 0xff00ff00u) | (p & 255) << 16 | (p >> 16 & 255); }
    { const int o = fogs[fog_n & 15].slot; if (o && cache[o].on && cache[o].key == fogs[fog_n & 15].key && cache[o].used + 4 < frame_no) { hd_cancel(o); gfx_tex_free(o); cache[o].on = 0; gfx_stats.live--; } }
    if (!(victim = free_slot(k)) && (victim = oldest())) { hd_cancel(victim); gfx_tex_free(victim); cache[victim].on = 0; gfx_stats.live--; }
    if (!victim) { odd(__LINE__); return GTEX_WHITE; }
    if (!gfx_tex_create(victim, 128, 32, px)) { odd(__LINE__); return GTEX_WHITE; }
    fogs[fog_n & 15].slot = victim; fogs[fog_n++ & 15].key = k; slot_kind[victim] = slot_big[victim] = 0; cache[victim].on = 1; cache[victim].key = k; cache[victim].used = frame_no; gfx_stats.live++; gfx_stats.misses++; return victim;
}
static float screen_h = 224;
/* Estado de desenho ja traduzido; so e refeito quando um registrador, a memoria de video ou o quadro mudam. */
static struct { int base, ref; } shadow = { 128, 128 };   /* alfa gravado na tela: fora e dentro da sombra */
static struct { int valid, skip, sc, kind; Draw d; GCmd c; float ox, oy, kx, ky, ks, kt; } st;
static struct { float k[4], o[4], ov[4], kv[4], uv[4], wh[4], su[4], ou[4]; } stv __attribute__((aligned(16)));   /* as mesmas contas em vetor, gravadas uma vez por estado: montadas a cada tira, custavam duas esperas */
static struct { u32 bp, bw, psm; int w, h, green; u32 used; } target[GFX_TARGETS + 1];
static inline void put_vertex(GVtx *g, const Vtx *v, u32 argb) {
    const float z = (float)(v->z * (1.0 / 16777216.0));
    g->x = (v->x - st.ox) * st.kx - 1.0f; g->y = 1.0f - (v->y - st.oy) * st.ky; g->z = z > 1 ? 1 : z; g->argb = argb;
    if (st.d.fst) { g->s = v->u * st.ks; g->t = v->v * st.kt; g->q = 1; } else { g->s = v->s; g->t = v->t; g->q = v->q; }
    if (st.sc) { g->s = g->s * st.d.t.w * scene.su + g->q * scene.ou; g->t = g->t * st.d.t.h * scene.sv + g->q * scene.ov; }
}
enum { K_DRAW, K_NONE, K_VOLUME, K_SHBASE, K_SHREF, K_SHADE, K_SMALL, K_FOG };
static void smoke_state(const Draw *d);
/* Alvo pequeno (fumaca de 32x32): e desenhado pelo GS em software; o conteudo novo ganha outra identidade para virar outra textura. */
static void small_target(const Draw *d) {
    static u64 serial = 1; const u32 w = (u32)imin(d->x1 + 1, (int)d->fbw * 64), h = (u32)imin(d->y1 + 1, 64); u32 bx, by, x, y;
    if (d->fpsm != CT32 && d->fpsm != CT24 && d->fpsm != CT16S) { odd(__LINE__); st.kind = K_NONE; return; }
    if (d->fbw > 10) { st.kind = K_NONE; return; }   /* limpeza da memoria toda no inicio */
    if (d->tme && d->t.bp == d->fbp && d->fpsm == CT16S && d->fbmsk == 0x7fff) {   /* fumaca: visto como 16 bits, copia o verde para o alfa */
        int i; for (i = 1; i <= GFX_TARGETS; i++) if (target[i].w && target[i].bp == d->fbp) { target[i].green = 1; st.kind = K_NONE; return; }
    }
    if (d->fbw > 1 || d->fpsm == CT32 && d->y1 < 64) {                      /* maior (agua, 256x256): vira alvo da placa */
        int i, k = 0; if (d->x1 >= GFX_TARGET_SIZE || d->y1 >= GFX_TARGET_SIZE) { odd(__LINE__); st.kind = K_NONE; return; }
        for (i = 1; i <= GFX_TARGETS; i++) if (target[i].w && target[i].bp == d->fbp) { k = i; break; }
        if (!k) for (k = 1, i = 2; i <= GFX_TARGETS; i++) if (target[i].w ? target[k].w && target[i].used < target[k].used : target[k].w) k = i;   /* vaga, ou o usado ha mais tempo */
        if (target[k].bp != d->fbp || !target[k].w) target[k].green = 0;
        target[k].used = frame_no;
        target[k].bp = d->fbp; target[k].bw = d->fbw; target[k].psm = d->fpsm; target[k].w = d->x1 + 1; target[k].h = d->y1 + 1; st.c.target = (u8)k; return;
    }
    st.kind = K_SMALL; if (touches_pending(d->fbp, d->fbw, d->fpsm, 0, 0, w, h)) apply_area(d->fbp, d->fbw, d->fpsm, w, h);
    if (d->tme && touches_pending(d->t.bp, d->t.bw, d->t.psm, 0, 0, (u32)d->t.w, (u32)d->t.h)) apply_area(d->t.bp, d->t.bw, d->t.psm, (u32)d->t.w, (u32)d->t.h);
    block_size(d->fpsm, &bx, &by); serial++; for (y = 0; y < h; y += by) for (x = 0; x < w; x += bx) { u32 b = block_of(d->fbp, d->fbw, d->fpsm, x, y) & 16383; tag_set(b, mix64(tag[b], serial)); }
    smoke_state(d);
}
/* Fumaca de CRYSTAL1 a 3 e SOUL2: duas passadas por quadro numa imagem de 64x64, em 2048 triangulos retos de 2x4 pontos, sempre os mesmos dois formatos. Ponto a ponto pelo caminho
   geral custava 16,5 ms por quadro no console. Aqui a cobertura e os pesos de cada formato ficam prontos, a textura fica decodificada, e a conta e a mesma, bit a bit (PS2_FUMACA=1 compara). */
static struct { int on, abe, tw, th, ready; u32 bp; struct { int n; u32 dx[8], dy[8]; float w1[8] __attribute__((aligned(16))), w2[8] __attribute__((aligned(16))); } f[2]; u32 at[64][64]; } smoke;
static u32 smoke_tex[128 * 128];
static void smoke_shapes(void) {
    static const float X[2][3] = { { 0, 2, 0 }, { 0, 2, 2 } }, Y[2][3] = { { 0, 0, 4 }, { 4, 0, 4 } }; int k, x, y;   /* ja na ordem em que triangle() os deixa */
    for (k = 0; k < 2; k++) for (y = 0; y < 5; y++) for (x = 0; x < 3; x++) {
        const float x0 = X[k][0], x1 = X[k][1], x2 = X[k][2], y0 = Y[k][0], y1 = Y[k][1], y2 = Y[k][2], px = (float)x, py = (float)y, w0 = EDGE(x1, y1, x2, y2), w1 = EDGE(x2, y2, x0, y0), w2 = EDGE(x0, y0, x1, y1); int n = smoke.f[k].n;
        if (!INSIDE(w0, x1, y1, x2, y2) || !INSIDE(w1, x2, y2, x0, y0) || !INSIDE(w2, x0, y0, x1, y1)) continue;
        smoke.f[k].dx[n] = (u32)x; smoke.f[k].dy[n] = (u32)y; smoke.f[k].w1[n] = w1 / 8; smoke.f[k].w2[n] = w2 / 8; smoke.f[k].n++;
    }
    for (y = 0; y < 64; y++) for (x = 0; x < 64; x++) smoke.at[y][x] = a16(0, 1, (u32)x, (u32)y, 0, 1);
    smoke.ready = 1;
}
static void smoke_state(const Draw *d) {
    static u64 had_key; const Tex *t = &d->t; u64 k; int y; smoke.on = 0;
    if (!d->tme || d->fst || !d->linear || d->tfx || !d->tcc || d->fpsm != CT16S || d->fbmsk || d->fbw != 1 || t->wms || t->wmt || d->at || d->date || !d->zmsk || d->zte && d->ztst != 1 || d->fge || d->fba || !d->colclamp || R[0x49] & 1) return;
    if (d->abe && (d->alpha & 255) != 0x49 || t->psm != T4 && t->psm != T8 || t->w > 128 || t->h > 128 || d->x0 || d->y0 || d->x1 != 63 || d->y1 != 63) return;
    if (!smoke.ready) smoke_shapes();
    k = mix64(texture_key(t), clut_hash(t->csa, t->psm == T8 ? 256 : 16)) | 1;
    if (k != had_key) { crus(t, smoke_tex); for (y = 0; y < t->h * t->w; y++) smoke_tex[y] = clut[(t->csa + smoke_tex[y]) & 511]; had_key = k; }
    smoke.on = 1; smoke.abe = (int)d->abe; smoke.tw = t->w; smoke.th = t->h; smoke.bp = d->fbp << 8;
}
static inline V4 smoke_floor(V4 a) {
#ifdef __ALTIVEC__
    return (V4)vec_cts(vec_floor(a), 0);
#else
    const __m128i n = _mm_cvttps_epi32(a); return _mm_castsi128_ps(_mm_add_epi32(n, _mm_castps_si128(_mm_cmplt_ps(a, _mm_cvtepi32_ps(n)))));
#endif
}
static int smoke_triangle(void) {
    const Vtx *a = &vq[0], *b = &vq[1], *c = &vq[2]; const float fx = a->x - st.d.ox; float fy = a->y - st.d.oy; int k, i, n, X, Y;
    if (a->q != 1 || b->q != 1 || c->q != 1 || prim & 8) return 0;
    if (b->x == a->x && b->y == a->y + 4 && c->x == a->x + 2 && c->y == a->y) { const Vtx *t = b; b = c; c = t; k = 0; }
    else if (b->x == a->x + 2 && b->y == a->y - 4 && c->x == a->x + 2 && c->y == a->y) { k = 1; fy -= 4; } else return 0;
    X = (int)fx; Y = (int)fy; if ((float)X != fx || (float)Y != fy || X < 0 || Y < 0 || X > 62 || Y > 60) return 0;
    {
        typedef union { float f[8]; int i[8]; } I8; I8 U __attribute__((aligned(16))), V __attribute__((aligned(16)));
        const V4 A = v_load(&a->x), B = v_sub(v_load(&b->x), A), C = v_sub(v_load(&c->x), A), s0 = v_bc(A, 2), t0 = v_bc(A, 3), s1 = v_bc(B, 2), t1 = v_bc(B, 3), s2 = v_bc(C, 2), t2 = v_bc(C, 3);
        const V4 w = v_set1((float)smoke.tw), h = v_set1((float)smoke.th), half = v_set1(0.5f), f16 = v_set1(16); const u32 col = vq[2].argb, cr = col >> 16 & 255, cg = col >> 8 & 255, cb = col & 255, ca = col >> 24, um = (u32)smoke.tw - 1, vmk = (u32)smoke.th - 1;
        n = smoke.f[k].n;
        for (i = 0; i < n; i += 4) {
            const V4 w1 = v_load(smoke.f[k].w1 + i), w2 = v_load(smoke.f[k].w2 + i);
            v_store(U.f + i, smoke_floor(v_mul(v_sub(v_mul(v_add(v_add(s0, v_mul(s1, w1)), v_mul(s2, w2)), w), half), f16)));
            v_store(V.f + i, smoke_floor(v_mul(v_sub(v_mul(v_add(v_add(t0, v_mul(t1, w1)), v_mul(t2, w2)), h), half), f16)));
        }
        for (i = 0; i < n; i++) {
            const int u = U.i[i], v = V.i[i]; const u32 fu = (u32)u & 15, fv = (u32)v & 15, u0 = (u32)(u >> 4) & um, u1 = (u32)((u >> 4) + 1) & um, w3 = fu * fv, w2 = (fv << 4) - w3, w1 = (fu << 4) - w3, w0 = 256 - w1 - w2 - w3;
            const u32 *r0 = smoke_tex + ((u32)(v >> 4) & vmk) * (u32)smoke.tw, *r1 = smoke_tex + ((u32)((v >> 4) + 1) & vmk) * (u32)smoke.tw; const u32 p0 = r0[u0], p1 = r0[u1], p2 = r1[u0], p3 = r1[u1], M = 0xff00ff;
            const u32 rb = (p0 & M) * w0 + (p1 & M) * w1 + (p2 & M) * w2 + (p3 & M) * w3, ga = (p0 >> 8 & M) * w0 + (p1 >> 8 & M) * w1 + (p2 >> 8 & M) * w2 + (p3 >> 8 & M) * w3;
            u32 r = (rb >> 8 & 255) * cr >> 7, g = (ga >> 8 & 255) * cg >> 7, bl = (rb >> 24) * cb >> 7, al = (ga >> 24) * ca >> 7; const u32 at = smoke.bp + smoke.at[(u32)Y + smoke.f[k].dy[i]][(u32)X + smoke.f[k].dx[i]] & 0x3fffff;
            if (al > 255) al = 255;
            if (smoke.abe) { const u32 o = g16(at), q0 = (o & 31) << 3, q1 = (o >> 5 & 31) << 3, q2 = (o >> 10 & 31) << 3; r = q0 + (q0 * al >> 7); g = q1 + (q1 * al >> 7); bl = q2 + (q2 * al >> 7); }   /* 0x49: o que estava la, clareado pelo alfa */
            if (r > 255) r = 255; if (g > 255) g = 255; if (bl > 255) bl = 255;
            p16(at, r >> 3 | (g >> 3) << 5 | (bl >> 3) << 10 | (al >> 7) << 15);
        }
    }
    gs_stats.pixels += (u32)n; return 1;
}
#ifndef __XSDK__
static u32 smoke_ok, smoke_bad, smoke_slow; static void smoke_report(void) { printf("FUMACA: %u triangulos iguais, %u diferentes, %u pelo caminho geral\n", smoke_ok, smoke_bad, smoke_slow); }
#endif
static void small_draw(int need, int type) {
    int i; const u64 t0 = ticks();
#ifndef __XSDK__
    static int cmp = -1; static u8 before[8192], fast[8192]; int done = 0; if (cmp < 0) { cmp = getenv("PS2_FUMACA") != 0; if (cmp) atexit(smoke_report); }
    if (cmp && st.d.fbp * 256 + 8192 <= 4 << 20) {
        u8 *const p = vm + st.d.fbp * 256; memcpy(before, p, 8192); done = smoke.on && need == 3 && smoke_triangle(); if (!done) smoke_slow++; else { memcpy(fast, p, 8192); memcpy(p, before, 8192); }
    } else
#endif
    if (smoke.on && need == 3 && smoke_triangle()) { prof.small += ticks() - t0; return; }
    for (i = 0; i < need; i++) { Vtx *v = &vq[i]; v->r = (float)(v->argb >> 16 & 255); v->g = (float)(v->argb >> 8 & 255); v->b = (float)(v->argb & 255); v->a = (float)(v->argb >> 24); v->f = 255; }
    if (need == 3) triangle(&st.d, &vq[0], &vq[1], &vq[2]); else if (type == 6) sprite(&st.d, &vq[0], &vq[1]); else odd(__LINE__);
#ifndef __XSDK__
    if (done) { if (memcmp(vm + st.d.fbp * 256, fast, 8192)) smoke_bad++; else smoke_ok++; }
#endif
    prof.small += ticks() - t0;
}
static int target_of(u32 bp) { int i; for (i = 1; i <= GFX_TARGETS; i++) if (target[i].w && target[i].bp == bp) return i; return 0; }
static void batch_state_(void) {
    Draw *d = &st.d; GCmd *c = &st.c; setup(d); st.valid = 1; st.skip = 0; st.sc = 0; st.kind = K_DRAW; memset(c, 0, sizeof *c);
    if (d->fbw != 10) { if (!(d->fbw < 10 && d->tme && d->t.bw == 10)) small_target(d); if (!c->target) return; }
    if (!c->target) screen_h = (float)(d->y1 + 1); st.ox = d->ox; st.oy = floorf(d->oy); st.kx = 1.0f / 320.0f; st.ky = 2.0f / screen_h; if (c->target) { st.oy = d->oy; st.kx = 2.0f / target[c->target].w; st.ky = 2.0f / target[c->target].h; } st.ks = 1.0f / d->t.w; st.kt = 1.0f / d->t.h;
    c->color_write = 1; c->depth_write = !d->zmsk && d->zte; c->depth = d->zte ? d->ztst == 3 ? GZ_GREATER : d->ztst == 2 ? GZ_GEQUAL : GZ_ALWAYS : GZ_ALWAYS; c->aref = -1; c->tcc = 1; if (c->target) c->depth = c->depth_write = 0;   /* fora da tela nao ha profundidade */
    /* Sombras: o jogo zera um buffer auxiliar, soma e subtrai volumes nele, marca o alfa da tela onde a conta nao e zero e multiplica a tela pelo alfa. Aqui: estencil. */
    /* Neblina: copia os bits 8 a 15 da profundidade para o alfa da tela (vista como 16 bits, colunas trocadas) e mistura a cor pelo alfa; ou le esse alfa como textura de 8 bits (T8H), e a paleta diz cor e forca. */
    if (d->tme && d->t.psm == Z16 && d->t.bp == d->zbp && d->fpsm == CT16 && d->fbmsk == 0x3fff) { st.kind = K_NONE; return; }
    if (d->abe && (d->alpha & 255) == 0x11 && !d->tme) { st.kind = K_FOG; c->lut = (u16)fog_slot(0, 0); }
    if (d->abe && (d->alpha & 255) == 0x44 && d->tme && d->t.psm == T8H && d->t.bp == d->fbp && d->t.bw == 10) { u32 t[128]; int i; for (i = 0; i < 128; i++) t[i] = clut[(d->t.csa + i) & 511]; st.kind = K_FOG; c->lut = (u16)fog_slot(t, clut_hash(d->t.csa, 256)); }
    if (st.kind == K_FOG) { c->tex = GTEX_FOG; c->blend = GB_ALPHA; c->depth_write = 0; c->clamp_s = c->clamp_t = 1; return; }
    if (d->fbmsk == 0xffffffff && d->zpsm == Z16S) { st.kind = K_NONE; return; }
    if (d->fpsm == CT16S && d->fbmsk == 0xff000000 && !d->tme) { st.kind = K_VOLUME; c->color_write = c->depth_write = 0; return; }
    if (d->fbmsk == 0xffffff) { st.kind = d->tme ? K_SHREF : K_SHBASE; if (d->tme && !(d->at && d->atst == 4)) odd(__LINE__); return; }
    if (d->abe && (d->alpha & 255) == 0x99 && !d->tme) { st.kind = K_SHADE; c->blend = GB_DARK; c->depth_write = 0; return; }
    if (d->at && d->atst != 1) {
        if (d->atst == 0) { if (d->afail == 0) st.skip = 1; else if (d->afail == 1) c->depth_write = 0; else if (d->afail == 2) c->color_write = 0; else odd(__LINE__); }
        else if ((d->atst == 6 || d->atst == 5) && d->afail == 0) c->aref = (int)d->aref - (d->atst == 5); else odd(__LINE__);
    }
    if (d->abe) { u32 m = d->alpha & 255; if (m == 0x44) c->blend = GB_ALPHA; else if (m == 0x48) c->blend = GB_ADD; else if (m == 0x46) c->blend = GB_DARK; else if (m == 0x49) c->blend = GB_LIGHT; else if (m == 0xa1 && (d->alpha >> 32 & 255) == 128) c->blend = GB_SUB; else odd(__LINE__); }
    if (d->tme && !st.skip && c->color_write) {
        if (d->tfx) odd(__LINE__);
        c->tcc = (u8)d->tcc; c->clamp_s = d->t.wms != 0; c->clamp_t = d->t.wmt != 0; if (d->t.wms > 1 || d->t.wmt > 1) odd(__LINE__);
        if (scene.on && d->t.bp == scene.bp && d->t.psm <= 1) { c->tex = GTEX_SCENE; st.sc = 1; } else if (target_of(d->t.bp)) { c->tex = (u16)(GTEX_TARGET + target_of(d->t.bp)); c->green = (u8)target[target_of(d->t.bp)].green; target[target_of(d->t.bp)].used = frame_no; } else c->tex = (u16)texture_slot(d);
    }
    if (d->fge || d->date || d->fbmsk) odd(__LINE__);
}
static void batch_state(void) {
    batch_state_();
    stv.k[0] = st.kx * 0.0625f; stv.k[1] = -st.ky * 0.0625f; stv.k[2] = 1.0f / 16777216.0f; stv.k[3] = 0; stv.o[0] = -st.ox * st.kx - 1; stv.o[1] = 1 + st.oy * st.ky; stv.o[2] = stv.o[3] = 0;
    stv.ov[0] = st.ox; stv.ov[1] = st.oy; stv.ov[2] = stv.ov[3] = 0; stv.kv[0] = st.kx; stv.kv[1] = -st.ky; stv.kv[2] = stv.kv[3] = 1; stv.uv[0] = st.ks * 0.0625f; stv.uv[1] = st.kt * 0.0625f; stv.uv[2] = stv.uv[3] = 0;
    if (st.sc) { stv.wh[0] = (float)st.d.t.w; stv.wh[1] = (float)st.d.t.h; stv.su[0] = scene.su; stv.su[1] = scene.sv; stv.ou[0] = scene.ou; stv.ou[1] = scene.ov; }
}
static inline u32 rd4(const u8 *p) { u32 x; memcpy(&x, p, 4); return LE32(x); }
/* Do numero da textura (posicao 16) ate aref: cinco palavras. Os dois lados vem de st.c, que nasce zerado: ate a folga entre os campos e igual. */
_Static_assert(offsetof(GCmd, tex) == 16 && sizeof(GCmd) == 36, "same_state compara GCmd por palavras");
static inline int same_state(const GCmd *a, const GCmd *b) { const u32 *x = (const u32 *)a, *y = (const u32 *)b; return !((x[4] ^ y[4]) | (x[5] ^ y[5]) | (x[6] ^ y[6]) | (x[7] ^ y[7]) | (x[8] ^ y[8])); }
static void batch(int need, int type) {
    const Draw *d = &st.d; GCmd *l; GVtx *g; u32 n;
    if (!fr) { fr = gfx_next(); st.valid = 0; if (!fr) return; }
    if (!st.valid) { const u64 ts = ticks(); batch_state(); prof.state += ticks() - ts; }
    if (st.kind == K_SMALL) { small_draw(need, type); return; }
    if (st.kind == K_NONE) return;
    if (d->fbw != 10 && !st.c.target) {                              /* desenho fora da tela: so a copia reduzida da cena e conhecida */
        if (d->fbw < 10 && type == 6 && d->tme && d->t.bw == 10 && fr->nc < GFX_MAXC) {
            const Vtx *a = &vq[0], *b = &vq[1]; float x0 = a->x - d->ox, x1 = b->x - d->ox, y0 = a->y - d->oy, y1 = b->y - d->oy;
            if (x1 != x0 && y1 != y0) {
                /* A copia vem em 16 tiras, e a ultima e mais estreita (39 em vez de 40): a conta vale do comeco da primeira ao fim desta. So pela ultima, a refracao saia 15 pontos
                   para o lado (um segundo Maximo na agua). 639 e 223 querem dizer ate a borda. */
                static float sx, sua; const float ue = (int)b->u % 8 == 7 ? b->u + 1 : b->u, ve = (int)b->v % 8 == 7 ? b->v + 1 : b->v;
                if (!scene.on || scene.bp != d->fbp || x0 <= sx) { sx = x0; sua = a->u; }
                scene.su = (ue - sua) / (x1 - sx) / 640; scene.ou = sua / 640 - sx * scene.su; scene.sv = (ve - a->v) / (y1 - y0) / screen_h; scene.ov = a->v / screen_h - y0 * scene.sv;
                if (!scene.on || scene.bp != d->fbp) { GCmd c; memset(&c, 0, sizeof c); c.copy = 1; c.first = fr->nv; fr->c[fr->nc++] = c; }
                scene.on = 1; scene.bp = d->fbp; st.valid = 0;
            }
        } else if (d->fbw < 10) odd(__LINE__);
        return;
    }
    if (st.skip || st.kind == K_NONE) return;
    if (st.kind == K_SHBASE) { shadow.base = shadow.ref = vq[1].argb >> 24; return; }
    if (st.kind == K_SHREF) { shadow.ref = (int)d->aref; return; }
    if (st.kind == K_VOLUME) { const u32 k = vq[2].argb >> 3 & 31; if (!k) return; st.c.stencil = k < 16 ? GS_INC : GS_DEC; }
    if (fr->nv + 6 > GFX_MAXV || fr->nc >= GFX_MAXC) { odd(__LINE__); return; }
    g = &fr->v[fr->nv];
    if (type == 6) {
        Vtx p[4]; int k; static const int o[6] = { 0, 1, 2, 2, 1, 3 }; const Vtx *a = &vq[0], *b = &vq[1];
        for (k = 0; k < 4; k++) { p[k] = *b; if (!(k & 1)) { p[k].x = a->x; p[k].s = a->s; p[k].u = a->u; } if (k < 2) { p[k].y = a->y; p[k].t = a->t; p[k].v = a->v; } }
        for (k = 0; k < 6; k++) put_vertex(g + k, &p[o[k]], b->argb);
        n = 6;
        if (st.kind == K_SHADE) { const int a0 = shadow.ref; if (shadow.base != 128) odd(__LINE__); if (a0 >= 128) return; for (k = 0; k < 6; k++) g[k].argb = (u32)(128 - a0) << 24; st.c.stencil = GS_TEST; }
    } else if (need == 3) { const int flat = !(prim >> 3 & 1); put_vertex(g, &vq[0], flat ? vq[2].argb : vq[0].argb); put_vertex(g + 1, &vq[1], flat ? vq[2].argb : vq[1].argb); put_vertex(g + 2, &vq[2], vq[2].argb); n = 3; }
    else if (need == 2) {                            /* linha de 1 pixel do PS2: vira um retangulo fino */
        const Vtx *a = &vq[0], *b = &vq[1]; Vtx p[4]; int k; static const int o[6] = { 0, 1, 2, 2, 1, 3 }; const int wide = fabsf(b->x - a->x) >= fabsf(b->y - a->y), flat = !(prim >> 3 & 1);
        for (k = 0; k < 4; k++) { const float e = k & 1 ? 1.0f : 0.0f; p[k] = k < 2 ? *a : *b; if (wide) p[k].y += e; else p[k].x += e; if (flat) p[k].argb = b->argb; }
        for (k = 0; k < 6; k++) put_vertex(g + k, &p[o[k]], p[o[k]].argb);
        n = 6;
    } else { odd(__LINE__); return; }
    l = fr->nc ? &fr->c[fr->nc - 1] : 0;
    if (l && !l->copy && !l->icount && l->first + l->count == fr->nv && same_state(l, &st.c)) l->count += n;
    else { fr->c[fr->nc] = st.c; fr->c[fr->nc].first = fr->nv; fr->c[fr->nc++].count = n; }
    if (st.kind == K_FOG) { u32 k; for (k = 0; k < n; k++) { g[k].s = (g[k].x + 1) * 0.5f; g[k].t = (1 - g[k].y) * 0.5f; g[k].q = 1; } }
    fr->nv += n;
}
static void state_changed(void) { st.valid = 0; }
/* Caminho rapido: pacote PACKED com ST, RGBAQ e XYZ2/XYZF2 por vertice (quase tudo o que a VU1 manda), triangulos com cor interpolada.
 * Faz n vertices inteiros a partir de a (48 bytes cada); devolve 0 se o estado pede o caminho comum. */
static int flat_ok;                                 /* 1: a cor e a mesma em todos os pontos */
enum { ADIANTE = 1536 };                             /* a memoria leva uns 500 ciclos, e quatro pontos (192 bytes) levam uns 60: pede com essa antecedencia, entrando nos pacotes seguintes */
static const u32 ZW_[2][4] __attribute__((aligned(16))) = { { 0, 0, ~0u, 0 }, { 0, 0, 0, ~0u } };
/* xyz em inteiros e, na quarta palavra, R G B A do segundo quadword como 0xAARRGGBB: uma troca so, em vez de tres. */
static inline V4 pos_cor(V4 p, V4 c) {
#ifdef __ALTIVEC__
    static const u8 o[16] __attribute__((aligned(16))) = { 3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 28, 16, 20, 24 }; return (V4)vec_perm((__vector unsigned char)p, (__vector unsigned char)c, vec_ld(0, o));
#else
    union { V4 v; u32 i[4]; } x, y; x.v = p; y.v = c; x.i[3] = (y.i[3] & 255) << 24 | (y.i[0] & 255) << 16 | (y.i[1] & 255) << 8 | (y.i[2] & 255); return x.v;
#endif
}
/* novo: logo depois vem outra primitiva neste mesmo trecho, entao a fila de pontos nao sera lida e nao precisa ser refeita. */
static int fast_triangles(const u8 *a, u32 n, int fog, int novo) {
    static const u32 mi[4] __attribute__((aligned(16))) = { 0xffff, 0xffff, 0x7fffffff, 0 }, mz[4] __attribute__((aligned(16))) = { 0xffff, 0xffff, 0x00ffffff, 0 }, sel[4] __attribute__((aligned(16))) = { 0, 0, ~0u, 0 };
    static const float lim[4] __attribute__((aligned(16))) = { 3e38f, 3e38f, 1, 3e38f };
    const int type = prim & 7; u32 *ix = 0, base; V4 P[3], T[3], K, O, LM; M4 MI, MZ, SZ; GVtx tmp[3] __attribute__((aligned(16))); GVtx *g; GCmd *l; const u8 *raw[3] = { 0, 0, 0 }; u8 *zero; Vtx old[3]; int have = nv, i; u32 out = 0, v, total;
    if (type < 3 || type > 5 || !(prim >> 3 & 1) && !flat_ok || !(prim >> 4 & 1) || (prim >> 8 & 1) || !gs_draw || !n || ((size_t)a & 15)) return 0;
    if (!fr) { fr = gfx_next(); st.valid = 0; if (!fr) return 0; }
    if (!st.valid) { const u64 ts = ticks(); batch_state(); prof.state += ticks() - ts; }
    if (st.kind != K_DRAW || st.sc || (st.d.fbw != 10 && !st.c.target) || fr->nv + n * 3 > GFX_MAXV || fr->nc >= GFX_MAXC) return 0;
    K = v_load(stv.k); O = v_load(stv.o); LM = v_load(lim); MI = m_load(mi); MZ = m_load(mz); SZ = m_load(sel); P[0] = P[1] = P[2] = T[0] = T[1] = T[2] = O;
    for (i = 0; i < have; i++) { old[i] = vq[i]; put_vertex(&tmp[i], &vq[i], vq[i].argb); P[i] = v_load(&tmp[i].x); T[i] = v_load(&tmp[i].s); }
    /* Tiras 3D: cada ponto uma vez, e a lista de triangulos a parte (eram tres copias de cada). So em perspectiva (q != 1) e em textura comum: placar, textos e fundos sao mexidos por triangulo depois. */
    base = fr->nv; if (type != 3 && n > 2 && fr->ni + n * 3 <= GFX_MAXV && (st.c.tex >= GFX_TEXTURES || !slot_kind[st.c.tex]) && LE32(((const u32 *)a)[2]) != 0x3f800000u) ix = fr->ix + fr->ni;
    g = &fr->v[fr->nv]; total = n; zero = (u8 *)(((size_t)g + 127) & ~(size_t)127);
    if (ix) {
        /* Tudo em registradores: no Xenon, ler o que acabou de ser gravado custa dezenas de ciclos. O numero de cada ponto sai da posicao dele. */
        u32 *x = ix, c = fr->nv, first = c, warm; const u8 *const a0 = a;
        for (i = 0; i < have; i++, c++) { v_store(&g->x, P[i]); v_store(&g->s, T[i]); g++; }
        warm = 2 - (u32)have; zero = (u8 *)(((size_t)g + 127) & ~(size_t)127);   /* depois dos pontos herdados: dcbzl nao pode apaga-los */
        /* Quatro pontos por volta: as contas de um esperam pelas dos outros, e nao paradas. Os indices sao sempre gravados; so andam se o triangulo vale. */
        { const V4 MM = (V4)(fog ? MZ : MI); const u32 step = type == 4; u32 lo = step ? c - 2 : first; u8 *zx = (u8 *)(((size_t)x + 127) & ~(size_t)127);
        #define IDX(j) { const u32 tri = (v + j >= warm) & (a[48 * j + 45] >> 7 ^ 1); x[0] = lo; x[1] = c - 1; x[2] = c; x += tri * 3; c++; lo += step; }
        #define POS(q, j) v_pos_argb(v_min(v_add(v_mul(v_itof(q), K), O), LM), v_loadle(a + 48 * j + 16))
        for (v = 0; v + 4 <= n; v += 4, a += 192, g += 4) {
            V4 p = v_loadle(a + 32), q = v_loadle(a + 80), r = v_loadle(a + 128), s = v_loadle(a + 176), t0, t1, t2, t3; line_ahead(a + 640); line_ahead(a + 768);
            if (fog) { p = v_sel(p, v_srl4(p), SZ); q = v_sel(q, v_srl4(q), SZ); r = v_sel(r, v_srl4(r), SZ); s = v_sel(s, v_srl4(s), SZ); }
            p = v_and(p, MM); q = v_and(q, MM); r = v_and(r, MM); s = v_and(s, MM); line_fresh(zero); zero += 128;
            if (zx < (u8 *)x + 128) { line_fresh(zx); zx += 128; }   /* os indices tambem; ha 256 bytes de folga no console */
            p = POS(p, 0); q = POS(q, 1); r = POS(r, 2); s = POS(s, 3); t0 = v_loadle(a); t1 = v_loadle(a + 48); t2 = v_loadle(a + 96); t3 = v_loadle(a + 144);
            IDX(0) IDX(1) IDX(2) IDX(3)
            v_store(&g[0].x, p); v_store(&g[0].s, t0); v_store(&g[1].x, q); v_store(&g[1].s, t1); v_store(&g[2].x, r); v_store(&g[2].s, t2); v_store(&g[3].x, s); v_store(&g[3].s, t3);
        }
        for (; v < n; v++, a += 48, g++) {
            V4 p = v_loadle(a + 32); line_ahead(a + 512); if (fog) p = v_sel(p, v_srl4(p), SZ); p = v_and(p, MM); if (zero < (u8 *)g + 256) { line_fresh(zero); zero += 128; }
            v_store(&g->x, POS(p, 0)); v_store(&g->s, v_loadle(a)); IDX(0)
        } }
        #undef IDX
        #undef POS
        out = (u32)(x - ix); /* n > 2: os dois ultimos pontos (ou o primeiro e o ultimo do leque) sao deste pacote */
        if (type == 4) raw[0] = a - 96; else raw[0] = have ? 0 : a0; raw[1] = a - 48; have = 2;
    } else for (v = 0; v < n; v++, a += 48) {
        V4 p = v_loadle(a + 32); const int skip = a[32 + 13] >> 7;
        line_ahead(a + 512); if (fog) p = v_sel(p, v_srl4(p), SZ); p = v_and(p, (V4)(fog ? MZ : MI));
        P[have] = v_pos_argb(v_min(v_add(v_mul(v_itof(p), K), O), LM), v_loadle(a + 16)); T[have] = v_loadle(a); raw[have] = a;
        if (++have < 3) continue;
        if (!skip) { while (zero < (u8 *)g + 256) { line_fresh(zero); zero += 128; }   /* o buffer tem folga no fim */
            v_store(&g[0].x, P[0]); v_store(&g[0].s, T[0]); v_store(&g[1].x, P[1]); v_store(&g[1].s, T[1]); v_store(&g[2].x, P[2]); v_store(&g[2].s, T[2]); g += 3; out += 3; }
        if (type == 4) { P[0] = P[1]; T[0] = T[1]; raw[0] = raw[1]; old[0] = old[1]; P[1] = P[2]; T[1] = T[2]; raw[1] = raw[2]; have = 2; }
        else if (type == 5) { P[1] = P[2]; T[1] = T[2]; raw[1] = raw[2]; have = 2; } else have = 0;
    }
    gs_stats.vertices += total; gs_stats.drawn += out / 3; gs_stats.writes += total * 3;
    /* deixa a fila e os registradores como o caminho comum deixaria */
    if (novo) have = 0; else { s64 w[3][3]; for (i = 0; i < have; i++) if (raw[i]) { const u8 *r = raw[i]; w[i][0] = rd4(r + 32) & 0xffff; w[i][1] = rd4(r + 36) & 0xffff; w[i][2] = fog ? rd4(r + 40) >> 4 & 0xffffff : rd4(r + 40); }
    for (i = 0; i < have; i++) { const u8 *r = raw[i]; Vtx *q = &vq[i]; if (!r) { *q = old[i]; continue; }
        *(u32 *)&q->s = rd4(r); *(u32 *)&q->t = rd4(r + 4); *(u32 *)&q->q = rd4(r + 8); q->argb = (u32)r[28] << 24 | (u32)r[16] << 16 | (u32)r[20] << 8 | r[24]; q->u = q->v = 0; }
    HOLD(w); for (i = 0; i < have; i++) if (raw[i]) { Vtx *q = &vq[i]; q->x = (float)(double)w[i][0] * 0.0625f; q->y = (float)(double)w[i][1] * 0.0625f; q->z = (double)w[i][2]; } }
    nv = have; a -= 48; *(u32 *)&cur_q = *(u32 *)&st_q = rd4(a + 8); R[2] = rd4(a) | (u64)rd4(a + 4) << 32; R[1] = (u64)(a[16] | (u32)a[20] << 8 | (u32)a[24] << 16 | (u32)a[28] << 24); if (fog) fogv = rd4(a + 44) >> 4 & 255;
    if (!out) return 1;
    l = fr->nc ? &fr->c[fr->nc - 1] : 0;
    if (ix) {
        const u32 used = (u32)(g - fr->v) - base; if (!out) return 1;
        if (l && !l->copy && l->icount && l->first + l->count == base && l->ifirst + l->icount == fr->ni && same_state(l, &st.c)) { l->count += used; l->icount += out; }
        else { fr->c[fr->nc] = st.c; fr->c[fr->nc].first = base; fr->c[fr->nc].count = used; fr->c[fr->nc].ifirst = fr->ni; fr->c[fr->nc++].icount = out; }
        fr->nv += used; fr->ni += out; return 1;
    }
    if (l && !l->copy && !l->icount && l->first + l->count == fr->nv && same_state(l, &st.c)) l->count += out;
    else { fr->c[fr->nc] = st.c; fr->c[fr->nc].first = fr->nv; fr->c[fr->nc++].count = out; }
    fr->nv += out; return 1;
}
static const u32 LADO[2][4] __attribute__((aligned(16))) = { { ~0u, 0, 0, 0 }, { 0, ~0u, 0, 0 } };
/* Profundidade inteira sem sinal, no maximo pouco acima de 2^24 (que ja vira 1): a conversao para float e com sinal. */
static inline V4 z_limite(V4 a) {
#ifdef __ALTIVEC__
    static const u32 m[4] __attribute__((aligned(16))) = { 0x1000001, 0x1000001, 0x1000001, 0x1000001 }; return (V4)vec_min((M4)a, vec_ld(0, m));
#else
    union { V4 v; u32 i[4]; } x; x.v = a; if (x.i[2] > 0x1000001) x.i[2] = 0x1000001; return x.v;
#endif
}
#ifdef __ALTIVEC__
#define JUNTOS(a, b, c, d) __asm__("" : "+v"(a), "+v"(b), "+v"(c), "+v"(d));   /* as quatro contas lado a lado: cada uma leva 12 ciclos, e o compilador as punha em fila */
#else
#define JUNTOS(a, b, c, d)
#endif
/* Pacotes PACKED inteiros com outras listas de registradores (volumes de sombra, faiscas, leques, fumaca): os pontos sao convertidos em vetor numa passada e montados em outra. Pelo caminho
 * comum cada ponto custava uns mil ciclos. As contas sao as de put_vertex, na mesma ordem: mesmo resultado, bit a bit.
 * De onde sai cada parte de um ponto: deslocamento a partir do comeco da volta (negativo: volta anterior) ou, em SOLTO, o que ja estava nos registradores. */
enum { SOLTO = 0x4000, S_ST = SOLTO, S_Q = SOLTO + 16, S_Q1 = SOLTO + 32, S_COR = SOLTO + 48, S_UV = SOLTO + 64, PONTOS = 512 };
typedef struct { int st, q, cor, uv, xyz; } Origem;
static struct Lista { u64 regs; u32 nreg; int ok, n, prim, fog, escritas; Origem p[2][16], fim[2]; } listas[8];   /* [0]: primeira volta; [1]: as outras */
static u32 solto[5][4] __attribute__((aligned(16)));
static const struct Lista *lista_de(u64 regs, u32 nreg) {
    struct Lista *l = &listas[(regs ^ regs >> 7 ^ regs >> 14 ^ nreg) & 7]; u32 i; int v, k; Origem o = { S_ST, S_Q, S_COR, S_UV, 0 }; int stq = S_Q1;
    if (nreg < 16) regs &= (1ull << nreg * 4) - 1; if (l->nreg == nreg && l->regs == regs) return l->ok ? l : 0;
    memset(l, 0, sizeof *l); l->regs = regs; l->nreg = nreg; l->ok = 1;
    for (v = 0; v < 2; v++) {
        for (i = 0, k = 0; i < nreg; i++) {
            const u32 r = regs >> i * 4 & 15; const int at = (int)i * 16;
            switch (r) {
            case 0: if (i) l->ok = 0; l->prim = 1; break;
            case 1: o.cor = at; o.q = stq; l->escritas += !v; break; case 2: o.st = at; stq = at; l->escritas += !v; break; case 3: o.uv = at; l->escritas += !v; break;
            case 4: l->fog |= 1; o.xyz = at; l->p[v][k++] = o; break; case 5: l->fog |= 2; o.xyz = at; l->p[v][k++] = o; break;
            case 15: break;
            default: l->ok = 0;
            }
        }
        l->n = k; l->fim[v] = o; l->fim[v].xyz = stq;
        #define VOLTA(m) if (m < SOLTO) m -= (int)nreg * 16
        VOLTA(o.st); VOLTA(o.q); VOLTA(o.cor); VOLTA(o.uv); VOLTA(stq);
        #undef VOLTA
    }
    if (!l->n || l->fog == 3) l->ok = 0;
    return l->ok ? l : 0;
}
static inline void solta4(int k, u32 a, u32 b, u32 c, u32 d) { u32 *const q = solto[k]; a = LE32(a); b = LE32(b); c = LE32(c); d = LE32(d); if ((q[0] ^ a) | (q[1] ^ b) | (q[2] ^ c) | (q[3] ^ d)) { q[0] = a; q[1] = b; q[2] = c; q[3] = d; } }   /* so grava o que mudou: ler logo depois custa caro */
static void fecha(const GCmd *m, u32 first, u32 count) {
    GCmd *const l = fr->nc ? &fr->c[fr->nc - 1] : 0; if (!count) return;
    if (l && !l->copy && !l->icount && l->first + l->count == first && same_state(l, m)) l->count += count;
    else { fr->c[fr->nc] = *m; fr->c[fr->nc].first = first; fr->c[fr->nc++].count = count; }
}
#define DE(m) ((m) >= SOLTO ? (const u8 *)solto + ((m) - SOLTO) : b + (m))
/* Poe na fila vq um ponto do pacote, como vertex() faria. */
static void guarda(const struct Lista *l, int i, const u8 *a, u32 v) {
    const u32 j = v / (u32)l->n; const u8 *const b = a + j * l->nreg * 16; const Origem *const o = &l->p[j > 0][v % (u32)l->n]; const u8 *const p = b + o->xyz, *const t = DE(o->st), *const c = DE(o->cor), *const uv = DE(o->uv); Vtx *const q = &vq[i]; s64 w[5];
    w[0] = rd4(p) & 0xffff; w[1] = rd4(p + 4) & 0xffff; w[2] = l->fog == 1 ? rd4(p + 8) >> 4 & 0xffffff : rd4(p + 8); w[3] = rd4(uv) & 0x3fff; w[4] = rd4(uv + 4) & 0x3fff; HOLD(w);
    *(u32 *)&q->s = rd4(t); *(u32 *)&q->t = rd4(t + 4); *(u32 *)&q->q = rd4(DE(o->q) + 8); q->argb = (u32)c[12] << 24 | (u32)c[0] << 16 | (u32)c[4] << 8 | c[8];
    q->x = (float)(double)w[0] * 0.0625f; q->y = (float)(double)w[1] * 0.0625f; q->z = (double)w[2]; q->u = (float)(double)w[3] * 0.0625f; q->v = (float)(double)w[4] * 0.0625f;
}
static int smoke_strip(const u8 *a, u32 n);
static int pacote(const u8 *a, u32 loops, u32 nreg, u64 regs, int novo) {
    static V4 PP[PONTOS + 4], TT[PONTOS + 4]; static u8 pula[PONTOS], azul[PONTOS];
    const int type = prim & 7; const struct Lista *l; u32 total, j, i, v, grupo, tris = 0; const u8 *b = a, *zero; GVtx *g; int kind;
    if (type < 3 || type > 6 || !gs_draw || ((size_t)a & 15) || !(l = lista_de(regs, nreg))) return 0; total = loops * (u32)l->n; if (total > PONTOS && (regs & 0xffff) != 0x5252) return 0;
    if (!l->prim && nv) return 0;
    grupo = l->prim ? (u32)l->n : total; if (type == 3 && grupo % 3 || type == 6 && grupo & 1) return 0;
    if (l->prim) for (j = 0; j < loops; j++) { const u32 w = rd4(a + j * nreg * 16); if ((R[0x1a] & 1 ? w & 0x7ff : (w & 7) | ((u32)R[0x1b] & 0x7f8)) != prim) return 0; }
    if (!fr) { fr = gfx_next(); st.valid = 0; if (!fr) return 0; }
    if (!st.valid) { const u64 ts = ticks(); batch_state(); prof.state += ticks() - ts; }
    kind = st.kind; solta4(0, (u32)R[2], (u32)(R[2] >> 32), 0, 0); solta4(1, 0, 0, *(u32 *)&cur_q, 0); solta4(2, 0, 0, *(u32 *)&st_q, 0); solta4(3, (u32)R[1] & 255, (u32)R[1] >> 8 & 255, (u32)R[1] >> 16 & 255, (u32)R[1] >> 24 & 255); solta4(4, (u32)R[3] & 0x3fff, (u32)R[3] >> 16 & 0x3fff, 0, 0);
    if (kind == K_SMALL) { if (nreg != 4 || (regs & 0xffff) != 0x5252 || type != 4 || !smoke.on || !smoke_strip(a, total)) return 0; goto registros; }
    if (nreg == 4 && (regs & 0xffff) == 0x5252 && type != 6 && (prim >> 4 & 1)) return 0;   /* vai para fast_triangles, em gs_run */
    if (kind != K_NONE) {
        if (total > PONTOS || kind != K_DRAW && !(kind == K_VOLUME && type != 6) || st.skip || (st.d.fbw != 10 && !st.c.target) || fr->nv + total * 6 > GFX_MAXV || fr->nc + total >= GFX_MAXC) return 0;
        {
            static const u32 m0[4] __attribute__((aligned(16))) = { 0xffff, 0xffff, ~0u, 0 }, m4[4] __attribute__((aligned(16))) = { 0xffff, 0xffff, 0xffffff, 0 }, muv[4] __attribute__((aligned(16))) = { 0x3fff, 0x3fff, 0, 0 };
            static const float esc[4] __attribute__((aligned(16))) = { 0.0625f, 0.0625f, 1.0f / 16777216.0f, 0 }, soma_[4] __attribute__((aligned(16))) = { -1, 1, 0, 0 }, lim[4] __attribute__((aligned(16))) = { 3e38f, 3e38f, 1, 3e38f }, um[4] __attribute__((aligned(16))) = { 1, 1, 1, 1 };
            const V4 E = v_load(esc), OV = v_load(stv.ov), KV = v_load(stv.kv), SO = v_load(soma_), LM = v_load(lim), UV = v_load(stv.uv), UM = v_load(um), MU = (V4)m_load(muv); const M4 SZ = m_load(ZW_[0]), WM = m_load(ZW_[1]); const V4 MM = (V4)m_load(l->fog == 1 ? m4 : m0); const int fog = l->fog == 1, fst = (int)st.d.fst, np = l->n, sc = st.sc; const V4 WH = v_load(stv.wh), SU = v_load(stv.su), OU = v_load(stv.ou);
            for (v = j = 0; j < loops; j++, b += nreg * 16) {
                const Origem *o = l->p[j > 0]; int k; line_ahead(b + ADIANTE); if (nreg > 8) line_ahead(b + ADIANTE + 128);
                for (k = 0; k < np; k++, o++, v++) {
                    const u8 *const xyz = b + o->xyz, *const cor = DE(o->cor); V4 p = pos_cor(v_load((const float *)xyz), v_load((const float *)cor)), t;
                    pula[v] = xyz[13]; azul[v] = cor[8]; if (fog) p = v_sel(p, v_srl4(p), SZ);
                    PP[v] = p;
                    if (fst) t = v_sel(v_mul(v_itof(v_and(v_loadle(DE(o->uv)), MU)), UV), UM, SZ); else { t = v_loadle(DE(o->st)); if (o->q != o->st) t = v_sel(t, v_loadle(DE(o->q)), SZ); }
                    if (sc) t = v_sel(v_add(v_mul(v_mul(t, WH), SU), v_mul(v_bc(t, 2), OU)), t, SZ);
                    TT[v] = t;
                }
            }
            for (v = 0; v < total; v += 4) {
                const V4 p = PP[v], q = PP[v + 1], r = PP[v + 2], s = PP[v + 3]; V4 a = v_itof(z_limite(v_and(p, MM))), b = v_itof(z_limite(v_and(q, MM))), c = v_itof(z_limite(v_and(r, MM))), d = v_itof(z_limite(v_and(s, MM))); JUNTOS(a, b, c, d)
                a = v_mul(a, E); b = v_mul(b, E); c = v_mul(c, E); d = v_mul(d, E); JUNTOS(a, b, c, d) a = v_sub(a, OV); b = v_sub(b, OV); c = v_sub(c, OV); d = v_sub(d, OV); JUNTOS(a, b, c, d)
                a = v_mul(a, KV); b = v_mul(b, KV); c = v_mul(c, KV); d = v_mul(d, KV); JUNTOS(a, b, c, d) a = v_add(a, SO); b = v_add(b, SO); c = v_add(c, SO); d = v_add(d, SO); JUNTOS(a, b, c, d) a = v_min(a, LM); b = v_min(b, LM); c = v_min(c, LM); d = v_min(d, LM); JUNTOS(a, b, c, d)
                PP[v] = v_sel(a, p, WM); PP[v + 1] = v_sel(b, q, WM); PP[v + 2] = v_sel(c, r, WM); PP[v + 3] = v_sel(d, s, WM);
            }
        }
        g = &fr->v[fr->nv]; zero = (const u8 *)(((size_t)g + 127) & ~(size_t)127);
        #define NOVAS(n) while (zero < (const u8 *)(g + (n))) { line_fresh((void *)zero); zero += 128; }
        if (type == 6) {
            const V4 X = (V4)m_load(LADO[0]), Y = (V4)m_load(LADO[1]);
            for (i = 1; i < total; i += 2) if (!(pula[i] & 0x80)) {
                const V4 pa = PP[i - 1], pb = PP[i], ta = TT[i - 1], tb = TT[i], p2 = v_sel(pb, pa, (M4)X), p1 = v_sel(pb, pa, (M4)Y), p0 = v_sel(p2, pa, (M4)Y), t2 = v_sel(tb, ta, (M4)X), t1 = v_sel(tb, ta, (M4)Y), t0 = v_sel(t2, ta, (M4)Y);
                NOVAS(6) v_store(&g[0].x, p0); v_store(&g[0].s, t0); v_store(&g[1].x, p1); v_store(&g[1].s, t1); v_store(&g[2].x, p2); v_store(&g[2].s, t2); v_store(&g[3].x, p2); v_store(&g[3].s, t2); v_store(&g[4].x, p1); v_store(&g[4].s, t1); v_store(&g[5].x, pb); v_store(&g[5].s, tb); g += 6; tris++;
            }
            i = (u32)(g - &fr->v[fr->nv]); fecha(&st.c, fr->nv, i); fr->nv += i;
        } else {
            const M4 WM = m_load(ZW_[1]); const int flat = !(prim >> 3 & 1), vol = kind == K_VOLUME; GCmd m = st.c; u32 first = fr->nv, t0; if (vol) m.stencil = 0;
            for (t0 = 0; t0 < total; t0 += grupo) for (i = t0 + 2; i < t0 + grupo; i += type == 3 ? 3 : 1) if (!(pula[i] & 0x80)) {
                const u32 i0 = type == 5 ? t0 : i - 2; V4 A = PP[i0], B = PP[i - 1]; const V4 C = PP[i]; tris++;
                if (vol) { const u32 k = azul[i] >> 3; u8 s; if (!k) continue; s = k < 16 ? GS_INC : GS_DEC; if (s != m.stencil) { const u32 at = (u32)(g - fr->v); fecha(&m, first, at - first); first = at; m.stencil = s; } st.c.stencil = s; }
                if (flat) { A = v_sel(A, C, WM); B = v_sel(B, C, WM); }
                NOVAS(3) v_store(&g[0].x, A); v_store(&g[0].s, TT[i0]); v_store(&g[1].x, B); v_store(&g[1].s, TT[i - 1]); v_store(&g[2].x, C); v_store(&g[2].s, TT[i]); g += 3;
            }
            i = (u32)(g - fr->v); fecha(&m, first, i - first); fr->nv = i;
        }
        #undef NOVAS
        gs_stats.drawn += tris;
    } else for (j = 0, b = a; j < loops; j++, b += nreg * 16) { const Origem *o = l->p[0]; int k; for (k = 0; k < l->n; k++) { const u32 at = j * (u32)l->n + (u32)k, d = l->prim ? (u32)k : at; if (!(b[o[k].xyz + 13] & 0x80) && (type == 3 ? d % 3 == 2 : type == 6 ? d & 1 : d > 1)) gs_stats.drawn++; } }
    gs_stats.vertices += total;
registros:
    nv = 0; if (!novo && (type == 4 || type == 5)) { const u32 t0 = total - grupo; if (grupo > 1) { guarda(l, 0, a, type == 5 ? t0 : total - 2); guarda(l, 1, a, total - 1); nv = 2; } else { guarda(l, 0, a, t0); nv = 1; } }
    if (type != 6 && grupo > 2) { const u32 j2 = (total - 1) / (u32)l->n; const u8 *c; b = a + j2 * nreg * 16; c = DE(l->p[j2 > 0][l->n - 1].cor); vq[2].argb = (u32)c[12] << 24 | (u32)c[0] << 16 | (u32)c[4] << 8 | c[8]; }   /* fica a cor do ultimo ponto, como no caminho comum */
    /* os registradores como o caminho comum os deixaria */
    {
        const Origem *const o = &l->fim[loops > 1]; b = a + (loops - 1) * nreg * 16;
        { const u32 q1 = *(u32 *)&st_q, q0 = *(u32 *)&cur_q; const int s = o->xyz; if (o->q != S_Q) *(u32 *)&cur_q = o->q == S_Q1 ? q1 : rd4(b + o->q + 8); (void)q0; if (s != S_Q1) *(u32 *)&st_q = rd4(b + s + 8); }
        if (o->st < SOLTO) R[2] = rd4(b + o->st) | (u64)rd4(b + o->st + 4) << 32;
        if (o->cor < SOLTO) { const u8 *c = b + o->cor; R[1] = (u64)(c[0] | (u32)c[4] << 8 | (u32)c[8] << 16 | (u32)c[12] << 24); }
        if (o->uv < SOLTO) R[3] = (rd4(b + o->uv) & 0x3fff) | (rd4(b + o->uv + 4) & 0x3fff) << 16;
        if (l->prim) { R[0] = rd4(b) | (u64)rd4(b + 4) << 32; gs_stats.prims += loops; gs_stats.writes += loops; }
        gs_stats.writes += loops * (u32)l->escritas;
    }
    return 1;
}
/* A tira de fumaca inteira: a conta de smoke_triangle, bit a bit, sem passar pela fila de pontos. Ate 16 triangulos de cada vez, em quatro passadas (coordenadas, leitura da textura, filtro e cor
 * em vetor, gravacao na ordem): assim nada e lido logo depois de gravado. Os filtros sao com float, exato ate 2^24 (o Xenia nao faz as multiplicacoes de 16 bits). 0: algum triangulo tem outro formato. */
typedef s32 I4 __attribute__((vector_size(16))); typedef u32 U4 __attribute__((vector_size(16)));
static int smoke_strip(const u8 *a, u32 n) {
    enum { LOTE = 32 }; typedef struct { u32 i[4][4], t[4][4], sai[4]; V4 fu, fv; } Quatro; static Quatro S[LOTE] __attribute__((aligned(16))); struct { u8 f, x, y, q; } K[LOTE]; const u32 c18 = 0x18 + (prim >> 9 & 1); const s32 ox = (s32)((u32)R[c18] & 0xffff), oy = (s32)((u32)(R[c18] >> 32) & 0xffff);
    const u32 cor = (u32)R[1], bp = smoke.bp; const int abe = smoke.abe, lt = log2_of(smoke.tw); u32 j, k, i, pontos = 0, tris = 0; const u64 t0 = ticks();
#ifndef __XSDK__
    static int cmp = -1; if (cmp < 0) cmp = getenv("PS2_FUMACA") != 0; if (cmp) return 0;   /* a comparacao e feita um a um, em small_draw */
#endif
    if (cur_q != 1 || prim & 8 || n < 3) return 0;
    #define X16(j) ((s32)(rd4(a + (j) * 32 + 16) & 0xffff))
    #define Y16(j) ((s32)(rd4(a + (j) * 32 + 20) & 0xffff))
    #define FORMA (bx == ax && by == ay + 64 && cx == ax + 32 && cy == ay ? 0 : bx == ax + 32 && by == ay - 64 && cx == ax + 32 && cy == ay ? 1 : 2)
    { s32 ax = X16(0), ay = Y16(0), bx = X16(1), by = Y16(1); for (j = 2; j < n; j++) { const s32 cx = X16(j), cy = Y16(j); line_ahead(a + j * 32 + 1024); if (!(a[j * 32 + 29] & 0x80)) { const int f = FORMA; const s32 x = ax - ox, y = ay - oy - (f == 1 ? 64 : 0); if (f == 2 || (x | y) & 15 || x < 0 || y < 0 || x > 62 * 16 || y > 60 * 16) return 0; } ax = bx; ay = by; bx = cx; by = cy; } }
    {
        const V4 w = v_set1((float)smoke.tw), h = v_set1((float)smoke.th), half = v_set1(0.5f), f16 = v_set1(16), c256 = v_set1(256), i256 = v_set1(1.0f / 256), i128 = v_set1(1.0f / 128), c255 = v_set1(255), cr = v_set1((float)(cor & 255)), cg = v_set1((float)(cor >> 8 & 255)), cb = v_set1((float)(cor >> 16 & 255)), ca = v_set1((float)(cor >> 24));
        const I4 q15 = { 15, 15, 15, 15 }, q4 = { 4, 4, 4, 4 }, q1 = { 1, 1, 1, 1 }, um = (I4)v_ftoi(v_sub(w, v_set1(1))), vm_ = (I4)v_ftoi(v_sub(h, v_set1(1))), ql = (I4)v_ftoi(v_set1((float)lt)); s32 ax = X16(0), ay = Y16(0), bx = X16(1), by = Y16(1);
        for (j = 2; j < n;) {
            for (k = 0; k + 2 <= LOTE && j < n; j++) {
                const s32 cx = X16(j), cy = Y16(j);
                if (!(a[j * 32 + 29] & 0x80)) {
                    const int f = cx == bx; const V4 A = v_loadle(a + j * 32 - 64), P = v_loadle(a + j * 32 - 32), Q = v_loadle(a + j * 32), B = v_sub(f ? P : Q, A), C = v_sub(f ? Q : P, A), s0 = v_bc(A, 0), t0_ = v_bc(A, 1), s1 = v_bc(B, 0), t1 = v_bc(B, 1), s2 = v_bc(C, 0), t2 = v_bc(C, 1); const int m = smoke.f[f].n; int q;
                    for (q = 0; q < m; q += 4, k++) {
                        const V4 w1 = v_load(smoke.f[f].w1 + q), w2 = v_load(smoke.f[f].w2 + q); Quatro *const z = &S[k];
                        const I4 u = (I4)smoke_floor(v_mul(v_sub(v_mul(v_add(v_add(s0, v_mul(s1, w1)), v_mul(s2, w2)), w), half), f16)), v = (I4)smoke_floor(v_mul(v_sub(v_mul(v_add(v_add(t0_, v_mul(t1, w1)), v_mul(t2, w2)), h), half), f16));
                        const I4 iu = u >> q4, iv = v >> q4, u0 = iu & um, u1 = iu + q1 & um, r0 = (iv & vm_) << ql, r1 = (iv + q1 & vm_) << ql;
                        *(I4 *)z->i[0] = r0 | u0; *(I4 *)z->i[1] = r0 | u1; *(I4 *)z->i[2] = r1 | u0; *(I4 *)z->i[3] = r1 | u1; z->fu = v_itof((V4)(u & q15)); z->fv = v_itof((V4)(v & q15));
                        K[k].f = (u8)f; K[k].q = (u8)q; K[k].x = (u8)((ax - ox) >> 4); K[k].y = (u8)(((ay - oy) >> 4) - (f ? 4 : 0));
                    }
                    tris++; pontos += (u32)m;
                }
                ax = bx; ay = by; bx = cx; by = cy;
            }
            for (i = 0; i < k; i++) { const u32 *const x = S[i].i[0]; u32 *const t = S[i].t[0]; int q; for (q = 0; q < 16; q += 4) { const u32 p0 = smoke_tex[x[q]], p1 = smoke_tex[x[q + 1]], p2 = smoke_tex[x[q + 2]], p3 = smoke_tex[x[q + 3]]; t[q] = p0; t[q + 1] = p1; t[q + 2] = p2; t[q + 3] = p3; } }
            for (i = 0; i < k; i++) {
                Quatro *const z = &S[i]; const U4 p0 = *(U4 *)z->t[0], p1 = *(U4 *)z->t[1], p2 = *(U4 *)z->t[2], p3 = *(U4 *)z->t[3], b255 = { 255, 255, 255, 255 }; const V4 w3 = v_mul(z->fu, z->fv), w2 = v_sub(v_mul(z->fv, f16), w3), w1 = v_sub(v_mul(z->fu, f16), w3), w0 = v_sub(v_sub(v_sub(c256, w1), w2), w3);
                #define CANAL(s, c) ((U4)v_ftoi(v_min(v_mul(v_mul(v_itof(v_ftoi(v_mul(v_add(v_add(v_mul(v_itof((V4)(p0 >> s & b255)), w0), v_mul(v_itof((V4)(p1 >> s & b255)), w1)), v_add(v_mul(v_itof((V4)(p2 >> s & b255)), w2), v_mul(v_itof((V4)(p3 >> s & b255)), w3))), i256))), c), i128), c255)))
                static const U4 s24 = { 24, 24, 24, 24 }, s16 = { 16, 16, 16, 16 }, s8_ = { 8, 8, 8, 8 }, s0_ = { 0, 0, 0, 0 }, d3 = { 3, 3, 3, 3 }, d5 = { 5, 5, 5, 5 }, d10 = { 10, 10, 10, 10 }, d15 = { 15, 15, 15, 15 }, d7 = { 7, 7, 7, 7 };
                const U4 al = CANAL(s24, ca);
                if (abe) *(U4 *)z->sai = al; else { const U4 r = CANAL(s0_, cr), g = CANAL(s8_, cg), b = CANAL(s16, cb); *(U4 *)z->sai = r >> d3 | g >> d3 << d5 | b >> d3 << d10 | al >> d7 << d15; }
                #undef CANAL
            }
            for (i = 0; i < k; i++) {
                const u32 f = K[i].f, X = K[i].x, Y = K[i].y, m = (u32)smoke.f[f].n; u32 q;
                for (q = K[i].q; q < m && q < K[i].q + 4u; q++) {
                    const u32 at = bp + smoke.at[Y + smoke.f[f].dy[q]][X + smoke.f[f].dx[q]] & 0x3fffff, s = S[i].sai[q & 3];
                    if (!abe) p16(at, s); else { const u32 o = g16(at), q0 = (o & 31) << 3, q1_ = (o >> 5 & 31) << 3, q2 = (o >> 10 & 31) << 3; u32 r = q0 + (q0 * s >> 7), g = q1_ + (q1_ * s >> 7), b = q2 + (q2 * s >> 7); if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255; p16(at, r >> 3 | (g >> 3) << 5 | (b >> 3) << 10 | (s >> 7) << 15); }   /* 0x49: o que estava la, clareado pelo alfa */
                }
            }
        }
    }
    #undef X16
    #undef Y16
    #undef FORMA
    gs_stats.pixels += pontos; gs_stats.drawn += tris; gs_stats.vertices += n; prof.small += ticks() - t0; return 1;
}
/* A etiqueta em e comeca outra primitiva (tem dados, e PACKED e traz PRIM): os pontos guardados deixam de valer. */
static inline int nova_prim(const u8 *e) { const u32 lo = rd4(e), hi = rd4(e + 4); return (lo & 0x7fff) && (hi & 0x4000) && !(hi >> 26 & 3); }
/* Quase tudo o que a VU1 manda: tiras com ST, RGBAQ e XYZ2 por ponto, uma etiqueta para cada, uma atras da outra e com o mesmo estado (umas 15 pontos cada, milhares por quadro). Faz todas as que
 * vierem em seguida, a partir da etiqueta em t (qwc: quanto ha dali em diante), num comando so. Devolve quantos quadwords gastou; 0: o caminho de sempre. Mesmas contas de fast_triangles. */
static u32 tiras(const u8 *t, u32 n, u32 qwc) {
    static const u32 mi[4] __attribute__((aligned(16))) = { 0xffff, 0xffff, 0x7fffffff, 0 }; static const float lim[4] __attribute__((aligned(16))) = { 3e38f, 3e38f, 1, 3e38f };
    const u32 marca = rd4(t + 4), regs = rd4(t + 8) & 0xfff; const u8 *a = t + 16, *ult = 0; u32 gasto = 0, base, c, pontos = 0, etiq = 0, teto, tri0; u32 *x, *x0; GVtx *g; u8 *zero, *zx; GCmd *l;
    if (!(prim >> 3 & 1) || !(prim >> 4 & 1) || prim >> 8 & 1 || !gs_draw || nv || ((size_t)t & 15)) return 0;
    if (!fr) { fr = gfx_next(); st.valid = 0; if (!fr) return 0; }
    if (!st.valid) { const u64 ts = ticks(); batch_state(); prof.state += ticks() - ts; }
    if (st.kind != K_DRAW || st.sc || (st.d.fbw != 10 && !st.c.target) || fr->nc >= GFX_MAXC || st.c.tex < GFX_TEXTURES && slot_kind[st.c.tex]) return 0;
    base = c = fr->nv; g = &fr->v[c]; x = x0 = fr->ix + fr->ni; tri0 = fr->ni; zero = (u8 *)(((size_t)g + 127) & ~(size_t)127); zx = (u8 *)(((size_t)x + 127) & ~(size_t)127); teto = GFX_MAXV;
    {
        const V4 K = v_load(stv.k), O = v_load(stv.o), LM = v_load(lim), MM = (V4)m_load(mi); const M4 WM = m_load(ZW_[1]);
        static GVtx nada[4] __attribute__((aligned(16))); GVtx *ha = nada; V4 p0 = O, q0 = O, r0 = O, s0 = O, p1 = O, q1 = O, r1 = O, s1 = O;   /* a volta anterior: cor e inteiros em p0, posicao pela metade em p1 */
        for (;;) {                                   /* uma tira por volta; n pontos a partir de a */
            const u8 *const fim = a + n * 48; const u32 *const xa = x; s32 m0 = -1, m1 = -1, m2 = 0, m3 = 0, k = (s32)n; u32 i = c - 2; const u8 *b = a; GVtx *h = g; u32 w;
            if (n < 3 || c + n * 3 > teto || tri0 + (u32)(x - x0) + n * 3 + 64 > teto || rd4(a + 8) == 0x3f800000u) break;   /* q = 1: placar e textos, que nao podem ser indexados */
            do {                                     /* quatro pontos por volta, os que sobram inclusive: o que passar do fim e regravado depois. As contas de uma volta terminam na seguinte, mesmo de outra tira. */
                V4 p, q, r, s, t0, t1, t2, t3;
                line_ahead(b + ADIANTE); line_ahead(b + ADIANTE + 128); if (zero < (u8 *)(h + 4)) { line_fresh(zero); zero += 128; } if (zx < (u8 *)x + 128) { line_fresh(zx); zx += 128; }
                if (k < 4) { m3 = -1; if (k < 3) m2 = -1; if (k < 2) m1 = -1; }
                p = pos_cor(v_load((const float *)(b + 32)), v_load((const float *)(b + 16))); q = pos_cor(v_load((const float *)(b + 80)), v_load((const float *)(b + 64))); r = pos_cor(v_load((const float *)(b + 128)), v_load((const float *)(b + 112))); s = pos_cor(v_load((const float *)(b + 176)), v_load((const float *)(b + 160)));
                t0 = v_loadle(b); t1 = v_loadle(b + 48); t2 = v_loadle(b + 96); t3 = v_loadle(b + 144);
                p1 = v_mul(p1, K); q1 = v_mul(q1, K); r1 = v_mul(r1, K); s1 = v_mul(s1, K); JUNTOS(p1, q1, r1, s1)
                #define INDICE(j, m) x[0] = i + (j); x[1] = i + (j) + 1; x[2] = i + (j) + 2; x = (u32 *)((u8 *)x + (12 & ~(((s32)(s8)b[48 * (j) + 45] >> 31) | m)));   /* sempre gravado; so anda se o triangulo vale */
                INDICE(0, m0) INDICE(1, m1)
                p1 = v_add(p1, O); q1 = v_add(q1, O); r1 = v_add(r1, O); s1 = v_add(s1, O); JUNTOS(p1, q1, r1, s1)
                INDICE(2, m2) INDICE(3, m3)
                #undef INDICE
                p1 = v_min(p1, LM); q1 = v_min(q1, LM); r1 = v_min(r1, LM); s1 = v_min(s1, LM); JUNTOS(p1, q1, r1, s1)
                v_store(&h[0].s, t0); v_store(&h[1].s, t1); v_store(&h[2].s, t2); v_store(&h[3].s, t3);
                v_store(&ha[0].x, v_sel(p1, p0, WM)); v_store(&ha[1].x, v_sel(q1, q0, WM)); v_store(&ha[2].x, v_sel(r1, r0, WM)); v_store(&ha[3].x, v_sel(s1, s0, WM));
                p0 = p; q0 = q; r0 = r; s0 = s; p1 = v_itof(v_and(p, MM)); q1 = v_itof(v_and(q, MM)); r1 = v_itof(v_and(r, MM)); s1 = v_itof(v_and(s, MM)); ha = h;
                b += 192; h += 4; i += 4; k -= 4; m0 = m1 = 0;
            } while (k > 0);
            if (x != xa) { g += n; c += n; }         /* nenhum triangulo: os pontos nao entram */
            pontos += n; etiq++; gasto += 1 + n * 3; ult = fim - 48; a = fim + 16;
            if (gasto >= qwc) break;
            w = rd4(fim); n = w & 0x7fff; if (rd4(fim + 4) != marca || (rd4(fim + 8) & 0xfff) != regs || !(marca & 0x4000) || !n || gasto + 1 + n * 3 > qwc) break;
        }
        p1 = v_min(v_add(v_mul(p1, K), O), LM); q1 = v_min(v_add(v_mul(q1, K), O), LM); r1 = v_min(v_add(v_mul(r1, K), O), LM); s1 = v_min(v_add(v_mul(s1, K), O), LM);
        v_store(&ha[0].x, v_sel(p1, p0, WM)); v_store(&ha[1].x, v_sel(q1, q0, WM)); v_store(&ha[2].x, v_sel(r1, r0, WM)); v_store(&ha[3].x, v_sel(s1, s0, WM));
    }
    if (!etiq) return 0;
    {   /* o que o caminho comum deixaria: a fila de pontos so se nao vier outra primitiva logo depois */
        const u8 *const e = ult + 48; const u32 tris = (u32)(x - x0); a = ult;
        if (gasto < qwc && nova_prim(e)) nv = 0; else { Vtx *q; int i; s64 w[2][3]; for (i = 0; i < 2; i++) { const u8 *r = a - 48 + 48 * i; w[i][0] = rd4(r + 32) & 0xffff; w[i][1] = rd4(r + 36) & 0xffff; w[i][2] = rd4(r + 40); q = &vq[i]; *(u32 *)&q->s = rd4(r); *(u32 *)&q->t = rd4(r + 4); *(u32 *)&q->q = rd4(r + 8); q->argb = (u32)r[28] << 24 | (u32)r[16] << 16 | (u32)r[20] << 8 | r[24]; q->u = q->v = 0; }
            HOLD(w); for (i = 0; i < 2; i++) { q = &vq[i]; q->x = (float)(double)w[i][0] * 0.0625f; q->y = (float)(double)w[i][1] * 0.0625f; q->z = (double)w[i][2]; } nv = 2; }
        *(u32 *)&cur_q = *(u32 *)&st_q = rd4(a + 8); R[2] = rd4(a) | (u64)rd4(a + 4) << 32; R[1] = (u64)(a[16] | (u32)a[20] << 8 | (u32)a[24] << 16 | (u32)a[28] << 24);
        gs_stats.vertices += pontos; gs_stats.drawn += tris / 3; gs_stats.writes += pontos * 3 + etiq - 1; gs_stats.tags += etiq - 1; gs_stats.prims += etiq - 1; prof.pontos += pontos;
        if (tris) {
            l = fr->nc ? &fr->c[fr->nc - 1] : 0;
            if (l && !l->copy && l->icount && l->first + l->count == base && l->ifirst + l->icount == fr->ni && same_state(l, &st.c)) { l->count += c - base; l->icount += tris; }
            else { fr->c[fr->nc] = st.c; fr->c[fr->nc].first = base; fr->c[fr->nc].count = c - base; fr->c[fr->nc].ifirst = fr->ni; fr->c[fr->nc++].icount = tris; }
            fr->nv = c; fr->ni += tris;
        }
    }
    return gasto;
}
static u32 tiras_(const u8 *t, u32 n, u32 qwc) { static u32 vez; u32 r; if (++vez & 7) return tiras(t, n, qwc); { const u64 t0 = ticks(); r = tiras(t, n, qwc); prof.fast += (ticks() - t0) * 8; } return r; }
static void target_covered(u32 bp) { int i; for (i = 1; i <= GFX_TARGETS; i++) if (target[i].w && target[i].bp == bp) target[i].w = 0; }   /* a memoria do alvo recebeu outra coisa */
/* Tela 16:9. A camada 2D do jogo (q = 1, z de 0,29 a 0,41) foi feita para 4:3:
 * menus: o fundo vai ate as bordas; titulo: tudo se alarga, menos logotipo e textos; fase: o placar do alto vai para os cantos.
 * Letras que o jogo guardava fora da tela 4:3 continuam escondidas. */
enum { HUD_SHIFT_PCT = 22 };
static int flat(const GFrame *f, const GCmd *c, float near) { u32 k; for (k = 0; k < c->count; k += 1 + c->count / 16) { const GVtx *v = &f->v[c->first + k]; if (v->q != 1 || v->z < near || v->z > 0.41f) return 0; } return c->count > 0; }
static void widen(GFrame *f) {
    u32 i, k; float mx = 0, my = 0, m; int sky = 0, panel = 0, hud = 0;
    for (i = 0; i < f->nc; i++) { const GCmd *c = &f->c[i]; if (!c->copy && !c->target && c->tex < GFX_TEXTURES && slot_kind[c->tex] & IMG_BACK) { sky |= slot_kind[c->tex] & IMG_SKY; panel |= slot_kind[c->tex] & IMG_PANEL; for (k = 0; k < c->count; k++) { mx = fmaxf(mx, fabsf(f->v[c->first + k].x)); my = fmaxf(my, fabsf(f->v[c->first + k].y)); } } }
    for (i = 0; i < f->nc; i++) hud |= f->c[i].tex < GFX_TEXTURES && slot_kind[f->c[i].tex] & IMG_HUD;
    mx = mx > 0.6f && mx < 0.99f ? 1.004f / mx : 1; my = my > 0.8f && my < 0.999f ? 1.004f / my : 1;
    if (panel) mx = 1.004f / 0.85f;                  /* equipamento: entra deslizando por cima da fase; largura fixa, e o placar fica onde o jogo o desenha nessa tela */
    for (i = 0; i < f->nc; i++) {
        const GCmd *c = &f->c[i]; GVtx *v = f->v + c->first; int kind; if (c->copy || c->target || c->tex >= GFX_TEXTURES && c->tex != GTEX_SCENE) continue;
        kind = c->tex < GFX_TEXTURES ? slot_kind[c->tex] : 0;
        if (kind & IMG_FONT) { for (k = 0; k + 2 < c->count; k += 3) if (v[k].x > 0.77f && v[k + 1].x > 0.77f && v[k + 2].x > 0.77f || v[k].x < -0.77f && v[k + 1].x < -0.77f && v[k + 2].x < -0.77f) v[k + 1] = v[k + 2] = v[k]; continue; }
        if (kind & IMG_BACK) { for (k = 0; k < c->count; k++) { v[k].x *= mx; v[k].y *= my; } continue; }
        if (mx != 1) {
            if (sky) { if (slot_big[c->tex < GFX_TEXTURES ? c->tex : 0] || !flat(f, c, 0.29f)) continue; for (k = 0; k < c->count; k++) { v[k].x *= mx; if (c->tex == GTEX_SCENE) v[k].s = 0.5f + (v[k].s - 0.5f) * mx; } continue; }
            if ((c->icount ? c->icount : c->count) > 600) continue; for (m = 0, k = 0; k < c->count; k++) m = fmaxf(m, fabsf(v[k].x)); if (fabsf(m * mx - 1.004f) < 0.012f) for (k = 0; k < c->count; k++) v[k].x *= mx;   /* outra camada com a largura do fundo */
        } else if (hud && c->tex && c->count < 1200 && flat(f, c, 0.2f))   /* a barra do chefe, a 0,209, vem no mesmo lote do placar */
            for (k = 0; k + 2 < c->count; k += 3) { const float cx = v[k].x + v[k + 1].x + v[k + 2].x, cy = v[k].y + v[k + 1].y + v[k + 2].y; if (cy > 1.2f && cx != 0) { m = cx < 0 ? -HUD_SHIFT_PCT * 0.01f : HUD_SHIFT_PCT * 0.01f; v[k].x += m; v[k + 1].x += m; v[k + 2].x += m; } }
    }
}
/* Uma linha de texto com a fonte do jogo (medidas em 0x250ba0), centrada; unit: tamanho em pixels de 720p; y: linha de base, de -1 a 1. */
static u32 text_line(GVtx *g, const u8 *glyphs, const char *t, float unit, float y, u32 max) {
    const float ux = unit / 1280, uy = unit / 720;   /* a tabela da meia largura, meia altura e centro */ float x = 0; u32 n = 0, pass; const char *q;
    for (pass = 0; pass < 2; pass++) for (q = t, x = pass ? -x * 0.5f : 0; *q; q++) {
        const u32 c = (u8)*q; const u8 *e; float m[7]; int k; if (c == '=' || c == '~') continue; if (c <= 33 && c != 33 || c == 160 || c > 252) { x += ux; continue; }
        e = glyphs + (c - 33) * 32; for (k = 0; k < 8; k++) if (k != 3) { u32 v; memcpy(&v, e + k * 4, 4); m[k - (k > 3)] = u2f(LE32(v)); } if (m[0] <= 0 || m[0] > 4) continue;
        if (pass && n + 6 <= max) for (k = 0; k < 6; k++) { static const u8 o[6] = { 0, 1, 2, 2, 1, 3 }; GVtx *v = g + n++; const int r = o[k] & 1, b = o[k] >> 1; memset(v, 0, sizeof *v); v->x = x + (r ? 2 * m[0] * ux : 0); v->y = y + (m[2] + (b ? -m[1] : m[1])) * uy; v->argb = 0x80ffffff; v->s = r ? m[5] : m[3]; v->t = b ? m[4] : m[6]; v->q = 1; }
        x += 2 * m[0] * ux;
    }
    return n;
}
void gfx_video_frame(int slot, int w, int h, const u8 *glyphs, const char *text, const char *hint) {
    GFrame *f = fr ? fr : gfx_next(); int k; float y = (float)h / 448 > 0.9f ? 1.0f : 1.0954f;   /* os filmes de 640x368 enchem a tela larga: sobra um pouco em cima e embaixo */ fr = 0; scene.on = 0; st.valid = 0; if (!f) return; f->nv = f->nc = 0; (void)w;
    if (slot >= 0) {
        GCmd *c = f->c; memset(c, 0, sizeof *c); c->count = 6; c->tex = (u16)(GFX_TEXTURES + slot); c->color_write = 1; c->clamp_s = c->clamp_t = 1; c->aref = -1; c->tcc = 1; f->nc = 1; f->nv = 6;
        for (k = 0; k < 6; k++) { static const u8 o[6] = { 0, 1, 2, 2, 1, 3 }; GVtx *g = &f->v[k]; const int r = o[k] & 1, b = o[k] >> 1; memset(g, 0, sizeof *g); g->x = r ? 1.0f : -1.0f; g->y = b ? -y : y; g->argb = 0x80808080; g->s = (float)r; g->t = (float)b; g->q = 1; }
        if (text || hint) { c = f->c + 1; memset(c, 0, sizeof *c); c->first = 6; if (text) c->count = text_line(f->v + 6, glyphs, text, 19, -0.86f, 1200); if (hint) c->count += text_line(f->v + 6 + c->count, glyphs, hint, 14, 0.86f, 600); c->tex = GFX_TEXTURES + GFX_VIDEO; c->color_write = 1; c->clamp_s = c->clamp_t = 1; c->aref = -1; c->tcc = 1; c->blend = GB_ALPHA; f->nv += c->count; f->nc = c->count ? 2 : 1; }
    }
    f->id = frame_no++; gfx_submit(f);
}
/* Contador de golpes em portugues: "GOLPE" quando e um so (32 linhas acima na textura), e a palavra 1,4 vez mais larga, porque "HIT" tinha um espaco curto. */
/* O que um triangulo mostra: 1 a palavra, 2 o numero 1, 3 outro numero, 0 o resto (faiscas, rastros sem area). As coordenadas dao voltas inteiras (s ou t negativos). */
static int hit_part(const GVtx *v) {
    const float area = (v[1].x - v->x) * (v[2].y - v->y) - (v[2].x - v->x) * (v[1].y - v->y); float s = (v->s + v[1].s + v[2].s) / 3, t = (v->t + v[1].t + v[2].t) / 3, dt = fmaxf(fmaxf(v->t, v[1].t), v[2].t) - fminf(fminf(v->t, v[1].t), v[2].t);
    if (fabsf(area) < 1e-5f || v->q != 1) return 0;
    s = (s - floorf(s)) * 256; t = (t - floorf(t)) * 128;
    if (s < 71) return t > 48 && t < 80 && dt < 0.3f ? 1 : 0;
    return s > 107 && s < 146 && t < 60 ? 2 : 3;
}
static void words_pt(GFrame *f) {
    u32 i, k, j; float x0 = 9, d0 = 9, d1 = -9, dw = 0; int one = 1, any = 0, digits = 0;
    #define EACH_HIT for (i = 0; i < f->nc; i++) if (!f->c[i].copy && !f->c[i].target && f->c[i].tex < GFX_TEXTURES && slot_kind[f->c[i].tex] & IMG_HIT) for (k = 0; k + 2 < f->c[i].count; k += 3)
    EACH_HIT {
        const GVtx *v = f->v + f->c[i].first + k; const int p = hit_part(v); float a = 9, b = -9; if (!p) continue;
        for (j = 0; j < 3; j++) { a = fminf(a, v[j].x); b = fmaxf(b, v[j].x); }
        if (p == 1) { any = 1; x0 = fminf(x0, a); } else { digits = 1; if (p == 3) one = 0; d0 = fminf(d0, a); d1 = fmaxf(d1, b); dw = fmaxf(dw, b - a); }
    }
    if (!any) return; if (!digits || d1 - d0 > dw * 1.3f) one = 0;   /* 11 tambem e plural */
    EACH_HIT { GVtx *v = f->v + f->c[i].first + k; if (hit_part(v) == 1) for (j = 0; j < 3; j++) { v[j].x = x0 + (v[j].x - x0) * 1.4f; if (one) v[j].t -= 32.0f / 128; } }
}
/* Titulo e menu principal: versao e autoria embaixo, com a fonte que o jogo ja usa ali; vai logo depois do ultimo texto, entao escurece junto com a tela. */
const u8 *credit_glyphs; const char *credit_text;
static void credit(GFrame *f) {
    u32 i, n, last = 0, k; int sky = 0; const char *const t = credit_text; if (!t || !credit_glyphs || f->nc >= GFX_MAXC || f->nv + 600 > GFX_MAXV) return;
    for (i = 0; i < f->nc; i++) { const GCmd *c = &f->c[i]; if (c->copy || c->target || c->tex >= GFX_TEXTURES) continue; if (slot_kind[c->tex] & IMG_SKY) sky = 1; if (slot_kind[c->tex] & IMG_FONT && c->count) last = i + 1; }
    if (!sky || !last) return;
    if (!(n = text_line(f->v + f->nv, credit_glyphs, t, 13, -0.905f, 600))) return;
    { const float z = f->v[f->c[last - 1].first].z; for (k = 0; k < n; k++) { GVtx *v = &f->v[f->nv + k]; v->z = z; v->argb = k + 6 * 6 >= n ? 0x80f05818 : 0x80c09830; } }   /* dourado, e o nome (6 letras) em laranja; 0x80 vale 1,0 */
    memmove(f->c + last + 1, f->c + last, (f->nc - last) * sizeof *f->c); f->c[last] = f->c[last - 1]; f->c[last].first = f->nv; f->c[last].count = n; f->nv += n; f->nc++;
}
void gfx_flip(void) { if (gs_mode && fr && fr->nc) { widen(fr); words_pt(fr); credit(fr); fr->id = frame_no++; gfx_submit(fr); fr = 0; scene.on = 0; st.valid = 0; } }

static void vertex(u32 xy, u32 yy, double z, u32 fog, int draw) {
    Vtx v; u64 c = R[1], uv = R[3]; int type = prim & 7, need; Draw d;
    static const char needs[8] = { 1, 2, 2, 3, 3, 3, 2, 0 };
    if (gs_mode) {
        Vtx *n = &vq[nv]; gs_stats.vertices++; need = needs[type]; if (!need) return;
        s64 w[4]; w[0] = xy; w[1] = yy; w[2] = uv & 0x3fff; w[3] = uv >> 16 & 0x3fff; HOLD(w);
        n->z = z; n->argb = (u32)(c >> 24 & 255) << 24 | (u32)(c & 255) << 16 | (u32)(c >> 8 & 255) << 8 | (u32)(c >> 16 & 255);
        n->s = u2f((u32)R[2]); n->t = u2f((u32)(R[2] >> 32)); n->q = cur_q;
        n->x = (float)(double)w[0] * 0.0625f; n->y = (float)(double)w[1] * 0.0625f; n->u = (float)(double)w[2] * 0.0625f; n->v = (float)(double)w[3] * 0.0625f;
        if (++nv < need) return;
        if (draw && gs_draw) { gs_stats.drawn++; batch(need, type); }
        if (type == 4) { vq[0] = vq[1]; vq[1] = vq[2]; nv = 2; } else if (type == 5) { vq[1] = vq[2]; nv = 2; } else if (type == 2) { vq[0] = vq[1]; nv = 1; } else nv = 0;
        return;
    }
    v.x = (float)xy / 16; v.y = (float)yy / 16; v.z = z; v.f = (float)fog; v.r = (float)(c & 255); v.g = (float)(c >> 8 & 255); v.b = (float)(c >> 16 & 255); v.a = (float)(c >> 24 & 255);
    v.s = u2f((u32)R[2]); v.t = u2f((u32)(R[2] >> 32)); v.q = cur_q; v.u = (float)(uv & 0x3fff) / 16; v.v = (float)(uv >> 16 & 0x3fff) / 16;
    gs_stats.vertices++; need = needs[type]; if (!need) return;
    vq[nv++] = v; if (nv < need) return;
    if (draw && gs_draw) {
        setup(&d); gs_stats.drawn++;
        if (prim == 0x4e && d.afail == 1 && getenv("PS2_FADE")) { printf("FADE vb=%u alpha=%g\n", hw_stats.vblanks, v.a); if (*getenv("PS2_FADE") == '0') { nv = 0; return; } }   /* diagnostico: PS2_FADE=0 pula o fade */
        if (gs_trace) printf("DES %u tipo%d prim=%03x fb=%x/%u/%u z=%x msk=%x zte%u.%u tex=%x/%u/%u %dx%d tfx%u abe%u:%llx at%u.%u.%u rgba=%g,%g,%g,%g v0=(%.1f,%.1f) v1=(%.1f,%.1f) z=%g q=%g uv=%g,%g st=%g,%g sc=%d,%d,%d,%d\n", gs_stats.drawn, type, prim, d.fbp, d.fbw, d.fpsm, d.zbp, d.fbmsk, d.zte, d.ztst, d.t.bp, d.t.bw, d.t.psm, d.t.w, d.t.h, d.tfx, d.abe, (unsigned long long)d.alpha, d.at, d.atst, d.aref,
            v.r, v.g, v.b, v.a, vq[0].x - d.ox, vq[0].y - d.oy, v.x - d.ox, v.y - d.oy, v.z, v.q, v.u, v.v, v.s, v.t, d.x0, d.y0, d.x1, d.y1);
        if (need == 3) { triangle(&d, &vq[0], &vq[1], &vq[2]); }
        else if (type == 6) sprite(&d, &vq[0], &vq[1]);
        else if (need == 2) line(&d, &vq[0], &vq[1]);
        else { int x = (int)(v.x - d.ox), y = (int)(v.y - d.oy); if (x >= d.x0 && x <= d.x1 && y >= d.y0 && y <= d.y1) pixel(&d, x, y, v.z, v.u, v.v, v.r, v.g, v.b, v.a, v.f); }
    }
    if (type == 4) { vq[0] = vq[1]; vq[1] = vq[2]; nv = 2; } else if (type == 5) { vq[1] = vq[2]; nv = 2; } else if (type == 2) { vq[0] = vq[1]; nv = 1; } else nv = 0;
}

static void copy_local(void) {
    { int i; memset(clut_from, 0, sizeof clut_from); for (i = 0; i < PALS; i++) pals[i].from = 0; }
    u32 sbp = R[0x50] & 0x3fff, sbw = R[0x50] >> 16 & 63, spsm = R[0x50] >> 24 & 63, sx = R[0x51] & 0x7ff, sy = R[0x51] >> 16 & 0x7ff, x, y;
    for (y = 0; y < tx.h; y++) for (x = 0; x < tx.w; x++) put(tx.dbp, tx.dbw, tx.dpsm, tx.sx + x, tx.sy + y, get(sbp, sbw, spsm, sx + x, sy + y));
}
extern int gs_mode;
static void image(const u8 *p, u32 n) {
    u32 bits;
    if (!tx.on) return;
    if (gs_mode) { image_gather(p, n); return; }
    switch (tx.dpsm) { case CT32: case Z32: bits = 32; break; case CT24: case Z24: bits = 24; break; case CT16: case CT16S: case Z16: case Z16S: bits = 16; break; case T8: case T8H: bits = 8; break; default: bits = 4; }
    while (n) {
        u32 v;
        if (bits == 4) { v = tx.nacc ? *p >> 4 : *p & 15; if (tx.nacc) { p++; n--; } tx.nacc ^= 1; }
        else { tx.acc |= (u32)*p++ << tx.nacc; n--; tx.nacc += 8; if (tx.nacc < bits) continue; v = tx.acc; tx.acc = tx.nacc = 0; }
        put(tx.dbp, tx.dbw, tx.dpsm, tx.sx + tx.x, tx.sy + tx.y, v);
        if (++tx.x >= tx.w) { tx.x = 0; if (++tx.y >= tx.h) { tx.on = 0; return; } }
    }
}
static void gs_write(u32 r, u64 v) {
    r &= 255; gs_stats.writes++;
    if (gs_mode && r > 5 && r != 0x0a && r != 0x0c && r != 0x0d && r != 0x3f && r != 0x61 && (R[r] != v || r == 0x53)) state_changed();
    R[r] = v;
    switch (r) {
    case 0x00: { const u32 before = prim; prim = (R[0x1a] & 1) || !ready ? (u32)v & 0x7ff : ((u32)v & 7) | ((u32)R[0x1b] & 0x7f8); nv = 0; gs_stats.prims++; if (((before ^ prim) & 0x7f0)) state_changed(); break; }
    case 0x01: cur_q = u2f((u32)(v >> 32)); break;
    case 0x04: vertex(v & 0xffff, v >> 16 & 0xffff, (double)(v >> 32 & 0xffffff), (u32)(v >> 56), 1); break;
    case 0x05: vertex(v & 0xffff, v >> 16 & 0xffff, (double)(v >> 32), fogv, 1); break;
    case 0x0c: vertex(v & 0xffff, v >> 16 & 0xffff, (double)(v >> 32 & 0xffffff), (u32)(v >> 56), 0); break;
    case 0x0d: vertex(v & 0xffff, v >> 16 & 0xffff, (double)(v >> 32), fogv, 0); break;
    case 0x0a: fogv = (u32)(v >> 56); break;
    case 0x06: case 0x07: { const u64 t = ticks(); const u32 cv = clut_ver; load_clut(v); if (clut_ver != cv) state_changed(); prof.clut += ticks() - t; } break;
    case 0x16: case 0x17: { u64 k = 0xffffffe003f00000ull; k = (R[r - 0x10] & ~k) | (v & k); { const u64 t = ticks(); const u32 cv = clut_ver; if (R[r - 0x10] != k) state_changed(); R[r - 0x10] = k; load_clut(k); if (clut_ver != cv) state_changed(); prof.clut += ticks() - t; } break; }
    case 0x1b: if (!(R[0x1a] & 1)) prim = (prim & 7) | ((u32)v & 0x7f8); break;
    case 0x53:
        tx.dbp = R[0x50] >> 32 & 0x3fff; tx.dbw = R[0x50] >> 48 & 63; tx.dpsm = R[0x50] >> 56 & 63; tx.sx = R[0x51] >> 32 & 0x7ff; tx.sy = R[0x51] >> 48 & 0x7ff;
        tx.w = R[0x52] & 0xfff; tx.h = R[0x52] >> 32 & 0xfff; tx.x = tx.y = tx.acc = tx.nacc = 0; tx.on = (v & 3) == 0; gs_stats.images++; if (gs_mode && tx.on) upload_begin(); if ((v & 3) == 2) copy_local(); break;
    case 0x54: { u8 b[8]; int i; for (i = 0; i < 8; i++) b[i] = (u8)(v >> i * 8); image(b, 8); break; }
    case 0x61: gs_stats.finish++; break;
    }
}
static void packed(u32 r, Q q) {
    switch (r) {
    case 1: R[1] = (q.lo & 255) | (q.lo >> 32 & 255) << 8 | (q.hi & 255) << 16 | (q.hi >> 32 & 255) << 24; cur_q = st_q; gs_stats.writes++; break;
    case 2: R[2] = q.lo; st_q = u2f((u32)q.hi); gs_stats.writes++; break;
    case 3: R[3] = (q.lo & 0x3fff) | (q.lo >> 32 & 0x3fff) << 16; gs_stats.writes++; break;
    case 4: vertex((u32)q.lo & 0xffff, (u32)(q.lo >> 32) & 0xffff, (double)(q.hi >> 4 & 0xffffff), (u32)(q.hi >> 36) & 255, !(q.hi >> 47 & 1)); break;
    case 5: vertex((u32)q.lo & 0xffff, (u32)(q.lo >> 32) & 0xffff, (double)(q.hi & 0xffffffffu), fogv, !(q.hi >> 47 & 1)); break;
    case 10: fogv = (u32)(q.hi >> 36) & 255; break;
    case 14: gs_write((u32)q.hi & 255, q.lo); break;
    case 15: break;
    default: gs_write(r, q.lo);
    }
}
typedef struct { u32 nloop, nreg, flg, pos; u64 regs; } Path;   /* um pacote pode continuar na transferencia seguinte */
static Path paths[3];
static u64 rd64(const u8 *p) { u64 x; memcpy(&x, p, 8); return LE64(x); }
void gs_packet(int path, const u8 *a, u32 qwc) { if (fila_on) fila_gs(path, a, qwc); else gs_run(path, a, qwc); }
/* O relogio e lido em uma chamada de cada oito: sao milhares por quadro. */
static int rapido(const u8 *a, u32 n, int fog, int novo) { static u32 vez; int r; if (++vez & 7) r = fast_triangles(a, n, fog, novo); else { const u64 t = ticks(); r = fast_triangles(a, n, fog, novo); prof.fast += (ticks() - t) * 8; } prof.pontos += r ? n : 0; return r; }
void gs_run(int path, const u8 *a, u32 qwc) {
    Path *P = &paths[path]; u64 t0 = ticks(); int tried = 0;   /* 1: o caminho rapido ja recusou este pacote */ if (!ready) init();
    for (; qwc; a += 16, qwc--) {
        Q q; q.lo = rd64(a); q.hi = rd64(a + 8);
        if (!P->nloop) {
            P->nloop = (u32)q.lo & 0x7fff; P->flg = q.lo >> 58 & 3; P->nreg = q.lo >> 60 & 15; if (!P->nreg) P->nreg = 16; P->regs = q.hi; P->pos = 0; gs_stats.tags++;
            if (P->nloop && !P->flg && (q.lo >> 46 & 1)) gs_write(0, q.lo >> 47 & 0x7ff);
            st_q = 1; tried = 0;
            if (gs_mode && !P->flg && P->nloop && P->nreg > 1) {   /* o pacote inteiro esta aqui: sem passar pelo estado do caminho */
                const u32 nl = P->nloop, nr = P->nreg, tam = nl * nr, rg = (u32)q.hi & 0xfff; u32 k;
                if (tam < qwc) {
                    const u8 *const b = a + 16, *const e = b + tam * 16; const int novo = tam + 1 < qwc && nova_prim(e);
                    if (nr == 3 && rg == 0x512 && (prim & 7) == 4 && (k = tiras_(a, nl, qwc))) { P->nloop = 0; a += (k - 1) * 16; qwc -= k - 1; continue; }
                    if (nr == 3 && (rg == 0x512 || rg == 0x412) && rapido(b, nl, rg == 0x412, novo)) { P->nloop = 0; a = e - 16; qwc -= tam; continue; }
                    if (pacote(b, nl, nr, q.hi, novo)) { P->nloop = 0; a = e - 16; qwc -= tam; continue; }
                    tried = nr == 3;
                }
            }
            continue;
        }
        if (P->flg == 0 && P->nreg == 3 && !P->pos && gs_mode && qwc >= 3 && ((u32)P->regs & 0xeff) == 0x412) {   /* 0x412: XYZF2; 0x512: XYZ2 */
            const u32 fog = ((u32)P->regs >> 8 & 15) == 4, n = P->nloop < qwc / 3 ? P->nloop : qwc / 3;
            if (((u32)P->regs >> 8 & 15) >= 4 && ((u32)P->regs >> 8 & 15) <= 5 && rapido(a, n, (int)fog, 0)) { P->nloop -= n; a += (n * 3 - 1) * 16; qwc -= n * 3 - 1; continue; }
            tried = 1;
        }
        if (P->flg == 0 && P->nreg == 4 && !P->pos && (P->regs & 0xffff) == 0x5252 && gs_mode && qwc >= 4 && P->nloop >= 2) {   /* ST e XYZ2, sem cor por ponto */
            static u8 t[64 * 48] __attribute__((aligned(16))); u32 n = P->nloop < qwc / 4 ? P->nloop : qwc / 4, k, *w = (u32 *)t; const u32 *r = (const u32 *)a; const u64 r1 = R[1]; const float q0 = cur_q;
            const u32 cr = LE32((u32)r1 & 255), cg = LE32((u32)r1 >> 8 & 255), cb = LE32((u32)r1 >> 16 & 255), ca = LE32((u32)r1 >> 24 & 255), cq = LE32(f2u(q0)); int ok; if (n > 32) n = 32;   /* sem RGBAQ, o Q nao muda */
            for (k = 0; k < n * 2; k++, r += 8, w += 12) { w[0] = r[0]; w[1] = r[1]; w[2] = cq; w[3] = r[3]; w[4] = cr; w[5] = cg; w[6] = cb; w[7] = ca; w[8] = r[4]; w[9] = r[5]; w[10] = r[6]; w[11] = r[7]; }
            flat_ok = 1; ok = fast_triangles(t, n * 2, 0, 0); flat_ok = 0;
            if (ok) { R[1] = r1; cur_q = q0; st_q = u2f(rd4(a + (n * 4 - 2) * 16 + 8)); P->nloop -= n; a += (n * 4 - 1) * 16; qwc -= n * 4 - 1; continue; }
            tried = 1;
        }
        if (P->flg == 0) {                          /* o resto do pacote, com a posicao em registradores */
            const u64 regs = P->regs; const u32 nreg = P->nreg; u32 pos = P->pos, left = P->nloop;
            if (nreg == 1 && ((u32)regs & 15) == 14) for (;;) { gs_write((u32)q.hi & 255, q.lo); if (!--left || qwc == 1) break; a += 16; qwc--; if (!((size_t)a & 127)) line_ahead(a + 384); q.lo = rd64(a); q.hi = rd64(a + 8); }
            else for (;;) { packed((u32)(regs >> pos * 4) & 15, q); if (++pos == nreg) { pos = 0; left--; if (!tried && (nreg == 3 || nreg == 4)) break; } if (!left || qwc == 1) break; a += 16; qwc--; if (!((size_t)a & 127)) line_ahead(a + 384); q.lo = rd64(a); q.hi = rd64(a + 8); }
            P->pos = pos; P->nloop = left;
        }
        else if (P->flg == 1) { int i; for (i = 0; i < 2 && P->nloop; i++) { u32 r = P->regs >> P->pos * 4 & 15; if (r < 14) gs_write(r, i ? q.hi : q.lo); if (++P->pos == P->nreg) { P->pos = 0; P->nloop--; } } }
        else { const u32 n = P->nloop < qwc ? P->nloop : qwc; image(a, n * 16); gs_stats.image_bytes += n * 16; P->nloop -= n; a += (n - 1) * 16; qwc -= n - 1; }
    }
    prof.gs += ticks() - t0;
}

/* Copia a imagem exibida para rgb (0x00RRGGBB por pixel). Devolve 0 se nao ha saida ligada. */
int gs_frame(u32 *rgb, int maxw, int maxh, int *w, int *h) {
    int lace, k = gs_priv(0x00) >> 1 & 1 ? 1 : gs_priv(0x00) & 1 ? 0 : -1, x, y; u64 fb, ds; u32 fbp, fbw, psm, dbx, dby;
    if (k < 0) return 0;
    fb = gs_priv(k ? 0x90 : 0x70); ds = gs_priv(k ? 0xa0 : 0x80); fbp = ((u32)fb & 511) * 32; fbw = fb >> 9 & 63; psm = fb >> 15 & 31; dbx = fb >> 32 & 0x7ff; dby = fb >> 43 & 0x7ff;
    *w = (int)((ds >> 32 & 0xfff) + 1) / (int)((ds >> 23 & 15) + 1); *h = (int)((ds >> 44 & 0x7ff) + 1) / (int)((ds >> 27 & 3) + 1); if (*w > maxw) *w = maxw; if (*h > maxh) *h = maxh;
    if (!ready) return 0;
    lace = (gs_priv(0x20) & 3) == 3;                 /* SMODE2: entrelacado em modo FRAME, cada campo le o buffer inteiro */
    for (y = 0; y < *h; y++) for (x = 0; x < *w; x++) {
        u32 p = get(fbp, fbw, psm, dbx + x, dby + (lace ? y >> 1 : y)); if (psm == CT16 || psm == CT16S) p = expand16(p);
        rgb[y * *w + x] = (p & 255) << 16 | (p & 0xff00) | (p >> 16 & 255);
    }
    return 1;
}

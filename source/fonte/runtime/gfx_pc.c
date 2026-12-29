#ifndef __XSDK__
/* Desenho dos lotes no PC, em software e na resolucao do Xbox (960x720 de imagem): confere a traducao do GS. */
#include <stdio.h>
#include <stdlib.h>
#include "gfx.h"
#include "sistema.h"
#include "hd.h"
enum { SW = 1280, SH = 720 };
static void *_aligned_alloc_(size_t n) { char *p = malloc(n + 16); return p + (16 - ((size_t)p & 15)); }
static struct { int w, h; u32 *p; } tex[GFX_TEXTURES + GFX_VIDEO + 1]; static u32 *screen, *scn; static float *zb; static u8 *stb; static u32 *tgt[GFX_TARGETS + 1]; static GFrame frames[2]; static int which; int gfx_pc_draw = 1, gfx_pc_near = 1;
int gfx_tex_create(int s, int w, int h, const u32 *p) {
    if (getenv("PS2_TEXTURAS")) { char n[160]; static int k; FILE *f; snprintf(n, sizeof n, "%s/%03d_%dx%d.raw", getenv("PS2_TEXTURAS"), k++, w, h); if ((f = fopen(n, "wb"))) { fwrite(p, 4, (size_t)w * h, f); fclose(f); } }
    tex[s].w = w; tex[s].h = h; tex[s].p = malloc((size_t)w * h * 4); memcpy(tex[s].p, p, (size_t)w * h * 4); return 1; }
void gfx_tex_free(int s) { free(tex[s].p); tex[s].p = 0; }
int gfx_video(int s, int w, int h, const u32 *p) { int i; if (s < 0) { for (i = 0; i <= GFX_VIDEO; i++) gfx_tex_free(GFX_TEXTURES + i); return 1; } gfx_tex_free(GFX_TEXTURES + s); return gfx_tex_create(GFX_TEXTURES + s, w, h, p); }
GFrame *gfx_next(void) { GFrame *f = &frames[which ^= 1]; if (!f->v) { f->v = _aligned_alloc_(sizeof(GVtx) * (GFX_MAXV + GFX_SLACK)); f->c = malloc(sizeof(GCmd) * GFX_MAXC); f->ix = malloc(4 * GFX_MAXV); } f->nv = f->ni = f->nc = 0; return f; }
/* HD no PC: so o nivel maior, aberto em ARGB. */
static struct { int w, h; u32 *p; } hd[GFX_TEXTURES];
void gfx_hd_drop(int s) { free(hd[s].p); hd[s].p = 0; }
int gfx_hd_put(int s, int w, int h, int levels, const u8 *q, u32 bytes) {
    u8 d[16]; int x, y, i, k; u32 *o = malloc((size_t)w * h * 4); (void)levels; (void)bytes; if (!o) return 0; free(hd[s].p);
    for (y = 0; y < h; y += 4) for (x = 0; x < w; x += 4, q += 16) {
        for (i = 0; i < 16; i++) d[i] = q[i ^ 1];    /* palavras de 16 bits big-endian */
        int a[8], c[4][3]; u64 ax = 0; const u32 c0 = d[8] | d[9] << 8, c1 = d[10] | d[11] << 8; u32 cx = d[12] | d[13] << 8 | d[14] << 16 | (u32)d[15] << 24; a[0] = d[0]; a[1] = d[1];
        if (a[0] > a[1]) for (i = 1; i < 7; i++) a[i + 1] = ((7 - i) * a[0] + i * a[1]) / 7; else { for (i = 1; i < 5; i++) a[i + 1] = ((5 - i) * a[0] + i * a[1]) / 5; a[6] = 0; a[7] = 255; }
        for (i = 0; i < 6; i++) ax |= (u64)d[2 + i] << i * 8; c[0][0] = (c0 >> 11) * 255 / 31; c[0][1] = (c0 >> 5 & 63) * 255 / 63; c[0][2] = (c0 & 31) * 255 / 31; c[1][0] = (c1 >> 11) * 255 / 31; c[1][1] = (c1 >> 5 & 63) * 255 / 63; c[1][2] = (c1 & 31) * 255 / 31;
        for (k = 0; k < 3; k++) { c[2][k] = (2 * c[0][k] + c[1][k]) / 3; c[3][k] = (c[0][k] + 2 * c[1][k]) / 3; }
        for (i = 0; i < 16; i++, ax >>= 3, cx >>= 2) if (x + (i & 3) < w && y + (i >> 2) < h) o[(y + (i >> 2)) * w + x + (i & 3)] = (u32)a[ax & 7] << 24 | (u32)c[cx & 3][0] << 16 | (u32)c[cx & 3][1] << 8 | (u32)c[cx & 3][2];
    }
    hd[s].w = w; hd[s].h = h; hd[s].p = o; return 1;
}
static int wr(int v, int n, int clamp) { if (clamp) return v < 0 ? 0 : v >= n ? n - 1 : v; v %= n; return v < 0 ? v + n : v; }
static void sample(const GCmd *c, float u, float v, float *o) {
    int w = 1, h = 1, i, k; static const u32 white = 0x80808080; const u32 *p = &white; float fu, fv; int iu, iv; u32 t[4];
    if (c->tex == GTEX_SCENE) { w = SW; h = SH; p = scn; } else if (c->tex >= GTEX_TARGET) { w = h = GFX_TARGET_SIZE; p = tgt[c->tex - GTEX_TARGET]; } else if (c->tex && c->tex < GFX_TEXTURES && hd[c->tex].p) { w = hd[c->tex].w; h = hd[c->tex].h; p = hd[c->tex].p; } else if (c->tex) { w = tex[c->tex].w; h = tex[c->tex].h; p = tex[c->tex].p; }
    if (!p) { static int k; if (k++ < 6) printf("TEXTURA vazia %x alvo %d %dx%d cor %d z %d mistura %d\n", c->tex, c->target, w, h, c->color_write, c->depth, c->blend); p = &white; w = h = 1; }
    u = u * w - 0.5f; v = v * h - 0.5f; iu = (int)floorf(u); iv = (int)floorf(v); fu = u - iu; fv = v - iv;
    for (k = 0; k < 4; k++) t[k] = p[wr(iv + (k >> 1), h, c->clamp_t) * w + wr(iu + (k & 1), w, c->clamp_s)];
    for (i = 0; i < 4; i++) { int s = i == 3 ? 24 : 16 - i * 8; o[i] = ((t[0] >> s & 255) * (1 - fu) + (t[1] >> s & 255) * fu) * (1 - fv) + ((t[2] >> s & 255) * (1 - fu) + (t[3] >> s & 255) * fu) * fv; }
}
void gfx_submit(GFrame *f) {
    u32 ci, i, pass;
    if (getenv("PS2_LOTES") && abs((int)hw_stats.vblanks - atoi(getenv("PS2_LOTES"))) < 2) { static int once; if (!once++) for (ci = 0; ci < f->nc; ci++) { const GCmd *c = &f->c[ci]; float x0 = 9, x1 = -9, y0 = 9, y1 = -9, z0 = 9, z1 = -9, q0 = 1e9f, q1 = -1e9f; for (i = c->first; i < c->first + c->count; i++) { const GVtx *v = &f->v[i]; x0 = fminf(x0, v->x); x1 = fmaxf(x1, v->x); y0 = fminf(y0, v->y); y1 = fmaxf(y1, v->y); z0 = fminf(z0, v->z); z1 = fmaxf(z1, v->z); q0 = fminf(q0, v->q); q1 = fmaxf(q1, v->q); } printf("LOTE %u tex %x (%dx%d) n %u x %.2f %.2f y %.2f %.2f z %.4f %.4f q %g %g prof %d escr %d mist %d alvo %d\n", ci, c->tex, c->tex < GFX_TEXTURES ? tex[c->tex].w : 0, c->tex < GFX_TEXTURES ? tex[c->tex].h : 0, c->count, x0, x1, y0, y1, z0, z1, q0, q1, c->depth, c->depth_write, c->blend, c->target); } }
    if (!gfx_pc_draw && !gfx_pc_near) return;
    if (!gfx_pc_draw) { for (i = ci = 0; ci < f->nc; ci++) i |= f->c[ci].target; if (!i) return; }   /* os alvos ficam de um quadro para outro: sempre desenhados */
    if (!screen) { screen = calloc(SW * SH, 4); scn = calloc(SW * SH, 4); zb = calloc(SW * SH, 4); stb = calloc(SW * SH, 1); }
    if (gfx_pc_draw) memset(stb, 0, SW * SH);
    for (pass = 0; pass < 2; pass++) for (ci = 0; ci < f->nc; ci++) {
        const GCmd *c = &f->c[ci]; const int W = c->target ? GFX_TARGET_SIZE : SW, H = c->target ? GFX_TARGET_SIZE : SH; u32 *fb = screen;
        if ((c->target != 0) == pass || !c->target && !gfx_pc_draw) continue;
        if (c->target) { if (!tgt[c->target]) tgt[c->target] = calloc(W * H, 4); fb = tgt[c->target]; }
        if (c->copy) { memcpy(scn, fb, W * H * 4); continue; }
        const u32 *const ix = c->icount ? f->ix + c->ifirst : 0, end = c->icount ? c->icount : c->count;
        for (i = 0; i < end; i += 3) {
            const GVtx *a = &f->v[ix ? ix[i] : c->first + i], *b = &f->v[ix ? ix[i + 1] : c->first + i + 1], *d = &f->v[ix ? ix[i + 2] : c->first + i + 2], *const pt[3] = { a, b, d }; float X[3], Y[3], area; int x, y, x0, x1, y0, y1, k;
            for (k = 0; k < 3; k++) { X[k] = (pt[k]->x + 1) * W / 2; Y[k] = (1 - pt[k]->y) * H / 2; }
            area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]); if (area == 0 || area != area) continue;
            x0 = (int)fmaxf(0, floorf(fminf(X[0], fminf(X[1], X[2])))); x1 = (int)fminf(W - 1, ceilf(fmaxf(X[0], fmaxf(X[1], X[2])))); y0 = (int)fmaxf(0, floorf(fminf(Y[0], fminf(Y[1], Y[2])))); y1 = (int)fminf(H - 1, ceilf(fmaxf(Y[0], fmaxf(Y[1], Y[2]))));
            for (y = y0; y <= y1; y++) for (x = x0; x <= x1; x++) {
                float px = x + 0.5f, py = y + 0.5f, w1, w2, w0, z, q, t[4], cs[4], as; u32 o = (u32)y * W + x; int s;
                w0 = ((X[2] - X[1]) * (py - Y[1]) - (Y[2] - Y[1]) * (px - X[1])) / area; w1 = ((X[0] - X[2]) * (py - Y[2]) - (Y[0] - Y[2]) * (px - X[2])) / area; w2 = ((X[1] - X[0]) * (py - Y[0]) - (Y[1] - Y[0]) * (px - X[0])) / area;
                if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                {   /* pixel bem na borda pertence a um so dos triangulos vizinhos (regra da placa) */
                    const float sg = area > 0 ? 1.0f : -1.0f; int e, out = 0; const float w[3] = { w0, w1, w2 };
                    for (e = 0; e < 3; e++) if (w[e] == 0) { const float dx = (X[(e + 2) % 3] - X[(e + 1) % 3]) * sg, dy = (Y[(e + 2) % 3] - Y[(e + 1) % 3]) * sg; if (!(dy < 0 || dy == 0 && dx > 0)) out = 1; }
                    if (out) continue;
                }
#define L(m) (a->m + (b->m - a->m) * w1 + (d->m - a->m) * w2)
                z = L(z); if (c->depth == GZ_GEQUAL ? z < zb[o] : c->depth == GZ_GREATER && z <= zb[o]) continue;
                q = L(q); if (q == 0) q = 1;
                if (c->tex == GTEX_FOG) { const int fz = (int)fminf(floorf(zb[o] * 65536), 127); const u32 lp = tex[c->lut].p ? tex[c->lut].p[fz] : c->lut ? 0 : 0xffffffffu /* igual ao Xbox: sem tabela, a branca */; t[0] = lp >> 16 & 255; t[1] = lp >> 8 & 255; t[2] = lp & 255; t[3] = lp >> 24; } else { sample(c, L(s) / q, L(t) / q, t); if (c->green) t[3] = t[1]; }
                for (s = 0; s < 4; s++) { int sh = s == 3 ? 24 : 16 - s * 8; float ca = a->argb >> sh & 255, cb = b->argb >> sh & 255, cd = d->argb >> sh & 255; cs[s] = (ca + (cb - ca) * w1 + (cd - ca) * w2) * (s == 3 && !c->tcc ? 1 : t[s] / 128); }
                if (c->aref >= 0 && cs[3] <= c->aref + 0.5f) continue;
                if (c->stencil == GS_INC) stb[o]++; else if (c->stencil == GS_DEC) stb[o]--; else if (c->stencil == GS_TEST) { if (!stb[o]) continue; stb[o] = 0; }
                if (c->depth_write) zb[o] = z;
                if (!c->color_write) continue;
                as = fminf(cs[3] / 128, 1); { u32 r = 0xff000000u; for (s = 0; s < 3; s++) { int sh = 16 - s * 8; float dst = fb[o] >> sh & 255, v = fminf(cs[s], 255); if (c->blend == GB_ALPHA) v = v * as + dst * (1 - as); else if (c->blend == GB_ADD) v = v * as + dst; else if (c->blend == GB_DARK) v = dst * (1 - as); else if (c->blend == GB_LIGHT) v = dst + dst * cs[3] / 128; else if (c->blend == GB_SUB) v = fmaxf(dst - v, 0); r |= (u32)(fminf(v, 255) + 0.5f) << sh; } fb[o] = r; }
            }
        }
    }
}
int gfx_pc_image(u32 *rgb, int *w, int *h) { if (!screen) return 0; memcpy(rgb, screen, SW * SH * 4); *w = SW; *h = SH; return 1; }
void fila_place(int which) { (void)which; }
#endif

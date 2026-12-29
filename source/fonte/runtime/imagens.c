/* imagens.bin (recomp/imagens.py): pedacos novos para texturas do jogo, reconhecidas pelo conteudo, e as letras que faltam na fonte. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sistema.h"
enum { MAX = 64, GLYPHS = 0x250ba0 };
int images_pt;                                       /* 1: jogo em portugues; vale para os pedacos marcados */
static struct { u32 pt, copy, w, h, sum, x, y, pw, ph; const u8 *px; } part[MAX]; static u32 parts;
static u32 rd(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
void images_load(Ctx *c, const char *path) {
    FILE *f = fopen(path, "rb"); u8 *b; long len; u32 n, i, k, o = 8, end; if (!f) { printf("IMAGENS: arquivo ausente\n"); return; }
    fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET); end = (u32)len; b = len > 12 && len < (4 << 20) ? malloc((size_t)len) : 0;   /* fica na memoria */
    if (!b || fread(b, 1, (size_t)len, f) != (size_t)len || memcmp(b, "IMGS", 4)) { printf("IMAGENS: arquivo invalido\n"); fclose(f); free(b); return; } fclose(f);
    for (n = rd(b + 4), i = 0; i < n && i < MAX && o + 28 <= end; i++) {
        const u8 *h = b + o; const u32 w = rd(h + 20), t = rd(h + 24); o += 28; if (w > 512 || t > 512 || o + w * t * 4 > end || !(rd(h) >> 30 & 1) && rd(h + 12) + w > (rd(h) & 0x3fffffff) || rd(h + 16) + t > rd(h + 4)) break;
        part[i].w = rd(h) & 0x3fffffff; part[i].pt = rd(h) >> 31; part[i].copy = rd(h) >> 30 & 1; part[i].h = rd(h + 4); part[i].sum = rd(h + 8); part[i].x = rd(h + 12); part[i].y = rd(h + 16); part[i].pw = w; part[i].ph = t; part[i].px = b + o; o += w * t * 4;
    }
    parts = i; if (i != n || o + 4 > end) { printf("IMAGENS: cortado em %u\n", i); return; }
    n = rd(b + o); o += 4; for (i = 0; i < n && o + 32 <= end; i++, o += 32) { const u32 code = rd(b + o), a = GLYPHS + (code - 33) * 32; if (code < 33 || code > 252) continue; for (k = 0; k < 3; k++) st32(c, a + k * 4, rd(b + o + 4 + k * 4)); st32(c, a + 12, 0x3f800000); for (; k < 7; k++) st32(c, a + 4 + k * 4, rd(b + o + 4 + k * 4)); }
    printf("IMAGENS: %u pedacos, %u letras\n", parts, i);
}
/* Chamada quando uma textura vai para a placa; p em 0xAARRGGBB. Devolve o que ela e: fonte, fundo de menu (esticado ate as bordas em gs.c), retocada aqui. */
u32 *images_font;                                    /* copia da fonte ja com as letras novas, para as legendas dos filmes */
int images_patch(u32 w, u32 h, u32 *p) {
    static const u32 back[3] = { 0x2ae9e856, 0x1e975286, 0xc60634d8 };   /* ceus do titulo e engrenagens dos menus, 128x128 */
    u32 i, k, x, y, sum = 0; int have = 0, kind = 0;
    if (w == 128 && h == 128) { have = 1; for (sum = 0x811c9dc5u, k = 0; k < w * h; k++) sum = (sum ^ p[k]) * 0x01000193u; for (i = 0; i < 3; i++) if (sum == back[i]) kind |= IMG_BACK | (i < 2 ? IMG_SKY : 0); }
    if (w == 256 && h == 256) { have = 1; for (sum = 0x811c9dc5u, k = 0; k < w * h; k++) sum = (sum ^ p[k]) * 0x01000193u; if (sum == 0xcbc99668u) kind |= IMG_BACK | IMG_PANEL; else if (sum == 0xde96c357u) kind |= IMG_HUD; }   /* placar */   /* tela de equipamento */
    for (i = 0; i < parts; i++) if (part[i].w == w && part[i].h == h && (!part[i].pt || images_pt)) {
        if (!have) { have = 1; for (sum = 0x811c9dc5u, k = 0; k < w * h; k++) sum = (sum ^ p[k]) * 0x01000193u; }
        if (part[i].sum != sum) continue;
        kind |= IMG_NEW | (w == 512 && h == 256 && !part[i].pt ? IMG_FONT : 0) | (part[i].pt && w == 256 && part[i].x == 1 ? IMG_HIT : 0);
        if (part[i].copy) {                              /* letras novas: tracos copiados de outras letras da mesma fonte */
            for (k = 0; k < part[i].pw; k++) { const u8 *q = part[i].px + k * 12; const u32 a = rd(q), b = rd(q + 4), n = rd(q + 8); if ((a >> 16) < h && (b >> 16) < h && (a & 0xffff) + n <= w && (b & 0xffff) + n <= w) memcpy(p + (a >> 16) * w + (a & 0xffff), p + (b >> 16) * w + (b & 0xffff), n * 4); }
            continue;
        }
        for (y = 0; y < part[i].ph; y++) for (x = 0; x < part[i].pw; x++) p[(part[i].y + y) * w + part[i].x + x] = rd(part[i].px + (y * part[i].pw + x) * 4);
    }
    if (kind & IMG_FONT && !images_font && (images_font = malloc(w * h * 4))) memcpy(images_font, p, w * h * 4);
    return kind;
}

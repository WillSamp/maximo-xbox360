/* Empacota as texturas HD (DDS do PCSX2) em texturas.bin para o console: gera os niveis menores (sem eles, longe cintila e a placa gasta mais) e regrava em DXT5.
 * Uso: hd saida lado_maximo lista.txt ; lista: um caminho por linha. Formato, big-endian: 'HDT1', n; n vezes {imagem(8), paleta(8), bits, largura, altura, niveis, posicao em setores de 2048, bytes, 0, 0} em ordem; dados DXT5. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>
#define STB_DXT_IMPLEMENTATION
#include "stb_dxt.h"
typedef struct { uint64_t t, p; uint32_t bits, w, h, lv, sec, len; char path[512]; uint8_t *out; } E;
static E *e; static int n, next_, big; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static void be32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void color(const uint8_t *b, uint8_t *o, int one) {        /* bloco 4x4 em RGBA */
    uint32_t c0 = b[0] | b[1] << 8, c1 = b[2] | b[3] << 8, i, k, x = b[4] | b[5] << 8 | b[6] << 16 | (uint32_t)b[7] << 24; int c[4][4];
#define X5(v) ((v) << 3 | (v) >> 2)
#define X6(v) ((v) << 2 | (v) >> 4)
    c[0][0] = X5(c0 >> 11); c[0][1] = X6(c0 >> 5 & 63); c[0][2] = X5(c0 & 31); c[1][0] = X5(c1 >> 11); c[1][1] = X6(c1 >> 5 & 63); c[1][2] = X5(c1 & 31); c[0][3] = c[1][3] = c[2][3] = c[3][3] = 255;
    for (k = 0; k < 3; k++) if (!one || c0 > c1) { c[2][k] = (2 * c[0][k] + c[1][k]) / 3; c[3][k] = (c[0][k] + 2 * c[1][k]) / 3; } else { c[2][k] = (c[0][k] + c[1][k]) / 2; c[3][k] = 0; }
    if (one && c0 <= c1) c[3][3] = 0; for (i = 0; i < 16; i++, x >>= 2) for (k = 0; k < 4; k++) o[i * 4 + k] = (uint8_t)c[x & 3][k];
}
static void alpha(const uint8_t *b, uint8_t *o) { int a[8], i; uint64_t x = 0; a[0] = b[0]; a[1] = b[1]; if (a[0] > a[1]) for (i = 1; i < 7; i++) a[i + 1] = ((7 - i) * a[0] + i * a[1]) / 7; else { for (i = 1; i < 5; i++) a[i + 1] = ((5 - i) * a[0] + i * a[1]) / 5; a[6] = 0; a[7] = 255; }
    for (i = 0; i < 6; i++) x |= (uint64_t)b[2 + i] << i * 8; for (i = 0; i < 16; i++, x >>= 3) o[i * 4 + 3] = (uint8_t)a[x & 7]; }
static uint8_t *half(uint8_t *p, int w, int h) {                  /* media pesada pela opacidade: a cor de texel transparente nao vaza */
    int W = w > 1 ? w / 2 : 1, H = h > 1 ? h / 2 : 1, x, y, k; uint8_t *q = malloc((size_t)W * H * 4);
    for (y = 0; y < H; y++) for (x = 0; x < W; x++) { int s[4] = { 0 }, a = 0, f[3] = { 0 }; for (k = 0; k < 4; k++) { const uint8_t *z = p + (((y * 2 + (k >> 1)) % h) * w + (x * 2 + (k & 1)) % w) * 4; int c; a += z[3]; for (c = 0; c < 3; c++) { s[c] += z[c] * z[3]; f[c] += z[c]; } }
        for (k = 0; k < 3; k++) q[(y * W + x) * 4 + k] = (uint8_t)(a ? (s[k] + a / 2) / a : f[k] / 4); q[(y * W + x) * 4 + 3] = (uint8_t)((a + 2) / 4); }
    return q;
}
static void one(E *t) {
    FILE *f = fopen(t->path, "rb"); uint8_t h[128], *d, *p, *o; int w, hh, dxt1, x, y, i, sz; if (!f || fread(h, 1, 128, f) != 128) { fprintf(stderr, "ruim %s\n", t->path); exit(1); }
    hh = h[12] | h[13] << 8; w = h[16] | h[17] << 8; dxt1 = h[87] == '1'; sz = w * hh / (dxt1 ? 2 : 1); d = malloc(sz); if (fread(d, 1, sz, f) != (size_t)sz) { fprintf(stderr, "curto %s\n", t->path); exit(1); } fclose(f);
    p = malloc((size_t)w * hh * 4); for (y = 0; y < hh; y += 4) for (x = 0; x < w; x += 4) { uint8_t b[64]; const uint8_t *s = d + ((y / 4) * (w / 4) + x / 4) * (dxt1 ? 8 : 16); color(dxt1 ? s : s + 8, b, dxt1); if (!dxt1) alpha(s, b); for (i = 0; i < 4; i++) memcpy(p + ((y + i) * w + x) * 4, b + i * 16, 16); }
    int first = 1; while (w > big || hh > big) { uint8_t *q = half(p, w, hh); free(p); p = q; w = w > 1 ? w / 2 : 1; hh = hh > 1 ? hh / 2 : 1; first = 0; }
    t->w = w; t->h = hh; t->lv = 1; { int m = w > hh ? w : hh; while (m > 1) { m >>= 1; t->lv++; } } o = t->out = malloc((size_t)w * hh * 2 + 4096); t->len = 0;
    for (i = 0; i < (int)t->lv; i++) {
        int bw = (w + 3) / 4, bh = (hh + 3) / 4;
        if (!i && first && !dxt1) { memcpy(o, d, (size_t)bw * bh * 16); }       /* o maior nivel fica como veio */
        else for (y = 0; y < bh; y++) for (x = 0; x < bw; x++) { uint8_t b[64]; int j, k; for (j = 0; j < 4; j++) for (k = 0; k < 4; k++) memcpy(b + (j * 4 + k) * 4, p + (((y * 4 + j) % hh) * w + (x * 4 + k) % w) * 4, 4); stb_compress_dxt_block(o + (y * bw + x) * 16, b, 1, STB_DXT_HIGHQUAL); }
        o += bw * bh * 16; t->len += bw * bh * 16; { uint8_t *q = half(p, w, hh); free(p); p = q; } w = w > 1 ? w / 2 : 1; hh = hh > 1 ? hh / 2 : 1;
    }
    { uint32_t z; for (z = 0; z + 1 < t->len; z += 2) { uint8_t a = t->out[z]; t->out[z] = t->out[z + 1]; t->out[z + 1] = a; } }   /* a placa do Xbox le palavras de 16 bits big-endian */
    free(p); free(d);
}
static void *run(void *u) { (void)u; for (;;) { int i; pthread_mutex_lock(&mu); i = next_++; pthread_mutex_unlock(&mu); if (i >= n) return 0; one(&e[i]); } }
static int cmp(const void *a, const void *b) { const E *x = a, *y = b; return x->t != y->t ? x->t < y->t ? -1 : 1 : x->p != y->p ? x->p < y->p ? -1 : 1 : x->bits < y->bits ? -1 : x->bits > y->bits; }
int main(int c, char **v) {
    char l[600]; FILE *f = fopen(v[3], "r"), *o; int i, k = 0, T; pthread_t t[16]; uint32_t sec; uint8_t *hd; static uint8_t pad[2048]; big = atoi(v[2]); e = calloc(2048, sizeof *e);
    while (fgets(l, sizeof l, f)) { char *q; unsigned long long a, b; unsigned z; l[strcspn(l, "\r\n")] = 0; q = strrchr(l, '/'); if (sscanf(q ? q + 1 : l, "%llx-%llx-%x", &a, &b, &z) != 3) continue; e[n].t = a; e[n].p = b; e[n].bits = z & 0x3fff; snprintf(e[n++].path, 512, "%s", l); } fclose(f);
    qsort(e, n, sizeof *e, cmp); for (i = 0; i < n; i++) if (!k || cmp(&e[i], &e[k - 1])) e[k++] = e[i]; n = k; T = 14; for (i = 0; i < T; i++) pthread_create(&t[i], 0, run, 0); for (i = 0; i < T; i++) pthread_join(t[i], 0);
    hd = calloc(1, 8 + n * 48 + 4096); memcpy(hd, "HDT1", 4); be32(hd + 4, n); sec = (8 + n * 48 + 2047) / 2048;
    for (i = 0; i < n; i++) { uint8_t *q = hd + 8 + i * 48; e[i].sec = sec; sec += (e[i].len + 2047) / 2048; be32(q, e[i].t >> 32); be32(q + 4, (uint32_t)e[i].t); be32(q + 8, e[i].p >> 32); be32(q + 12, (uint32_t)e[i].p); be32(q + 16, e[i].bits); be32(q + 20, e[i].w); be32(q + 24, e[i].h); be32(q + 28, e[i].lv); be32(q + 32, e[i].sec); be32(q + 36, e[i].len); }
    o = fopen(v[1], "wb"); fwrite(hd, 1, ((8 + n * 48 + 2047) / 2048) * 2048, o); for (i = 0; i < n; i++) { fwrite(e[i].out, 1, e[i].len, o); fwrite(pad, 1, (2048 - e[i].len % 2048) % 2048, o); } i = fclose(o); printf("%d texturas, %u MB%s\n", n, sec / 512, i ? " ERRO" : ""); return i;
}

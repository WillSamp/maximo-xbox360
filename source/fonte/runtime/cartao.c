/* Memory card (MCSERV) em alto nivel: os arquivos do jogo ficam na memoria e vao inteiros para prefixo1.sav e prefixo2.sav, alternados.
 * Cada copia tem numero e soma: se faltar energia no meio de uma, vale a outra. Tudo big-endian no arquivo. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "sistema.h"
enum { FILES = 32, HANDLES = 8, FREE_KB = 8000, F_DIR = 1, MC_NOENT = -4, MC_DENIED = -5, MC_FULL = -3, HEAD = 88, MAX_FILE = 4 << 20 };
typedef struct { char name[64]; u32 used, dir, size, made, changed; u8 *data; u32 cap; } File;
static File file[FILES]; static struct { int f, on, flags; u32 pos; } fd[HANDLES];
int (*card_device)(int on);                          /* do Xbox: abre (1) e fecha (0) o pacote de salvamento em volta de cada acesso; 0 = falhou */
static char prefix[128]; static u32 serial; static int dirty, open_card, told;

static u32 rd(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static void wr(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static u32 sum(const u8 *p, u32 n) { u32 h = 0x811c9dc5u; while (n--) h = (h ^ *p++) * 0x01000193u; return h; }
static void path_of(char *o, size_t n, u32 s) { snprintf(o, n, "%s%u.sav", prefix, (unsigned)(s & 1) + 1); }
static u8 *load(u32 which, u32 *n) {
    char p[160]; FILE *f; u8 *b = 0; long len; path_of(p, sizeof p, which); if (!(f = fopen(p, "rb"))) return 0;
    fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
    if (len >= 16 && len < FILES * MAX_FILE && (b = malloc((size_t)len))) {
        if (fread(b, 1, (size_t)len, f) != (size_t)len || rd(b) != 0x4d584d43u || rd(b + 8) != sum(b + 12, (u32)len - 12)) { free(b); b = 0; }
    }
    fclose(f); *n = (u32)len; return b;
}
void card_wait(void) { open_card = 1; }              /* antes da escolha do disco: encaixe com cartao vazio */
void card_refuse(void) { open_card = 0; }
void card_open(const char *where) {
    u8 *b[2]; u32 n[2] = { 0, 0 }, i, k, o; snprintf(prefix, sizeof prefix, "%s", where); open_card = 1; if (card_device && !card_device(1)) { printf("CARTAO: o disco escolhido nao abriu\n"); return; } b[0] = load(0, n); b[1] = load(1, n + 1); if (card_device) card_device(0);
    if (!b[0] && !b[1]) { printf("CARTAO novo\n"); return; }
    k = b[0] && b[1] ? (s32)(rd(b[1] + 4) - rd(b[0] + 4)) > 0 : b[1] != 0; serial = rd(b[k] + 4); 
    for (i = 0, o = 16; i < rd(b[k] + 12) && i < FILES && o + HEAD <= n[k]; i++) {
        File *f = &file[i]; const u8 *h = b[k] + o; const u32 size = rd(h + 68); if (size > n[k] - o - HEAD) break;
        memcpy(f->name, h, 63); f->dir = rd(h + 64); f->made = rd(h + 72); f->changed = rd(h + 76); f->used = 1; o += HEAD;
        if (size) { if (!(f->data = malloc(size))) { f->used = 0; break; } memcpy(f->data, b[k] + o, size); f->size = f->cap = size; } o += size;
    }
    printf("CARTAO aberto: %u itens, gravacao %u\n", i, serial); free(b[0]); free(b[1]);
}
static int store_file(void) {
    char p[160]; u32 n = 16, i, c = 0, o = 16; u8 *b; FILE *f; int ok; for (i = 0; i < FILES; i++) if (file[i].used) { n += HEAD + file[i].size; c++; }
    if (!(b = calloc(1, n))) return 0; wr(b, 0x4d584d43u); wr(b + 4, serial + 1); wr(b + 12, c);
    for (i = 0; i < FILES; i++) if (file[i].used) {
        memcpy(b + o, file[i].name, 64); wr(b + o + 64, file[i].dir); wr(b + o + 68, file[i].size); wr(b + o + 72, file[i].made); wr(b + o + 76, file[i].changed); o += HEAD;
        if (file[i].size) memcpy(b + o, file[i].data, file[i].size); o += file[i].size;
    }
    wr(b + 8, sum(b + 12, n - 12)); path_of(p, sizeof p, serial + 1); f = fopen(p, "wb"); ok = f && fwrite(b, 1, n, f) == n; if (f && fclose(f)) ok = 0; free(b);
    if (ok) serial++; printf("CARTAO gravado em %s: %u bytes, %s\n", p, n, ok ? "ok" : "FALHOU"); return ok;
}
static int store(void) {
    int ok; if (!prefix[0]) return 0; if (card_device && !card_device(1)) { printf("CARTAO: o disco escolhido nao abriu\n"); return 0; }
    ok = store_file(); if (card_device && !card_device(0)) ok = 0; if (ok) dirty = 0; return ok;
}
static int find(const char *s) { int i; for (i = 0; i < FILES; i++) if (file[i].used && !strcmp(file[i].name, s)) return i; return -1; }
static int create(const char *s, u32 dir) {
    int i; char up[64], *q; snprintf(up, sizeof up, "%s", s); q = strrchr(up, '/'); if (q && q != up) { *q = 0; i = find(up); if (i < 0 || !file[i].dir) return MC_NOENT; }
    for (i = 0; i < FILES; i++) if (!file[i].used) { File *f = &file[i]; memset(f, 0, sizeof *f); snprintf(f->name, sizeof f->name, "%s", s); f->used = 1; f->dir = dir; f->made = f->changed = (u32)time(0); dirty = 1; return i; }
    return MC_FULL;
}
static int name_at(Ctx *c, u32 a, char *o) {              /* sempre com uma barra no comeco e nenhuma no fim */
    u32 n = 1; char x; o[0] = '/'; if (ld8(c, a) == '/') a++;
    while ((x = (char)ld8(c, a++)) && n < 63) o[n++] = x; while (n > 1 && o[n - 1] == '/') n--; o[n] = 0; return x == 0;
}
static int match(const char *p, const char *s) {
    for (; *p; p++, s++) { if (*p == '*') { for (p++; ; s++) { if (match(p, s)) return 1; if (!*s) return 0; } } if (!*s || (*p != '?' && *p != *s)) return 0; }
    return !*s;
}
static void put_time(Ctx *c, u32 a, u32 t) {
    const time_t x = (time_t)t; const struct tm *m = gmtime(&x); if (!m) return;
    st8(c, a, 0); st8(c, a + 1, (u8)m->tm_sec); st8(c, a + 2, (u8)m->tm_min); st8(c, a + 3, (u8)m->tm_hour); st8(c, a + 4, (u8)m->tm_mday); st8(c, a + 5, (u8)(m->tm_mon + 1)); st16(c, a + 6, (u16)(m->tm_year + 1900));
}
static void entry(Ctx *c, u32 a, const char *name, const File *f) {
    u32 i; for (i = 0; i < 64; i += 4) st32(c, a + i, 0); if (f) { put_time(c, a, f->made); put_time(c, a + 8, f->changed); st32(c, a + 16, f->size); }
    st16(c, a + 20, !f || f->dir ? 0x8427 : 0x8497); for (i = 0; i < 31 && name[i]; i++) st8(c, a + 32 + i, (u8)name[i]);
}
static int list(Ctx *c, u32 mode, u32 max, u32 to, const char *pat) {
    static int at; int n = 0, i; char dir[64]; const char *leaf = strrchr(pat, '/') + 1; const size_t len = (size_t)(leaf - pat);   /* pasta com a barra */
    memcpy(dir, pat, len); dir[len] = 0; if (!mode) at = 0;
    if (len > 1) { dir[len - 1] = 0; i = find(dir); dir[len - 1] = '/'; if (i < 0 || !file[i].dir) return MC_NOENT; }
    if (at == 0 && len > 1 && max >= 2) { if (match(leaf, ".")) entry(c, to + 64 * (u32)n++, ".", 0); if (match(leaf, "..")) entry(c, to + 64 * (u32)n++, "..", 0); }
    for (; at < FILES && n < (int)max; at++) { const File *f = &file[at]; if (f->used && !strncmp(f->name, dir, len) && !strchr(f->name + len, '/') && match(leaf, f->name + len)) entry(c, to + 64 * (u32)n++, f->name + len, f); }
    return n;
}
/* Uma chamada da libmc; o resultado e o que mcSync devolve ao jogo. Estruturas lidas no codigo do jogo (0x119590 a 0x11a940). */
s32 card_call(Ctx *c, u32 fn, u32 a) {
    char s[64]; int i, k; s32 r = MC_DENIED;
    if (fn == 1) {
        const u32 end = ld32(c, a + 28) & 0x1fffffff; if (end) { st32(c, end, open_card ? 2 : 0); st32(c, end + 4, open_card ? FREE_KB : 0); st32(c, end + 144, (u32)open_card); }
        if (!open_card || ld32(c, a + 4) != 0) { if (end) st32(c, end, 0); return -10; } if (!told) { told = 1; return -1; } return 0;   /* -1: cartao recem-posto */
    }
    if (!open_card) return -10;
    switch (fn) {
    case 2: { const u32 fl = ld32(c, a + 8); name_at(c, a + 20, s); i = find(s);
        if (fl & 0x40) { r = i >= 0 ? MC_NOENT : create(s, 1); if (r >= 0) { r = 0; } break; }   /* pasta que ja existe: -4, como no original */
        if (i < 0) { if (!(fl & 0x200)) { r = MC_NOENT; break; } i = create(s, 0); if (i < 0) { r = i; break; } }
        else if (file[i].dir) { r = MC_NOENT; break; } else if (fl & 0x200) { file[i].size = 0; dirty = 1; }
        for (k = 0; k < HANDLES && fd[k].on; k++) { } if (k == HANDLES) { r = -7; break; } fd[k].on = 1; fd[k].f = i; fd[k].pos = 0; fd[k].flags = (int)fl; r = k; break; }
    case 3: k = (int)ld32(c, a); if (k < 0 || k >= HANDLES || !fd[k].on) break; fd[k].on = 0; { const char *x = file[fd[k].f].name; const size_t m = strlen(x); const int icon = m > 4 && (!strcmp(x + m - 4, ".ICO") || !strcmp(x + m - 4, ".sys")); r = dirty && !icon && !store() ? MC_DENIED : 0; } break;   /* pasta e icones vao junto com o arquivo principal, o ultimo */
    case 4: case 5: case 6: { k = (int)ld32(c, a); if (k < 0 || k >= HANDLES || !fd[k].on) break; { File *f = &file[fd[k].f]; u32 n = ld32(c, a + 12), to = ld32(c, a + 24) & 0x1fffffff, j, pre;
        if (fn == 4) { const u32 w = ld32(c, a + 20); s32 p = (s32)ld32(c, a + 16) + (w == 1 ? (s32)fd[k].pos : w == 2 ? (s32)f->size : 0); if (p < 0) p = 0; if ((u32)p > f->size) p = (s32)f->size; fd[k].pos = (u32)p; r = p; break; }
        if (fn == 5) { const u32 end = ld32(c, a + 28) & 0x1fffffff; if (end) { st32(c, end, 0); st32(c, end + 4, 0); }
            if (n > f->size - fd[k].pos) n = f->size - fd[k].pos; for (j = 0; j < n; j++) st8(c, to + j, f->data[fd[k].pos + j]); fd[k].pos += n; r = (s32)n; break; }
        pre = ld32(c, a + 20); if (pre > 16) break; j = fd[k].pos + pre + n; if (j > MAX_FILE || j < n) { r = MC_FULL; break; }
        if (j > f->cap) { u8 *q = realloc(f->data, j + 65536); if (!q) { r = MC_FULL; break; } f->data = q; f->cap = j + 65536; }
        for (j = 0; j < pre; j++) f->data[fd[k].pos++] = ld8(c, a + 32 + j); for (j = 0; j < n; j++) f->data[fd[k].pos++] = ld8(c, to + j);
        if (fd[k].pos > f->size) f->size = fd[k].pos; f->changed = (u32)time(0); dirty = 1; r = (s32)(pre + n); } break; }
    case 0xa: r = !dirty || store() ? 0 : MC_DENIED; break;
    case 0xd: name_at(c, a + 20, s); r = list(c, ld32(c, a + 8), ld32(c, a + 12), ld32(c, a + 16) & 0x1fffffff, s); break;
    case 0xf: name_at(c, a + 20, s); i = find(s); if (i < 0) { r = MC_NOENT; break; } free(file[i].data); memset(&file[i], 0, sizeof file[i]); r = store() ? 0 : MC_DENIED; break;
    case 0x10: for (i = 0; i < FILES; i++) free(file[i].data); memset(file, 0, sizeof file); memset(fd, 0, sizeof fd); r = store() ? 0 : MC_DENIED; break;
    case 0x12: r = FILES; break;
    case 0x14: r = 0; break;
    default: r = -1;
    }
    { static int n; if (n++ < 400) printf("CARTAO fn=%x %s -> %d\n", fn, fn == 2 || fn == 0xd || fn == 0xf ? s : "", r); }
    return r;
}

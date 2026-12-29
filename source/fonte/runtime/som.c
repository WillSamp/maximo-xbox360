#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "sistema.h"
#include "som.h"
#define GET(x) __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define SET(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELEASE)
#define L32(p) ((u32)(p)[0] | (u32)(p)[1] << 8 | (u32)(p)[2] << 16 | (u32)(p)[3] << 24)
#define L16(p) ((u32)(p)[0] | (u32)(p)[1] << 8)
int som_on; static FILE *iso;

/* ---- ADPCM do SPU: blocos de 16 bytes, 28 amostras ---- */
typedef struct { const u8 *p; s16 out[31]; int h1, h2; } Dec;   /* out[0..2]: ultimas do bloco anterior, para interpolar */
static void decode(Dec *d, const u8 *b) {
    static const int f0[5] = { 0, 60, 115, 98, 122 }, f1[5] = { 0, 0, -52, -55, -60 };
    const int sh = b[0] & 15, k = b[0] >> 4 > 4 ? 4 : b[0] >> 4, a = f0[k], c = f1[k]; int i, h1 = d->h1, h2 = d->h2; s16 *o = d->out + 3;
    d->out[0] = d->out[28]; d->out[1] = d->out[29]; d->out[2] = d->out[30];
    for (i = 0; i < 28; i++) {
        const int n = i & 1 ? b[2 + (i >> 1)] >> 4 : b[2 + (i >> 1)] & 15, s = ((int)((u32)n << 28) >> 16) >> sh; int v = s + ((h1 * a + h2 * c + 32) >> 6);
        v = v < -32768 ? -32768 : v > 32767 ? 32767 : v; o[i] = (s16)v; h2 = h1; h1 = v;
    }
    d->h1 = h1; d->h2 = h2;
}

/* ---- bancos de efeitos ---- */
enum { BANK_MAX = 0x1f0000, SPU_2ND = 0x18fff0 };
typedef struct { u8 *b; u32 size, n, base, first; } Bank;   /* first: tamanho da primeira parte */ static Bank bank[2]; static int bank_now;
static const char *const bank_name[] = { "VILLAGE", "VBOSS", "FOREST", "FBOSS", "SHIP", "CRYSTAL", "CBOSS", "VAULT", "DEADSEA", "SEABOSS", "SOUL1", "SOUL2", "BATTLE", "ACHILLE", "INTFACE" };
static const char *const music_name[] = { "TITLE.VGM", "MAP.VGM", "VLG2.VGM", "VLG1.VGM", "VLGBOSS.VGM", "FRST2.VGM", "FRST1.VGM", "FRSTBOS.VGM", "CRYS1.VGM", "CRYS2.VGM", "CRYSBOS.VGM", "DSEA1.VGM", "DSEA2.VGM", "DSEABOS.VGM",
    "SOUL1.VGM", "SOUL2.VGM", "BATTLE.VGM", "ACHILLE.VGM", "CREDPP.VGM", "GNGM2.VGM", "GAMOVR.VSO", "GRIM.VGM", "DEATH.VGM", "SHORT.VGM" };
static const char *const voice_name[] = { "VLG2_S1", "VLG2_S2", "VLG2_S3", "VLG2_S4", "VLG3_S1", "VLG3_S2", "VLG4_S1", "VLG4_S2", "VBSS_S1", "VBSS_S2", "VBSS_S3", "FST2_S1", "FBSS_S1", "FBSS_S2",
    "FBSS_S3", "FST5_S1", "FST5_S2", "CRY1_S1", "CRY3_S1", "CRY3_S2", "CRY4_S1", "CRY4_S3", "SEA1_S1", "SOL2_S1", "SOL2_S2", "BTL1_S1", "BTL2_S1" };

/* ---- fila de pedidos do jogo para o mixador ---- */
enum { Q_PLAY, Q_PITCH, Q_VOL, Q_OFF, Q_PAUSE, Q_PAUSEALL, Q_GLOBAL, Q_SGO, Q_SSTOP, Q_SVOL, Q_SFADE, Q_BANK, Q_SNEW };
typedef struct { u32 op, a, b, c, d, e; } Req; static Req ring[1024]; static u32 q_head, q_tail;
static void push(u32 op, u32 a, u32 b, u32 c, u32 d, u32 e) { const u32 h = q_head; if (!som_on || h - GET(q_tail) >= 1024) return; ring[h & 1023] = (Req){ op, a, b, c, d, e }; SET(q_head, h + 1); }
void som_play(u32 id, u32 chan, u32 l, u32 r, u32 adsr) { push(Q_PLAY, id, chan, l, r, adsr); }
void som_pitch(u32 chan, u32 pitch) { push(Q_PITCH, chan, pitch, 0, 0, 0); }
void som_vol(u32 chan, u32 l, u32 r) { push(Q_VOL, chan, l, r, 0, 0); }
void som_off(u32 lo, u32 hi, int now) { push(Q_OFF, lo, hi, (u32)now, 0, 0); }
void som_pause(u32 lo, u32 hi, int on) { push(Q_PAUSE, lo, hi, (u32)on, 0, 0); }
void som_pause_all(int on) { push(Q_PAUSEALL, (u32)on, 0, 0, 0, 0); }
void som_global(u32 m, u32 e, u32 s, u32 s2) { push(Q_GLOBAL, m, e, s, s2, 0); }

/* ---- fluxos: pares de blocos esquerda/direita lidos adiante ---- */
enum { CHUNK = 25600, AHEAD = 4 };
typedef struct { u8 *b; u32 n; int last; } Chunk;     /* n bytes por canal */
static struct {
    u32 gen, lsn, half, small, first, count; int loop;  /* escritos pelo jogo antes de trocar gen */
    u32 gen_load; u32 index; long pos;                  /* da linha de leitura */
    Chunk c[AHEAD]; u32 wr, rd;                         /* leitura escreve wr, mixador le rd */
    u32 gen_mix; int state; Dec l, r; u32 at; int in; float gl, gr, fade, fade_step, fade_to; int fade_stop;   /* do mixador */
} S[SOM_STREAMS];
static int find(const char *path, u32 *lsn, u32 *len) { return disc_find(path, lsn, len); }
void som_stream(int k, u32 file, u32 rel, int hold) {
    char p[80]; u32 len; if (!som_on || k < 0 || k >= SOM_STREAMS) return;
    if (file >= 200 && file < 227) snprintf(p, sizeof p, "\\PSXDATA\\DIALOGS\\ENGLISH\\%s.VSO", voice_name[file - 200]);
    else if (file >= 1 && file <= 24) snprintf(p, sizeof p, "\\PSXDATA\\MUSIC\\%s", music_name[file - 1]); else { printf("SOM fluxo %u desconhecido\n", file); return; }
    u32 lsn; if (!find(p, &lsn, &len)) { printf("SOM nao achou %s\n", p); return; }
    S[k].loop = file < 100 && file != 21; S[k].lsn = lsn; S[k].half = len / 2;
    if (S[k].loop) {                                 /* musica: quantidade par de blocos quase iguais (diferenca de 64 bytes), como o driver divide */
        u32 n = (S[k].half + CHUNK - 1) / CHUNK; n += n & 1; S[k].count = n; S[k].small = S[k].half / n & ~63u; S[k].first = (S[k].half - S[k].small * n) / 64;
    } else { S[k].count = (S[k].half + CHUNK - 1) / CHUNK; S[k].small = CHUNK; S[k].first = 0; }
    SET(S[k].state, 1); SET(S[k].gen, S[k].gen + 1); push(Q_SNEW, (u32)k, S[k].gen, rel, (u32)hold, 0);
}
void som_stream_go(int k) { push(Q_SGO, (u32)k, 0, 0, 0, 0); }
void som_stream_stop(int k) { push(Q_SSTOP, (u32)k, S[k & 1].gen, 0, 0, 0); SET(S[k & 1].state, 0); }
void som_stream_vol(int k, u32 l, u32 r) { push(Q_SVOL, (u32)k, l, r, 0, 0); }
void som_stream_fade(int k, u32 to, u32 ms, int stop) { push(Q_SFADE, (u32)k, to, ms, (u32)stop, 0); }
int som_stream_state(int k) { return GET(S[k].state); }
static int read_at(long off, u8 *d, u32 n) { return !fseek(iso, off, SEEK_SET) && fread(d, 1, n, iso) == n; }
int som_load(void) {
    int k, did = 0; if (!som_on) return 0;
    for (k = 0; k < SOM_STREAMS; k++) {
        const u32 g = GET(S[k].gen); u32 n; Chunk *c;
        if (g != S[k].gen_load) { if (GET(S[k].gen_mix) != g) continue; S[k].gen_load = g; S[k].index = 0; S[k].pos = 0; }   /* espera o mixador largar os blocos antigos */
        if (!g || !GET(S[k].state) || S[k].index >= S[k].count || S[k].wr - GET(S[k].rd) >= AHEAD) continue;
        c = &S[k].c[S[k].wr % AHEAD]; n = S[k].loop ? S[k].small + (S[k].index < S[k].first ? 64 : 0) : S[k].index + 1 < S[k].count ? CHUNK : S[k].half - CHUNK * (S[k].count - 1);
        if (!read_at((long)S[k].lsn * 2048 + S[k].pos, c->b, n * 2)) memset(c->b, 0, n * 2);
        if (GET(S[k].gen) != g) continue;             /* trocaram de arquivo durante a leitura */
        c->n = n; S[k].pos += (long)n * 2; S[k].index++; c->last = 0;
        if (S[k].index == S[k].count) { if (S[k].loop) { S[k].index = 0; S[k].pos = 0; } else c->last = 1; }
        SET(S[k].wr, S[k].wr + 1); did = 1;
    }
    return did;
}

/* ---- vozes ---- */
typedef struct { int on, paused; Dec d; const u8 *p, *end, *loop; u32 pos, step; float l, r, env, up, down; int rel; } Voice;
static Voice V[SOM_VOICES]; static float g_fx = 0.75f, g_mus = 0.375f; static int all_paused; static u32 busy[3];
/* Tempo do SPU para um degrau linear: devolve a variacao por amostra (1 = volume cheio). */
static float env_step(u32 rate, int up) {
    const int sh = (int)(rate >> 2), st = up ? 7 - (int)(rate & 3) : 8 - (int)(rate & 3); const float v = (float)(sh < 11 ? st << (11 - sh) : st), c = (float)(sh > 11 ? 1u << (sh - 11 > 20 ? 20 : sh - 11) : 1u);
    return v / c / 32767.0f;
}
static void start_voice(u32 id, u32 ch, u32 l, u32 r, u32 adsr) {
    const Bank *b = &bank[bank_now]; Voice *v; u32 i; const u8 *e = b->b + 32;
    if (ch >= SOM_VOICES || !b->n) return;
    v = &V[ch];
    for (i = 0; i < b->n; i++, e += 24) if (L32(e) == id) {
        u32 off = L32(e + 4);                        /* a segunda parte do banco fica na memoria do SPU depois da reverberacao, em 0x18fff0; no arquivo ela vem colada na primeira */
        if (off >= b->first) { if (off < SPU_2ND) return; off = off - SPU_2ND + b->first; } off += b->base; if (off + 16 > b->size) return;
        memset(v, 0, sizeof *v); v->p = b->b + off; v->end = b->b + b->size; v->on = 1; v->step = L16(e + 8) << 4;   /* 4096: 48 kHz; aqui 16 bits de fracao */
        v->l = (float)l / 1000; v->r = (float)r / 1000; v->up = env_step(adsr >> 24 & 0x7f, 1); v->down = env_step((adsr & 0x1f) << 2, 0);
        decode(&v->d, v->p); return;
    }
}
static int next_block(Voice *v) {                    /* marcas do bloco: 1 fim, 2 repete, 4 inicio da repeticao */
    const u8 f = v->p[1]; if (f & 4) v->loop = v->p;
    if (f & 1) { if ((f & 2) && v->loop) v->p = v->loop; else return 0; } else v->p += 16;
    if (v->p + 16 > v->end) return 0;
    decode(&v->d, v->p); return 1;
}
static inline float hermite(const s16 *s, float t) {
    const float a = s[0], b = s[1], c = s[2], d = s[3], c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2 * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
    return ((c3 * t + c2) * t + c1) * t + b;
}
static void mix_voice(Voice *v, float *L, float *R, int n) {
    const float gl = v->l * g_fx / 32768, gr = v->r * g_fx / 32768; int i;
    for (i = 0; i < n; i++) {
        const float x = hermite(&v->d.out[v->pos >> 16], (float)(v->pos & 0xffff) * (1.0f / 65536)) * v->env; L[i] += x * gl; R[i] += x * gr;
        if (v->rel) { v->env -= v->down; if (v->env <= 0) { v->on = 0; return; } } else if (v->env < 1) { v->env += v->up; if (v->env > 1) v->env = 1; }
        v->pos += v->step; while (v->pos >= 28u << 16) { v->pos -= 28u << 16; if (!next_block(v)) { v->on = 0; return; } }
    }
}
static void mix_stream(int k, float *L, float *R, int n) {
    const float g = (k ? g_mus : g_fx) / 32768; int i, st = GET(S[k].state);
    if (GET(S[k].gen) != S[k].gen_mix) return;       /* fluxo novo ja pedido: os blocos ainda sao do anterior (tocava um pedaco dele no fim das cenas) */
    if (st == 1 && S[k].wr != S[k].rd && GET(S[k].wr) - S[k].rd >= (S[k].count > 1 ? 2u : 1u)) { st = S[k].in ? 2 : 3; SET(S[k].state, st); S[k].at = 0; }
    if (st != 3) return;
    for (i = 0; i < n; i++) {
        if (S[k].at % 28 == 0) {
            Chunk *c = &S[k].c[S[k].rd % AHEAD]; u32 o = S[k].at / 28 * 16;
            if (GET(S[k].wr) == S[k].rd) return;     /* disco atrasado: silencio ate chegar */
            if (o >= c->n) { const int last = c->last; SET(S[k].rd, S[k].rd + 1); S[k].at = 0; o = 0; if (last) { SET(S[k].state, 0); return; } if (GET(S[k].wr) == S[k].rd) return; c = &S[k].c[S[k].rd % AHEAD]; }
            decode(&S[k].l, c->b + o); decode(&S[k].r, c->b + c->n + o);
        }
        L[i] += S[k].l.out[3 + S[k].at % 28] * g * S[k].gl * S[k].fade; R[i] += S[k].r.out[3 + S[k].at % 28] * g * S[k].gr * S[k].fade; S[k].at++;
        if (S[k].fade_step != 0) { S[k].fade += S[k].fade_step; if (S[k].fade_step < 0 ? S[k].fade <= S[k].fade_to : S[k].fade >= S[k].fade_to) { S[k].fade = S[k].fade_to; S[k].fade_step = 0; if (S[k].fade_stop) { SET(S[k].state, 0); return; } } }
    }
}
static void obey(const Req *q) {
    u32 i; const int k = (int)(q->a & 1);
#define EACH(B) for (i = 0; i < SOM_VOICES; i++) if ((i < 32 ? q->a >> i : q->b >> (i - 32)) & 1) { Voice *v = &V[i]; B; }
    switch (q->op) {
    case Q_PLAY: start_voice(q->a, q->b, q->c, q->d, q->e); break;
    case Q_PITCH: if (q->a < SOM_VOICES) V[q->a].step = (q->b > 0x3fff ? 0x3fff : q->b) << 4; break;
    case Q_VOL: if (q->a < SOM_VOICES) { V[q->a].l = (float)q->b / 1000; V[q->a].r = (float)q->c / 1000; } break;
    case Q_OFF: EACH(if (q->c) v->on = 0; else v->rel = 1) break;
    case Q_PAUSE: EACH(v->paused = (int)q->c) break;
    case Q_PAUSEALL: all_paused = (int)q->a; break;
    case Q_GLOBAL: g_fx = (float)q->a * q->b * 1e-6f; g_mus = (float)q->a * q->c * 1e-6f * q->d * 0.75e-3f; break;
    case Q_BANK: for (i = 0; i < SOM_VOICES; i++) V[i].on = 0; SET(bank_now, (int)q->a); break;
    case Q_SNEW: S[k].rd = S[k].wr; S[k].in = (int)q->d; S[k].gl = S[k].gr = (float)q->c / 1000; S[k].fade = 1; S[k].fade_step = 0; S[k].fade_stop = 0; memset(&S[k].l, 0, sizeof(Dec)); memset(&S[k].r, 0, sizeof(Dec)); SET(S[k].gen_mix, q->b); break;
    case Q_SGO: S[k].in = 0; if (GET(S[k].state) == 2) SET(S[k].state, 3); break;
    case Q_SSTOP: if (GET(S[k].gen) == q->b) SET(S[k].state, 0); break;   /* nao derruba o que comecou depois */
    case Q_SVOL: S[k].gl = (float)q->b / 1000; S[k].gr = (float)q->c / 1000; break;
    case Q_SFADE: S[k].fade_to = (float)q->b / 1000; S[k].fade_step = (S[k].fade_to - S[k].fade) / ((float)(q->c ? q->c : 1) * SOM_RATE / 1000); S[k].fade_stop = (int)q->d; if (S[k].fade_step == 0 && q->d) SET(S[k].state, 0); break;
    }
}
enum { MOVIE = 1 << 18 };                            /* pares: 5,4 s */
static s16 *mv; static u32 mv_w, mv_r; static int mv_on;
void som_movie_start(void) { SET(mv_on, 0); if (!som_on) return; if (!mv) mv = malloc(MOVIE * 4); SET(mv_r, GET(mv_w)); }
void som_movie_push(const s16 *p, int n) { u32 w = mv_w; if (!mv || !som_on) return; for (; n--; p += 2, w++) { if (w - GET(mv_r) >= MOVIE) break; mv[(w & (MOVIE - 1)) * 2] = p[0]; mv[(w & (MOVIE - 1)) * 2 + 1] = p[1]; } SET(mv_w, w); }
void som_movie_go(void) { SET(mv_on, mv != 0); }
void som_movie_stop(void) { SET(mv_on, 0); }
u32 som_movie_played(void) { return GET(mv_r); }
u32 som_movie_ahead(void) { return mv && som_on ? GET(mv_w) - GET(mv_r) : 1u << 30; }
static void mix_movie(float *L, float *R, int n) { u32 r = mv_r; const u32 w = GET(mv_w); int i; for (i = 0; i < n && r != w; i++, r++) { L[i] += mv[(r & (MOVIE - 1)) * 2] * (1 / 32768.0f); R[i] += mv[(r & (MOVIE - 1)) * 2 + 1] * (1 / 32768.0f); } SET(mv_r, r); }
void som_mix(float *L, float *R, int n) {
    int i, k; u32 b[3] = { 0, 0, 0 }; memset(L, 0, sizeof(float) * n); memset(R, 0, sizeof(float) * n); if (!som_on) return;
    while (q_tail != GET(q_head)) { obey(&ring[q_tail & 1023]); SET(q_tail, q_tail + 1); }
    if (!all_paused) { for (i = 0; i < SOM_VOICES; i++) if (V[i].on && !V[i].paused) mix_voice(&V[i], L, R, n); for (k = 0; k < SOM_STREAMS; k++) mix_stream(k, L, R, n); }
    if (GET(mv_on)) mix_movie(L, R, n);
    for (i = 0; i < SOM_VOICES; i++) b[i / 16] = b[i / 16] << 2 | (V[i].on ? 1u : 0u);
    for (i = 0; i < 3; i++) SET(busy[i], b[i]);
    for (i = 0; i < n; i++) { L[i] = L[i] > 1 ? 1 : L[i] < -1 ? -1 : L[i]; R[i] = R[i] > 1 ? 1 : R[i] < -1 ? -1 : R[i]; }
}
u32 som_busy(int g) { return GET(busy[g]); }
int som_bank(u32 file) {
    char p[80]; u32 lsn, len; const int k = !bank_now; Bank *b = &bank[k]; if (!som_on || file < 100 || file > 114) return 0;
    snprintf(p, sizeof p, "\\PSXDATA\\SOUND\\ENGLISH\\%s.BD", bank_name[file - 100]); if (!find(p, &lsn, &len) || len > BANK_MAX) { printf("SOM banco %u nao serve\n", file); return 0; }
    if (!disc_read(lsn, b->b, (len + 2047) / 2048)) return 0;
    b->size = len; b->n = L32(b->b) == 0x105 ? L32(b->b + 4) : 0; b->base = (32 + 24 * b->n + 23) & ~15u; b->first = L32(b->b + 16);   /* as amostras comecam alinhadas em 16: com numero impar de sons, 8 bytes antes */ push(Q_BANK, (u32)k, 0, 0, 0, 0); return 1;
}
int som_open(const char *path) {
    int k, i; iso = fopen(path, "rb"); if (!iso) return 0;
    for (k = 0; k < 2; k++) if (!(bank[k].b = malloc(BANK_MAX + 2048))) return 0;
    for (k = 0; k < SOM_STREAMS; k++) for (i = 0; i < AHEAD; i++) if (!(S[k].c[i].b = malloc((CHUNK + 64) * 2))) return 0;
    som_on = 1; return 1;
}

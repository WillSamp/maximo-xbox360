/* Interpretador das unidades vetoriais (microprogramas de VU0 e VU1). */
#include <stdio.h>
#include <stdlib.h>
#include "vu_priv.h"
#include "fila.h"
#include "fila.h"

static Vu v1; static float vf1[32][4] __attribute__((aligned(16))), acc1[4] __attribute__((aligned(16)));
u8 vu_mem[0x10000 + 16] __attribute__((aligned(16)));                             /* VU0 micro 0000, dados 4000; VU1 micro 8000, dados c000 */
u32 vu_unknown; static u8 stale[2] = { 1, 1 };

static u8 *qptr(Vu *v, u32 a) { return v->data + ((a * 16) & v->dmask); }

static void push_flags(Vu *v) { Flags *f = &v->hist[v->nh++ & 7]; f->when = v->cycle + 4; f->mac = v->mac; f->status = v->status; f->clip = v->clip; }
static Flags seen(Vu *v) {                           /* flags levam 4 ciclos para aparecer */
    int k; for (k = 1; k <= 8; k++) { Flags *f = &v->hist[(v->nh - k) & 7]; if (f->when <= v->cycle) return *f; }
    return v->hist[v->nh & 7];
}
static void set_mac(Vu *v, const float *r, int m) {
    int i; u32 mac = 0, st;
    for (i = 0; i < 4; i++) if (m >> i & 1) { u32 u = f2u(r[i]); if (!(u & 0x7fffffff)) mac |= 1u << (3 - i); if (u >> 31) mac |= 0x10u << (3 - i); if ((u & 0x7fffffff) == 0x7f7fffff) mac |= 0x1000u << (3 - i); }
    st = (mac & 15 ? 1 : 0) | (mac & 0xf0 ? 2 : 0) | (mac & 0xf000 ? 8 : 0);
    v->mac = mac; v->status = (v->status & 0xff0) | st | st << 6; push_flags(v);
}
static void commit(Vu *v) {
    if (v->q_busy && v->cycle >= v->q_when) { v->q = v->nq; v->q_busy = 0; }
    if (v->p_busy && v->cycle >= v->p_when) { v->p = v->np; v->p_busy = 0; }
}
static void wait_vf(Vu *v, int n) { if (n && (s32)(v->ready[n] - v->cycle) > 0) v->cycle = v->ready[n]; }
static void set_q(Vu *v, float x, u32 lat) { if (v->q_busy) { if ((s32)(v->q_when - v->cycle) > 0) v->cycle = v->q_when; v->q = v->nq; } v->nq = f2u(x); v->q_when = v->cycle + lat; v->q_busy = 1; }
static void set_p(Vu *v, float x, u32 lat) { if (v->p_busy) { if ((s32)(v->p_when - v->cycle) > 0) v->cycle = v->p_when; v->p = v->np; } v->np = f2u(cl(x)); v->p_when = v->cycle + lat; v->p_busy = 1; }

/* As duas metades de uma instrucao esperam juntas: o que a inferior espera (registradores que le, Q ocupado) atrasa tambem a conta da superior. */
static int lower_waits(u32 lo, u8 *a, u8 *b) {
    const u32 op = lo >> 25, k = (lo & 3) | (lo >> 6 & 31) << 2, fs = lo >> 11 & 31, ft = lo >> 16 & 31; *a = *b = 0;
    if (op == 1) { *a = (u8)fs; return 0; }
    if (op != 0x40 || (lo & 63) < 0x3c || lo == 0x8000033c) return 0;
    if (k == 0x30 || k == 0x31 || k == 0x35 || k == 0x37 || k == 0x38 || k == 0x3a || k == 0x3c || k == 0x42 || k == 0x43 || (k >= 0x70 && k < 0x7f && k != 0x7b)) *a = (u8)fs;
    if (k == 0x38 || k == 0x39 || k == 0x3a) *b = (u8)ft;
    return k >= 0x38 && k <= 0x3b;
}
static void wait_q(Vu *v) { if (v->q_busy && (s32)(v->q_when - v->cycle) > 0) v->cycle = v->q_when; }

/* Instrucao superior: calcula em res; devolve registrador de destino (0: nenhum, 32: ACC). */
static inline u32 so_inf(u32 u) { return (u & 0x7f800000u) == 0x7f800000u ? (u & 0x80000000u) | 0x7f7fffffu : u; }   /* clampu sem zerar os pequenos */
static inline u32 rd32n(const float *f) { u32 u; memcpy(&u, f, 4); return u; }
static int upper(Vu *v, u32 x, float *res, int *mask) {
    int fn = x & 63, ft = x >> 16 & 31, fs = x >> 11 & 31, fd = x >> 6 & 31, m, i, op, acc = 0; float a[4], b[4];
    m = (x >> 24 & 1) | (x >> 23 & 1) << 1 | (x >> 22 & 1) << 2 | (x >> 21 & 1) << 3; *mask = m;
    if (fn >= 60) { fn = (x & 3) | (x >> 6 & 31) << 2; acc = 1; if (fn == 47) return 0; }
    wait_vf(v, fs); wait_vf(v, ft); commit(v);   /* o Q pronto neste ciclo ja vale para esta conta */
    for (i = 0; i < 4; i++) a[i] = cl(v->vf[fs][i]);
    if (acc && fn >= 16 && fn < 24) {
        static const float k[4] = { 1, 16, 4096, 32768 }; float s = k[fn & 3];
        for (i = 0; i < 4; i++) res[i] = fn < 20 ? (float)(s32)f2u(v->vf[fs][i]) / s : u2f(ftoi(cl(a[i] * s)));
        return ft;
    }
    if (acc && fn == 29) { for (i = 0; i < 4; i++) res[i] = fabsf(a[i]); return ft; }
    if (acc && fn == 31) {
        float w = fabsf(cl(v->vf[ft][3])); u32 c = 0;
        for (i = 0; i < 3; i++) { if (a[i] > w) c |= 1u << i * 2; if (a[i] < -w) c |= 2u << i * 2; }
        v->clip = (v->clip << 6 | c) & 0xffffff; push_flags(v); return 0;
    }
    if (fn == 46) {                                  /* OPMULA / OPMSUB */
        for (i = 0; i < 3; i++) { float t = cl(a[(i + 1) % 3] * cl(v->vf[ft][(i + 2) % 3])); res[i] = acc ? t : cl(v->acc[i] - t); }
        *mask = 7; set_mac(v, res, 7); return acc ? 32 : fd;
    }
    /* operacao: 0 add 1 sub 2 madd 3 msub 4 max 5 mini 6 mul */
    if (fn < 28) { op = fn >> 2; for (i = 0; i < 4; i++) b[i] = cl(v->vf[ft][fn & 3]); if (acc && op > 3 && op != 6) goto bad; }
    else if (fn < 40) {
        static const signed char ops[12] = { 6, 4, 6, 5, 0, 2, 0, 2, 1, 3, 1, 3 }; static const char useq[12] = { 1, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0 };
        if (acc && (fn == 29 || fn == 31)) goto bad;
        op = ops[fn - 28]; for (i = 0; i < 4; i++) b[i] = cl(u2f(useq[fn - 28] ? v->q : v->i));
    } else if (fn < 48) {
        static const signed char ops[8] = { 0, 2, 6, 4, 1, 3, -1, 5 };
        op = ops[fn - 40]; if (acc && (op == 4 || op == 5)) goto bad;
        for (i = 0; i < 4; i++) b[i] = cl(v->vf[ft][i]);
    } else goto bad;
    u32 cru[2][4];                                   /* os bits, presos como em cl() mas sem passar por conta de ponto flutuante, que zera inteiros pequenos */
    if (op == 4 || op == 5) for (i = 0; i < 4; i++) {
        const int bc = fn < 28, iq = fn >= 28 && fn < 40; cru[0][i] = so_inf(rd32n(&v->vf[fs][i])); cru[1][i] = so_inf(iq ? (fn & 1 ? v->i : v->q) : rd32n(&v->vf[ft][bc ? fn & 3 : i]));
    }
    for (i = 0; i < 4; i++) switch (op) {
        case 0: res[i] = cl(a[i] + b[i]); break;
        case 1: res[i] = cl(a[i] - b[i]); break;
        case 2: res[i] = cl(v->acc[i] + cl(a[i] * b[i])); break;
        case 3: res[i] = cl(v->acc[i] - cl(a[i] * b[i])); break;
        case 4: case 5: {                            /* o PS2 compara os bits (sinal e grandeza): inteiros pequenos passam inteiros */
            s32 p = (s32)cru[0][i], q = (s32)cru[1][i], p1 = p < 0 ? p ^ 0x7fffffff : p, q1 = q < 0 ? q ^ 0x7fffffff : q; res[i] = u2f((u32)((op == 4 ? p1 > q1 : p1 < q1) ? p : q)); break; }
        default: res[i] = cl(a[i] * b[i]);
    }
    if (op != 4 && op != 5) set_mac(v, res, m);
    return acc ? 32 : fd;
bad:
    if (!vu_unknown) printf("VU: instrucao superior desconhecida %08x\n", x);
    vu_unknown++; return 0;
}

static int no_kick;
#ifdef VU_RECEITAS
static u32 kick_n;
#define KICK(n) (kick_n += (n))
#else
#define KICK(n) ((void)0)
#endif
void vu_kick(Vu *v, u32 a) {                     /* XGKICK: envia ao GS o pacote que comeca em a */
#ifndef VU_COPIA_B
    { extern void vu_kick_b(Vu *v, u32 a); extern void vu_kick_c(Vu *v, u32 a); if (v->b) { if (v->b == 1) vu_kick_b(v, a); else vu_kick_c(v, a); return; } }   /* os programas traduzidos sao um so para as tres copias */
#endif
    if (no_kick) return;
    u32 n = 0; a &= 0x3ff;
    for (;;) {
        u32 at = (a + n) & 0x3ff, w0 = rd32(v->data + at * 16), w1 = rd32(v->data + at * 16 + 4), loops = w0 & 0x7fff, flg = w1 >> 26 & 3, nr = w1 >> 28;
        u32 len; if (!nr) nr = 16; len = flg == 0 ? loops * nr : flg == 1 ? (loops * nr + 1) / 2 : loops;
        n += 1 + len; if ((w0 >> 15 & 1) || n >= 1024) break;
    }
    if (n > 1024) n = 1024;
    KICK(n);
    if (a + n <= 1024) gs_packet(0, v->data + a * 16, n);
    else { gs_packet(0, v->data + a * 16, 1024 - a); gs_packet(0, v->data, n - (1024 - a)); }
}

/* PS2_VUCAP=pasta: guarda cada programa da VU1, por onde entra e para onde vao os desvios indiretos (alimenta recomp/vu.py). */
static const char *cap_dir; static u32 cap_id, cap_from, cap_code, code_id[2] = { 1, 1 }, cap_left = 400;   /* PS2_VUCAP_DE=N: so a partir do quadro N */
static const char *cap_sep(void) { return !strncmp(cap_dir, "game:", 5) ? "" : "/"; }
static void cap_note(char kind, u32 a, u32 b) {
    static struct { u32 id, a, b; char k; } seen_[8192]; static u32 n; u32 i; char nm[300]; FILE *f;
    for (i = 0; i < n; i++) if (seen_[i].id == cap_id && seen_[i].a == a && seen_[i].b == b && seen_[i].k == kind) return;
    if (n < 8192) { seen_[n].id = cap_id; seen_[n].a = a; seen_[n].b = b; seen_[n++].k = kind; }
    snprintf(nm, sizeof nm, "%s%s%08x.txt", cap_dir, cap_sep(), cap_id); if ((f = fopen(nm, "a"))) { fprintf(f, "%c %x %x\n", kind, a, b); fclose(f); }
}
static void cap_program(Vu *v, u32 pc) {
    static u32 ids[1024], n; u32 i, h = 2166136261u; char nm[300]; FILE *f;
    if (cap_code != code_id[1]) { cap_code = code_id[1]; for (i = 0; i < 0x4000; i += 4) h = (h ^ rd32(v->micro + i)) * 16777619u; cap_id = h; for (i = 0; i < n && ids[i] != h; i++) { }
        if (i == n && n < 1024) { ids[n++] = h; snprintf(nm, sizeof nm, "%s%s%08x.bin", cap_dir, cap_sep(), h); if ((f = fopen(nm, "wb"))) { fwrite(v->micro, 1, 0x4000, f); fclose(f); } } }
    cap_note('E', pc, 0);
}
static u32 pc1;                                      /* onde o MSCNT continua */
static void run(Ctx *c, Vu *v, u32 pc) {
    u32 steps = 0, target = 0; int end = 0, branch = 0, old_reg = 0; u32 old_val = 0, old_at = 0;
#define VI(n) ((n) ? v->vi[n] & 0xffff : 0)
#define SVI(n, e) do { int n_ = (n); u32 e_ = (e) & 0xffff; if (n_) { w_reg = n_; w_old = v->vi[n_]; v->vi[n_] = e_; } } while (0)
    for (;;) {
        u32 lo = rd32(v->micro + (pc & v->mmask)), up = rd32(v->micro + (pc & v->mmask) + 4), w_old = 0; int w_reg = 0;
        float ur[4], lr[4]; int um, ud, lm = 0, ld = 0, i, take = 0; u32 next = pc + 8, tgt = 0;
        int stop_after = end, jump_after = branch; u32 jump_to = target;
        branch = 0; if (!(up >> 31)) { u8 wa, wb; if (lower_waits(lo, &wa, &wb)) wait_q(v); wait_vf(v, wa); wait_vf(v, wb); }
        ud = upper(v, up, ur, &um); commit(v);
        if (up >> 31) v->i = lo;
        else {
            int ft = lo >> 16 & 31, fs = lo >> 11 & 31, fd = lo >> 6 & 31, m = (lo >> 24 & 1) | (lo >> 23 & 1) << 1 | (lo >> 22 & 1) << 2 | (lo >> 21 & 1) << 3;
            s32 i11 = (s32)(lo << 21) >> 21; u32 i15 = (lo & 0x7ff) | (lo >> 10 & 0x7800), i12 = (lo & 0x7ff) | (lo >> 10 & 0x800), i24 = lo & 0xffffff, a, k;
            u32 bs = fs & 15, bt = ft & 15, vs = VI(bs), vt = VI(bt);
            switch (lo >> 25) {
            case 0x00: { u8 *q = qptr(v, vs + i11); for (i = 0; i < 4; i++) lr[i] = u2f(rd32(q + i * 4)); ld = ft; lm = m; break; }
            case 0x01: { u8 *q = qptr(v, vt + i11); wait_vf(v, fs); for (i = 0; i < 4; i++) if (m >> i & 1) wr32(q + i * 4, f2u(v->vf[fs][i])); break; }
            case 0x04: { u8 *q = qptr(v, vs + i11); for (i = 0; i < 3 && !(m >> i & 1); i++) { } SVI(bt, rd32(q + i * 4)); w_reg = 0; break; }
            case 0x05: { u8 *q = qptr(v, vs + i11); for (i = 0; i < 4; i++) if (m >> i & 1) wr32(q + i * 4, vt); break; }
            case 0x08: SVI(bt, vs + i15); break;
            case 0x09: SVI(bt, vs - i15); break;
            case 0x10: SVI(1, seen(v).clip == i24); w_reg = 0; break;
            case 0x11: v->clip = i24; push_flags(v); break;
            case 0x12: SVI(1, (seen(v).clip & i24) != 0); w_reg = 0; break;
            case 0x13: SVI(1, ((seen(v).clip | i24) & 0xffffff) == 0xffffff); w_reg = 0; break;
            case 0x14: SVI(bt, (seen(v).status & 0xfff) == i12); w_reg = 0; break;
            case 0x15: v->status = (v->status & 0x3f) | (i12 & 0xfc0); push_flags(v); break;
            case 0x16: SVI(bt, seen(v).status & i12); w_reg = 0; break;
            case 0x17: SVI(bt, (seen(v).status & 0xfff) | i12); w_reg = 0; break;
            case 0x18: SVI(bt, seen(v).mac == vs); w_reg = 0; break;
            case 0x1a: SVI(bt, seen(v).mac & vs); w_reg = 0; break;
            case 0x1b: SVI(bt, seen(v).mac | vs); w_reg = 0; break;
            case 0x1c: SVI(bt, seen(v).clip & 0xfff); w_reg = 0; break;
            case 0x20: take = 1; tgt = next + i11 * 8; break;
            case 0x21: SVI(bt, (pc + 16) >> 3); take = 1; tgt = next + i11 * 8; break;
            case 0x24: take = 1; tgt = vs * 8; if (cap_dir && v->is1) cap_note('J', pc, tgt & v->mmask); break;
            case 0x25: SVI(bt, (pc + 16) >> 3); take = 1; tgt = vs * 8; if (cap_dir && v->is1) cap_note('J', pc, tgt & v->mmask); break;
            case 0x28: case 0x29: case 0x2c: case 0x2d: case 0x2e: case 0x2f: {
                s32 s, t;                            /* desvio enxerga o valor antigo de VI escrito na instrucao anterior; leitura de flags e de memoria (w_reg = 0) nao tem esse atraso, e uma espera entre as duas o anula */
                if (old_reg && v->cycle == old_at && old_reg == (int)bs) vs = old_val & 0xffff;
                if (old_reg && v->cycle == old_at && old_reg == (int)bt) vt = old_val & 0xffff;
                s = (s16)vs; t = (s16)vt; tgt = next + i11 * 8;
                switch (lo >> 25) { case 0x28: take = s == t; break; case 0x29: take = s != t; break; case 0x2c: take = s < 0; break; case 0x2d: take = s > 0; break; case 0x2e: take = s <= 0; break; default: take = s >= 0; }
                break; }
            case 0x40:
                k = lo & 63; a = (lo & 3) | (lo >> 6 & 31) << 2;
                if (k == 0x30) SVI(fd & 15, vs + vt);
                else if (k == 0x31) SVI(fd & 15, vs - vt);
                else if (k == 0x32) SVI(bt, vs + ((s32)(lo << 21) >> 27));
                else if (k == 0x34) SVI(fd & 15, vs & vt);
                else if (k == 0x35) SVI(fd & 15, vs | vt);
                else if (k < 0x3c) goto unknown;
                else {
                    int fsf = lo >> 21 & 3, ftf = lo >> 23 & 3; const float *S = v->vf[fs]; float x, y;
                    if (a == 0x30 || a == 0x31 || a == 0x35 || a == 0x37 || a == 0x3a || a == 0x38 || a == 0x3c || a >= 0x70) wait_vf(v, fs);
                    if (a == 0x38 || a == 0x39 || a == 0x3a) wait_vf(v, ft);
                    commit(v); x = cl(S[fsf]); y = cl(v->vf[ft][ftf]);
                    switch (a) {
                    case 0x30: memcpy(lr, S, 16); ld = ft; lm = m; break;
                    case 0x31: lr[0] = S[1]; lr[1] = S[2]; lr[2] = S[3]; lr[3] = S[0]; ld = ft; lm = m; break;
                    case 0x34: { u8 *q = qptr(v, vs); for (i = 0; i < 4; i++) lr[i] = u2f(rd32(q + i * 4)); ld = ft; lm = m; SVI(bs, vs + 1); break; }
                    case 0x35: { u8 *q = qptr(v, vt); for (i = 0; i < 4; i++) if (m >> i & 1) wr32(q + i * 4, f2u(S[i])); SVI(bt, vt + 1); break; }
                    case 0x36: { u8 *q; SVI(bs, vs - 1); q = qptr(v, vs - 1); for (i = 0; i < 4; i++) lr[i] = u2f(rd32(q + i * 4)); ld = ft; lm = m; break; }
                    case 0x37: { u8 *q; SVI(bt, vt - 1); q = qptr(v, vt - 1); for (i = 0; i < 4; i++) if (m >> i & 1) wr32(q + i * 4, f2u(S[i])); break; }
                    case 0x38: set_q(v, ps_div(x, y), 7); break;
                    case 0x39: set_q(v, sqrtf(fabsf(y)), 7); break;
                    case 0x3a: set_q(v, ps_div(x, sqrtf(fabsf(y))), 13); break;
                    case 0x3b: if (v->q_busy) { if ((s32)(v->q_when - v->cycle) > 0) v->cycle = v->q_when; commit(v); } break;
                    case 0x3c: SVI(bt, f2u(S[fsf])); break;
                    case 0x3d: for (i = 0; i < 4; i++) lr[i] = u2f((u32)(s32)(s16)vs); ld = ft; lm = m; break;
                    case 0x3e: { u8 *q = qptr(v, vs); for (i = 0; i < 3 && !(m >> i & 1); i++) { } SVI(bt, rd32(q + i * 4)); w_reg = 0; break; }
                    case 0x3f: { u8 *q = qptr(v, vs); for (i = 0; i < 4; i++) if (m >> i & 1) wr32(q + i * 4, vt); break; }
                    case 0x40: v->r = ((v->r << 1) ^ (v->r >> 4 & 1) ^ (v->r >> 22 & 1)) & 0x7fffff;   /* fallthrough */
                    case 0x41: for (i = 0; i < 4; i++) lr[i] = u2f(v->r | 0x3f800000); ld = ft; lm = m; break;
                    case 0x42: v->r = f2u(S[fsf]) & 0x7fffff; break;
                    case 0x43: v->r = (v->r ^ f2u(S[fsf])) & 0x7fffff; break;
                    case 0x64: for (i = 0; i < 4; i++) lr[i] = u2f(v->p); ld = ft; lm = m; break;
                    case 0x68: SVI(bt, v->top); break;
                    case 0x69: SVI(bt, v->itop); break;
                    case 0x6c: vu_kick(v, vs); break;
                    case 0x70: set_p(v, sum3(S), 11); break;
                    case 0x71: set_p(v, ps_div(1, sum3(S)), 18); break;
                    case 0x72: set_p(v, sqrtf(sum3(S)), 18); break;
                    case 0x73: set_p(v, ps_div(1, sqrtf(sum3(S))), 24); break;
                    case 0x74: set_p(v, atan2f(S[1], S[0]), 54); break;
                    case 0x75: set_p(v, atan2f(S[2], S[0]), 54); break;
                    case 0x76: set_p(v, S[0] + S[1] + S[2] + S[3], 12); break;
                    case 0x78: set_p(v, sqrtf(fabsf(x)), 12); break;
                    case 0x79: set_p(v, ps_div(1, sqrtf(fabsf(x))), 18); break;
                    case 0x7a: set_p(v, ps_div(1, x), 12); break;
                    case 0x7b: if (v->p_busy) { if ((s32)(v->p_when - v->cycle) > 0) v->cycle = v->p_when; commit(v); } break;
                    case 0x7c: set_p(v, sinf(x), 29); break;
                    case 0x7d: set_p(v, atanf(x), 54); break;
                    case 0x7e: set_p(v, expf(-x), 44); break;
                    default: goto unknown;
                    }
                }
                break;
            default:
            unknown:
                if (!vu_unknown) printf("VU%d: instrucao inferior desconhecida %08x em %x\n", v->is1, lo, pc);
                vu_unknown++;
            }
        }
        if (ld) { for (i = 0; i < 4; i++) if (lm >> i & 1) v->vf[ld][i] = lr[i]; v->ready[ld] = v->cycle + 4; }
        if (ud == 32) { for (i = 0; i < 4; i++) if (um >> i & 1) v->acc[i] = ur[i]; }
        else if (ud) { for (i = 0; i < 4; i++) if (um >> i & 1) v->vf[ud][i] = ur[i]; v->ready[ud] = v->cycle + 4; }
        old_reg = w_reg; old_val = w_old; old_at = ++v->cycle;
        if (stop_after) { if (v->is1) pc1 = (jump_after ? jump_to : pc + 8) & v->mmask; break; }   /* fim junto com desvio: o MSCNT continua no destino */
        if (up >> 30 & 1) end = 1;
        if (take) { branch = 1; target = tgt; }
        pc = (jump_after ? jump_to : next) & v->mmask;
        if (++steps > 2000000) { ev(c, "VU%u: programa sem fim em %x", v->is1, pc, 0, 0); break; }
    }
    if (v->q_busy) { v->q = v->nq; v->q_busy = 0; } if (v->p_busy) { v->p = v->np; v->p_busy = 0; }
}

/* ---- versao rapida: instrucoes decodificadas uma vez e contas de 4 em 4. run() acima e a referencia (PS2_VUCMP=1 compara) ---- */
enum { U_NOP, U_ADD, U_SUB, U_MADD, U_MSUB, U_MAX, U_MINI, U_MUL, U_ITOF, U_FTOI, U_ABS, U_CLIP, U_OPMULA, U_OPMSUB };
enum { S_FULL, S_BC, S_Q, S_I };
enum { L_NONE = 0xff };
typedef struct { u8 ok, u, src, bc, us, ut, ud, um, l, ls, lt, ld, lm, fsf, ftf, wl; u8 e, ibit, wa, wb, wq; s32 imm; u32 raw; } Dec;
static Dec dec[2][2048]; static u8 needs_mac[2] = { 1, 1 };
/* Copia microcodigo novo; se for igual ao que ja estava la, nada precisa ser refeito. */
/* Programas que chegam pelo numero (fila_micro): cada faixa de 2 KB guarda a pilha de quem escreveu nela, do mais novo ao mais velho que ainda aparece por baixo; os bytes so vao
 * para a memoria se alguem precisar deles (programa ainda nao visto nesta combinacao, ou interpretador). O resumo sai dos numeros. */
static struct { u32 id[8]; u16 a[8], b[8], o[8]; int n; } pilha[8];   /* o: onde a faixa comeca dentro do programa */
 static u64 pilha_sum[8]; static u32 pilha_suja, cru = 1; static int por_numero;
static void vu_por_na_memoria(void) {
    int s, i; if (!pilha_suja) return;
    for (s = 0; s < 8; s++) if (pilha_suja >> s & 1) for (i = pilha[s].n; i-- > 0;) if (pilha[s].id[i] < MICROS) { const Micro *m = &micros[pilha[s].id[i]]; const u32 q = pilha[s].b[i] - pilha[s].a[i]; memcpy(vu_mem + 0x8000 + s * 2048 + pilha[s].a[i], m->data + pilha[s].o[i], q); vu_code_changed(1, s * 2048 + pilha[s].a[i], q); }
    pilha_suja = 0;
}
static u64 mix_code(u64 a, u64 b);
static void empilha(int s, u32 id, u32 a, u32 b, u32 o) {
    int i, k; u64 h = 77 + (u32)s; if (pilha[s].n && pilha[s].id[0] == id && pilha[s].a[0] == a && pilha[s].o[0] == o) return;
    for (i = k = 0; i < pilha[s].n; i++) if (pilha[s].a[i] < a || pilha[s].b[i] > b) { pilha[s].id[k] = pilha[s].id[i]; pilha[s].a[k] = pilha[s].a[i]; pilha[s].o[k] = pilha[s].o[i]; pilha[s].b[k++] = pilha[s].b[i]; }
    if (k > 7) { vu_por_na_memoria(); k = 1; pilha[s].id[0] = MICROS + cru++; pilha[s].a[0] = 0; pilha[s].b[0] = 2048; pilha[s].o[0] = 0; }
    for (i = k; i > 0; i--) { pilha[s].id[i] = pilha[s].id[i - 1]; pilha[s].a[i] = pilha[s].a[i - 1]; pilha[s].b[i] = pilha[s].b[i - 1]; pilha[s].o[i] = pilha[s].o[i - 1]; }
    pilha[s].id[0] = id; pilha[s].a[0] = (u16)a; pilha[s].b[0] = (u16)b; pilha[s].o[0] = (u16)o; pilha[s].n = k + 1; for (i = 0; i <= k; i++) h = mix_code(h, (u64)pilha[s].id[i] << 32 | (u32)pilha[s].o[i] << 16 | pilha[s].a[i]); pilha_sum[s] = h;
}
void vu_micro(u32 id, u32 off) {
    u32 n = micros[id].n, o = 0; por_numero = 1;     /* pode ocupar duas faixas: sem isto, dois programas voltavam ao caminho antigo e derrubavam o resumo 40 vezes por quadro */
    while (n) { const u32 s = off >> 11, a = off & 2047, q = n < 2048 - a ? n : 2048 - a; empilha((int)s, id, a, a + q, o); pilha_suja |= 1u << s; off += q; o += q; n -= q; }
}
/* Escrita direta de codigo: o que estava pendente vai para a memoria, e as faixas tocadas passam a ter um dono novo. */
static void vu_cru(int unit, u32 off, u32 n) { u32 s; if (!unit || !por_numero) return; for (s = off >> 11; s < 8 && s <= off + (n ? n - 1 : 0) >> 11; s++) empilha((int)s, MICROS + cru++, 0, 2048, 0); }
/* O processador vai escrever direto na memoria da VU1. */
void vu_antes_de_escrever(void) { vu_por_na_memoria(); vu_cru(1, 0, 0x4000); }
void vu_load_code(int unit, u32 off, const u8 *p, u32 n) {
    if (unit) vu_por_na_memoria();
    u8 *m = vu_mem + (unit ? 0x8000 : 0); const u32 lim = unit ? 0x4000 : 0x1000; u32 i;
    if (off + n > lim) { for (i = 0; i < n; i++) m[(off + i) & (lim - 1)] = p[i]; vu_code_changed(unit, 0, lim); vu_cru(unit, 0, lim); return; }
    if (!memcmp(m + off, p, n)) return;
    memcpy(m + off, p, n); vu_code_changed(unit, off, n); vu_cru(unit, off, n);
}
/* Microcodigo por blocos de 256 bytes. O jogo troca de programa centenas de vezes por quadro, sempre entre os mesmos: aqui so se anota o que mudou;
 * o resumo (find_unit) e a tabela do interpretador sao refeitos quando alguem precisa. */
static u64 new_hash[2] = { ~0ull, ~0ull }, new_dec[2];
void vu_code_changed(int unit, u32 off, u32 n) {
    const u32 a = off >> 8, b = n ? off + n - 1 >> 8 : a; const u64 m = (b >= 63 ? ~0ull : (1ull << (b + 1)) - 1) & ~((1ull << a) - 1);
    code_id[unit]++; new_hash[unit] |= m; new_dec[unit] |= m; stale[unit] = 1;
}
static void redo_dec(int unit) {
    u32 i, k; for (i = 0; i < 64; i++) if (new_dec[unit] >> i & 1) for (k = 0; k < 32; k++) dec[unit][i * 32 + k].ok = 0;
    new_dec[unit] = 0;
}
static u8 dest_mask(u32 x) { return (u8)((x >> 24 & 1) | (x >> 23 & 1) << 1 | (x >> 22 & 1) << 2 | (x >> 21 & 1) << 3); }
static void decode_vu(Dec *d, u32 lo, u32 up, u32 pc) {
    u32 fn = up & 63; int acc = 0; memset(d, 0, sizeof *d); d->ok = 1; d->raw = lo; d->e = up >> 30 & 1; d->ibit = up >> 31;
    d->ut = up >> 16 & 31; d->us = up >> 11 & 31; d->ud = up >> 6 & 31; d->um = dest_mask(up); d->u = U_NOP;
    if (fn >= 60) { fn = (up & 3) | (up >> 6 & 31) << 2; acc = 1; }
    if (acc && fn == 47) { }
    else if (acc && fn >= 16 && fn < 24) { d->u = fn < 20 ? U_ITOF : U_FTOI; d->bc = fn & 3; d->ud = d->ut; }
    else if (acc && fn == 29) { d->u = U_ABS; d->ud = d->ut; }
    else if (acc && fn == 31) { d->u = U_CLIP; d->ud = 0; }
    else if (fn == 46) { d->u = acc ? U_OPMULA : U_OPMSUB; d->um = 7; if (acc) d->ud = 32; }
    else {
        static const u8 ops28[12] = { 6, 4, 6, 5, 0, 2, 0, 2, 1, 3, 1, 3 }, isq[12] = { 1, 0, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0 }, ops40[8] = { 0, 2, 6, 4, 1, 3, 9, 5 }; int op = 9;
        if (fn < 28) { op = (int)(fn >> 2); d->src = S_BC; d->bc = fn & 3; } else if (fn < 40) { op = ops28[fn - 28]; d->src = isq[fn - 28] ? S_Q : S_I; } else if (fn < 48) op = ops40[fn - 40];
        if (op == 9 || (acc && (op == 4 || op == 5))) { if (!vu_unknown) printf("VU: instrucao superior desconhecida %08x\n", up); vu_unknown++; } else { d->u = (u8)(U_ADD + op); if (acc) d->ud = 32; }
    }
    if (d->ibit) { d->l = L_NONE; return; }
    { u32 op = lo >> 25; s32 i11 = (s32)(lo << 21) >> 21; d->lt = lo >> 16 & 31; d->ls = lo >> 11 & 31; d->ld = lo >> 6 & 31; d->lm = dest_mask(lo); d->fsf = lo >> 21 & 3; d->ftf = lo >> 23 & 3;
      d->imm = i11; d->l = (u8)op; d->wq = (u8)lower_waits(lo, &d->wa, &d->wb);
      if (op == 8 || op == 9) d->imm = (s32)((lo & 0x7ff) | (lo >> 10 & 0x7800)); else if (op >= 0x10 && op <= 0x13) d->imm = (s32)(lo & 0xffffff); else if (op >= 0x14 && op <= 0x17) d->imm = (s32)((lo & 0x7ff) | (lo >> 10 & 0x800));
      else if (op >= 0x20 && op < 0x30) d->imm = (s32)(pc + 8 + (u32)i11 * 8);
      else if (op == 0x40) { u32 k = lo & 63; d->l = k < 0x3c ? (u8)(0x40 + (k & 15)) : (u8)(0x80 + ((lo & 3) | (lo >> 6 & 31) << 2)); if (k == 0x32) d->imm = (s32)(lo << 21) >> 27; if (lo == 0x8000033c) d->l = L_NONE; } }
}
static void need_flags(Vu *v) {                      /* so calcula os flags MAC e de estado se algum programa carregado os le */
    u32 i; int u = v->is1; stale[u] = 0; needs_mac[u] = 0;
    for (i = 0; i <= v->mmask; i += 8) { u32 lo = rd32(v->micro + i), up = rd32(v->micro + i + 4), op = lo >> 25; if (!(up >> 31) && ((op >= 0x14 && op <= 0x18) || op == 0x1a || op == 0x1b)) { needs_mac[u] = 1; return; } }
}
static void run_fast(Ctx *c, Vu *v, u32 pc) {
    u32 steps = 0, target = 0, old_val = 0, old_at = 0, csr = v_begin(); int end = 0, branch = 0, old_reg = 0, i; const int unit = v->is1; Dec *const D = dec[unit]; const u32 mm = v->mmask;
    float (*const vf)[4] = v->vf; float tmp[4] __attribute__((aligned(16))), qv[4] __attribute__((aligned(16))), iv[4] __attribute__((aligned(16))); const V4 big = v_set1(3.402823466e38f), neg = v_set1(-3.402823466e38f);
#define SPREAD(d, x) (d[0] = d[1] = d[2] = d[3] = (x))
#define COMMIT() do { if (v->q_busy && v->cycle >= v->q_when) { v->q = v->nq; v->q_busy = 0; SPREAD(qv, cl(u2f(v->q))); } if (v->p_busy && v->cycle >= v->p_when) { v->p = v->np; v->p_busy = 0; } } while (0)
#define WAITF(n) do { if ((s32)(v->ready[n] - v->cycle) > 0) v->cycle = v->ready[n]; } while (0)
    if (new_dec[unit]) redo_dec(unit); if (stale[unit]) need_flags(v);
    SPREAD(qv, cl(u2f(v->q))); SPREAD(iv, cl(u2f(v->i))); v->ready[0] = v->cycle;
    for (;;) {
        const u32 at = pc & mm; Dec *d = &D[at >> 3]; V4 ur = big, lr = big; int ld = 0, lm = 0, take = 0, w_reg = 0; u32 w_old = 0, next = pc + 8, tgt = 0; const int stop_after = end, jump_after = branch; const u32 jump_to = target;
        if (!d->ok) decode_vu(d, rd32(v->micro + at), rd32(v->micro + at + 4), pc);
        branch = 0; WAITF(d->wa); WAITF(d->wb); if (d->wq) wait_q(v);
        if (d->u) {
            V4 a, b; WAITF(d->us); WAITF(d->ut); COMMIT(); a = v_load(vf[d->us]);
            if (d->u <= U_MUL) {
                switch (d->src) { case S_FULL: b = v_load(vf[d->ut]); break; case S_BC: b = v_bc(v_load(vf[d->ut]), d->bc); break; case S_Q: b = v_load(qv); break; default: b = v_load(iv); }
                a = v_cl(a, big); b = v_cl(b, big);
                switch (d->u) {
                case U_ADD: ur = CL(v_add(a, b)); break; case U_SUB: ur = CL(v_sub(a, b)); break;
                case U_MADD: ur = CL(v_add(v_load(v->acc), CL(v_mul(a, b)))); break; case U_MSUB: ur = CL(v_sub(v_load(v->acc), CL(v_mul(a, b)))); break;
                case U_MAX: ur = v_bmax(a, b); break; case U_MINI: ur = v_bmin(a, b); break; default: ur = CL(v_mul(a, b));
                }
                if (needs_mac[unit] && d->u != U_MAX && d->u != U_MINI) { v_store(tmp, ur); set_mac(v, tmp, d->um); }
            } else switch (d->u) {
                case U_ITOF: { static const float k[4] = { 1, 1.0f / 16, 1.0f / 4096, 1.0f / 32768 }; ur = v_itof(a); if (d->bc) ur = v_mul(ur, v_set1(k[d->bc])); break; }
                case U_FTOI: { static const float k[4] = { 1, 16, 4096, 32768 }; ur = v_cl(a, big); if (d->bc) ur = CL(v_mul(ur, v_set1(k[d->bc]))); ur = v_ftoi(ur); break; }
                case U_ABS: ur = v_abs(v_cl(a, big)); break;
                case U_CLIP: { const float w = fabsf(cl(vf[d->ut][3])), *f = vf[d->us]; u32 m = 0; for (i = 0; i < 3; i++) { const float x = cl(f[i]); if (x > w) m |= 1u << i * 2; if (x < -w) m |= 2u << i * 2; } v->clip = (v->clip << 6 | m) & 0xffffff; push_flags(v); break; }
                default: { V4 y = CL(v_mul(CL(v_rot1(a)), CL(v_load(vf[d->ut])))); float s[4], t[4], r[4]; (void)y; for (i = 0; i < 4; i++) { s[i] = cl(vf[d->us][i]); t[i] = cl(vf[d->ut][i]); }
                    for (i = 0; i < 3; i++) { float m = cl(s[(i + 1) % 3] * t[(i + 2) % 3]); r[i] = d->u == U_OPMULA ? m : cl(v->acc[i] - m); } r[3] = 0; memcpy(tmp, r, 16); ur = v_load(tmp); if (needs_mac[unit]) set_mac(v, r, 7); }
            }
        }
        COMMIT();
        if (d->ibit) { v->i = d->raw; SPREAD(iv, cl(u2f(v->i))); }
        else if (d->l != L_NONE) {
            const int bs = d->ls & 15, bt = d->lt & 15; u32 vs = VI(bs), vt = VI(bt); const s32 im = d->imm;
#define MSTORE(q_) do { u8 *q = (q_); WAITF(d->ls); if (d->lm == 15) v_storele(q, v_load(vf[d->ls])); else v_storele(q, v_sel(v_loadle(q), v_load(vf[d->ls]), m_load(vu_masks[d->lm]))); } while (0)
            switch (d->l) {
            case 0x00: lr = v_loadle(qptr(v, vs + (u32)im)); ld = d->lt; lm = d->lm; break;
            case 0x01: MSTORE(qptr(v, vt + (u32)im)); break;
            case 0x04: { u8 *q = qptr(v, vs + (u32)im); for (i = 0; i < 3 && !(d->lm >> i & 1); i++) { } SVI(bt, rd32(q + i * 4)); w_reg = 0; break; }
            case 0x05: { u8 *q = qptr(v, vs + (u32)im); for (i = 0; i < 4; i++) if (d->lm >> i & 1) wr32(q + i * 4, vt); break; }
            case 0x08: SVI(bt, vs + (u32)im); break;
            case 0x09: SVI(bt, vs - (u32)im); break;
            case 0x10: SVI(1, seen(v).clip == (u32)im); w_reg = 0; break;
            case 0x11: v->clip = (u32)im; push_flags(v); break;
            case 0x12: SVI(1, (seen(v).clip & (u32)im) != 0); w_reg = 0; break;
            case 0x13: SVI(1, ((seen(v).clip | (u32)im) & 0xffffff) == 0xffffff); w_reg = 0; break;
            case 0x14: SVI(bt, (seen(v).status & 0xfff) == (u32)im); w_reg = 0; break;
            case 0x15: v->status = (v->status & 0x3f) | ((u32)im & 0xfc0); push_flags(v); break;
            case 0x16: SVI(bt, seen(v).status & (u32)im); w_reg = 0; break;
            case 0x17: SVI(bt, (seen(v).status & 0xfff) | (u32)im); w_reg = 0; break;
            case 0x18: SVI(bt, seen(v).mac == vs); w_reg = 0; break;
            case 0x1a: SVI(bt, seen(v).mac & vs); w_reg = 0; break;
            case 0x1b: SVI(bt, seen(v).mac | vs); w_reg = 0; break;
            case 0x1c: SVI(bt, seen(v).clip & 0xfff); w_reg = 0; break;
            case 0x20: take = 1; tgt = (u32)im; break;
            case 0x21: SVI(bt, (pc + 16) >> 3); take = 1; tgt = (u32)im; break;
            case 0x24: take = 1; tgt = vs * 8; if (cap_dir && v->is1) cap_note('J', pc, tgt & v->mmask); break;
            case 0x25: SVI(bt, (pc + 16) >> 3); take = 1; tgt = vs * 8; if (cap_dir && v->is1) cap_note('J', pc, tgt & v->mmask); break;
            case 0x28: case 0x29: case 0x2c: case 0x2d: case 0x2e: case 0x2f: { s32 s, t;
                if (old_reg && v->cycle == old_at) { if (old_reg == bs) vs = old_val & 0xffff; if (old_reg == bt) vt = old_val & 0xffff; } s = (s16)vs; t = (s16)vt; tgt = (u32)im;
                switch (d->l) { case 0x28: take = s == t; break; case 0x29: take = s != t; break; case 0x2c: take = s < 0; break; case 0x2d: take = s > 0; break; case 0x2e: take = s <= 0; break; default: take = s >= 0; } break; }
            case 0x40: SVI(d->ld & 15, vs + vt); break;
            case 0x41: SVI(d->ld & 15, vs - vt); break;
            case 0x42: SVI(bt, vs + (u32)im); break;
            case 0x44: SVI(d->ld & 15, vs & vt); break;
            case 0x45: SVI(d->ld & 15, vs | vt); break;
            case 0x80 + 0x30: WAITF(d->ls); COMMIT(); lr = v_load(vf[d->ls]); ld = d->lt; lm = d->lm; break;
            case 0x80 + 0x31: WAITF(d->ls); COMMIT(); lr = v_rot1(v_load(vf[d->ls])); ld = d->lt; lm = d->lm; break;
            case 0x80 + 0x34: lr = v_loadle(qptr(v, vs)); ld = d->lt; lm = d->lm; SVI(bs, vs + 1); break;
            case 0x80 + 0x35: MSTORE(qptr(v, vt)); COMMIT(); SVI(bt, vt + 1); break;
            case 0x80 + 0x36: SVI(bs, vs - 1); lr = v_loadle(qptr(v, vs - 1)); ld = d->lt; lm = d->lm; break;
            case 0x80 + 0x37: SVI(bt, vt - 1); MSTORE(qptr(v, vt - 1)); COMMIT(); break;
            case 0x80 + 0x38: WAITF(d->ls); WAITF(d->lt); COMMIT(); set_q(v, ps_div(cl(vf[d->ls][d->fsf]), cl(vf[d->lt][d->ftf])), 7); SPREAD(qv, cl(u2f(v->q))); break;
            case 0x80 + 0x39: WAITF(d->lt); COMMIT(); set_q(v, sqrtf(fabsf(cl(vf[d->lt][d->ftf]))), 7); SPREAD(qv, cl(u2f(v->q))); break;
            case 0x80 + 0x3a: WAITF(d->ls); WAITF(d->lt); COMMIT(); set_q(v, ps_div(cl(vf[d->ls][d->fsf]), sqrtf(fabsf(cl(vf[d->lt][d->ftf])))), 13); SPREAD(qv, cl(u2f(v->q))); break;
            case 0x80 + 0x3b: if (v->q_busy) { if ((s32)(v->q_when - v->cycle) > 0) v->cycle = v->q_when; COMMIT(); } break;
            case 0x80 + 0x3c: WAITF(d->ls); COMMIT(); SVI(bt, f2u(vf[d->ls][d->fsf])); break;
            case 0x80 + 0x3d: SPREAD(tmp, u2f((u32)(s32)(s16)vs)); lr = v_load(tmp); ld = d->lt; lm = d->lm; break;
            case 0x80 + 0x3e: { u8 *q = qptr(v, vs); for (i = 0; i < 3 && !(d->lm >> i & 1); i++) { } SVI(bt, rd32(q + i * 4)); w_reg = 0; break; }
            case 0x80 + 0x3f: { u8 *q = qptr(v, vs); for (i = 0; i < 4; i++) if (d->lm >> i & 1) wr32(q + i * 4, vt); break; }
            case 0x80 + 0x40: v->r = ((v->r << 1) ^ (v->r >> 4 & 1) ^ (v->r >> 22 & 1)) & 0x7fffff;   /* fallthrough */
            case 0x80 + 0x41: SPREAD(tmp, u2f(v->r | 0x3f800000)); lr = v_load(tmp); ld = d->lt; lm = d->lm; break;
            case 0x80 + 0x42: v->r = f2u(vf[d->ls][d->fsf]) & 0x7fffff; break;
            case 0x80 + 0x43: v->r = (v->r ^ f2u(vf[d->ls][d->fsf])) & 0x7fffff; break;
            case 0x80 + 0x64: SPREAD(tmp, u2f(v->p)); lr = v_load(tmp); ld = d->lt; lm = d->lm; break;
            case 0x80 + 0x68: SVI(bt, v->top); break;
            case 0x80 + 0x69: SVI(bt, v->itop); break;
            case 0x80 + 0x6c: vu_kick(v, vs); break;
            case 0x80 + 0x7b: if (v->p_busy) { if ((s32)(v->p_when - v->cycle) > 0) v->cycle = v->p_when; COMMIT(); } break;
            default: if (d->l >= 0x80 + 0x70 && d->l < 0x80 + 0x7f) {
                const float *S = vf[d->ls]; float x; WAITF(d->ls); COMMIT(); x = cl(S[d->fsf]);
                switch (d->l - 0x80) {
                case 0x70: set_p(v, sum3(S), 11); break; case 0x71: set_p(v, ps_div(1, sum3(S)), 18); break; case 0x72: set_p(v, sqrtf(sum3(S)), 18); break; case 0x73: set_p(v, ps_div(1, sqrtf(sum3(S))), 24); break;
                case 0x74: set_p(v, atan2f(S[1], S[0]), 54); break; case 0x75: set_p(v, atan2f(S[2], S[0]), 54); break; case 0x76: set_p(v, S[0] + S[1] + S[2] + S[3], 12); break; case 0x78: set_p(v, sqrtf(fabsf(x)), 12); break;
                case 0x79: set_p(v, ps_div(1, sqrtf(fabsf(x))), 18); break; case 0x7a: set_p(v, ps_div(1, x), 12); break; case 0x7c: set_p(v, sinf(x), 29); break; case 0x7d: set_p(v, atanf(x), 54); break; case 0x7e: set_p(v, expf(-x), 44); break;
                default: vu_unknown++; } }
                else { if (!vu_unknown) printf("VU%d: instrucao inferior desconhecida %08x em %x\n", unit, d->raw, pc); vu_unknown++; }
            }
        }
        if (ld) { v_store(vf[ld], lm == 15 ? lr : v_sel(v_load(vf[ld]), lr, m_load(vu_masks[lm]))); v->ready[ld] = v->cycle + 4; }
        if (d->ud && d->u && d->u != U_CLIP) { float *o = d->ud == 32 ? v->acc : vf[d->ud]; v_store(o, d->um == 15 ? ur : v_sel(v_load(o), ur, m_load(vu_masks[d->um]))); if (d->ud != 32) v->ready[d->ud] = v->cycle + 4; }
        old_reg = w_reg; old_val = w_old; old_at = ++v->cycle;
        if (stop_after) { if (v->is1) pc1 = (jump_after ? jump_to : pc + 8) & mm; break; }
        if (d->e) end = 1;
        if (take) { branch = 1; target = tgt; }
        pc = (jump_after ? jump_to : next) & mm;
        if (++steps > 2000000) { ev(c, "VU%u: programa sem fim em %x", unit, pc, 0, 0); break; }
    }
    if (v->q_busy) { v->q = v->nq; v->q_busy = 0; } if (v->p_busy) { v->p = v->np; v->p_busy = 0; }
    v_end(csr);
}
int vu_compare; static u32 cmp_runs, cmp_bad;
/* Usa o programa traduzido para C, se houver um para este microcodigo; senao interpreta. */
static u32 no_unit, bails, native, vu_searches; static int vu_interp;
static u64 mix_code(u64 a, u64 b) { a = (a ^ b) * 0x9e3779b97f4a7c15ull; return a ^ a >> 29; }
/* Resumo da memoria de programa inteira; so relê os blocos que mudaram. */
static u64 code_sum(Vu *v) {
    static u64 part[2][64], sum[2]; const int u = v->is1; const u32 blocks = (v->mmask + 1) >> 8; u64 m = new_hash[u]; u32 i;
    if (u && por_numero) return pilha_sum[0] ^ pilha_sum[1] ^ pilha_sum[2] ^ pilha_sum[3] ^ pilha_sum[4] ^ pilha_sum[5] ^ pilha_sum[6] ^ pilha_sum[7];
    if (!m) return sum[u];
    for (i = 0; i < blocks; i++) if (m >> i & 1) { u64 h = i + 1; gs_hash(v->micro + i * 256, 256, &h); sum[u] ^= part[u][i] ^ h; part[u][i] = h; }
    new_hash[u] = 0; return sum[u];
}
static const VuUnit *find_unit(Vu *v, u32 pc) {
    static struct { u64 sum; u32 pc, on; const VuUnit *u; } known[2][4096]; const u64 sum = code_sum(v); const u32 at = (u32)(mix_code(sum, pc) >> 40) & 4095;
    const VuUnit *const all = v->is1 ? vu_units : vu0_units, *u = 0; const u32 total = v->is1 ? vu_unit_count : vu0_unit_count; u32 i, k;
    if (known[v->is1][at].on && known[v->is1][at].sum == sum && known[v->is1][at].pc == pc) return known[v->is1][at].u;
    vu_searches++; if (v->is1) vu_por_na_memoria();
    for (i = 0; i < total; i++) if (all[i].pc == pc) {
        const u16 *g = all[i].ranges; const u8 *p = all[i].code;
        for (k = 0; g[k + 1]; p += g[k + 1] - g[k], k += 2) if (memcmp(v->micro + g[k], p, g[k + 1] - g[k])) break;
        if (!g[k + 1]) { u = &all[i]; break; }
    }
    if (!u) { static u32 said[64], ns; for (i = 0; i < ns; i++) if (said[i] == pc) break; if (i == ns && ns < 64) { said[ns++] = pc; printf("VU%d: programa em %x sem traducao, interpretado (capturar com PS2_VUCAP%s)\n", v->is1, pc, v->is1 ? "" : "0"); } }
    known[v->is1][at].sum = sum; known[v->is1][at].pc = pc; known[v->is1][at].u = u; known[v->is1][at].on = 1; return u;
}
/* No console, o que faltou traduzir fica gravado ao lado do jogo (vuXXXXXXXX.bin e .txt) para entrar em recomp/microvu. */
static const char *miss_dir(void) {
#ifdef __XSDK__
    return "game:/vu";
#else
    static int k = -1; static const char *d; if (k < 0) { d = getenv("PS2_VUFALTA"); k = 1; } return d;
#endif
}
static void miss_jump(Vu *v, u32 pc, u32 to) { if (!miss_dir() || !cap_left) return; cap_left--; cap_dir = miss_dir(); cap_program(v, pc); cap_note('J', v->end_pc, to); cap_dir = 0; }
#ifdef VU_RECEITAS
#define TB_MS 49875
/* Teste no console: a cada 32 quadros a VU1 alterna entre a linha da VIF (R0) e a propria (R1); o registro soma o tempo da etapa inteira (VIF + VU1), so em cena. */
static struct { u64 t, v; u32 q, k; } vu_soma[2];
void vu_new_frame(void) {
    static u32 f, k0; static u64 t0, v0; const u64 t = prof.vif, v = prof.vu1; const u32 d = kick_n - k0;
    if (f % 32 && d > 20000 && t - t0 < 100 * (u64)TB_MS) { vu_soma[vu1_split].t += t - t0; vu_soma[vu1_split].v += v - v0; vu_soma[vu1_split].q++; vu_soma[vu1_split].k += d; }
    t0 = t; v0 = v; k0 = kick_n; if (++f % 32 == 0) vu1_split = (int)(f / 32 & 1);
}
int vu_receitas_texto(char *s, int n) { int i, p = 0; for (i = 0; i < 2; i++) p += snprintf(s + p, (size_t)(n - p), " R%d %.2f ms/q (vu1 %.2f) %.4f us/qw (%u q)", i, vu_soma[i].q ? (double)vu_soma[i].t / TB_MS / vu_soma[i].q : 0, vu_soma[i].q ? (double)vu_soma[i].v / TB_MS / vu_soma[i].q : 0, vu_soma[i].k ? (double)vu_soma[i].t * 1000 / TB_MS / vu_soma[i].k : 0, vu_soma[i].q); return p; }
#endif
static void run_best(Ctx *c, Vu *v, u32 pc) {
    const VuUnit *u = !vu_interp ? find_unit(v, pc) : 0;
    if (v->is1 && !u) vu_por_na_memoria();
    if (u) { u32 s = v_begin(), r = u->fn(v, pc); v_end(s); native++; if (r == ~0u) { if (v->is1) pc1 = v->end_pc & v->mmask; return; } bails++; if (v->is1) vu_por_na_memoria(); miss_jump(v, pc, r); { static u32 said[32], ns, i; for (i = 0; i < ns; i++) if (said[i] == r) break; if (i == ns && ns < 32) { said[ns++] = r; printf("VU1: programa de %x segue interpretado a partir de %x\n", pc, r); } } pc = r; } else if (v->is1) { no_unit++; if (miss_dir() && cap_left && !vu_interp) { cap_left--; cap_dir = miss_dir(); cap_program(v, pc); run(c, v, pc); cap_dir = 0; return; } }
    run_fast(c, v, pc);
}
/* PS2_VUCAP0=pasta: o mesmo para a VU0 (4 KB, sem desvios indiretos). */
static const char *cap0;
static void cap_vu0(Vu *v, u32 pc) {
    static struct { u32 id, pc; } had[512]; static u32 n; u32 i, h = 2166136261u; char nm[300]; FILE *f; for (i = 0; i < 0x1000; i += 4) h = (h ^ rd32(v->micro + i)) * 16777619u;
    for (i = 0; i < n; i++) if (had[i].id == h && had[i].pc == pc) return; if (n == 512) return; had[n].id = h; had[n++].pc = pc;
    snprintf(nm, sizeof nm, "%s/%08x.bin", cap0, h); if ((f = fopen(nm, "wb"))) { fwrite(v->micro, 1, 0x1000, f); fclose(f); } snprintf(nm, sizeof nm, "%s/%08x.txt", cap0, h); if ((f = fopen(nm, "a"))) { fprintf(f, "E %x 0\n", pc); fclose(f); }
}
/* Roda as duas versoes a partir do mesmo estado e confere registradores e memoria. */
static void run_checked(Ctx *c, Vu *v, u32 pc) {
    v->cycle += 64;   /* entre dois programas tudo o que estava em andamento termina */
    static u8 m0[0x4000], m1[0x4000]; float f0[33][4], f1[33][4]; Vu s0, s1; u32 p0 = pc1, p1, i, n = v->dmask + 1, bad = 0;
    if (cap0 && !v->is1) cap_vu0(v, pc);
    if (v->is1 && (cap_dir || vu_compare)) vu_por_na_memoria();
    if (cap_dir && v->is1 && hw_stats.vblanks >= cap_from) { cap_program(v, pc); run(c, v, pc); return; }
    if (!vu_compare) { run_best(c, v, pc); return; }
    memcpy(m0, v->data, n); memcpy(f0, v->vf, 512); memcpy(f0[32], v->acc, 16); s0 = *v;
    no_kick = 1; run(c, v, pc); no_kick = 0; memcpy(m1, v->data, n); memcpy(f1, v->vf, 512); memcpy(f1[32], v->acc, 16); s1 = *v; p1 = pc1;
    memcpy(v->data, m0, n); memcpy(v->vf, f0, 512); memcpy(v->acc, f0[32], 16); *v = s0; pc1 = p0; run_best(c, v, pc); cmp_runs++;
    for (i = 0; i < 32 * 4; i++) if (f2u(v->vf[i / 4][i % 4]) != f2u(f1[i / 4][i % 4])) { if (cmp_bad < 12) printf("VUCMP pc=%x vf%u.%u ref=%08x novo=%08x\n", pc, i / 4, i % 4, f2u(f1[i / 4][i % 4]), f2u(v->vf[i / 4][i % 4])); bad = 1; break; }
    for (i = 0; i < 16; i++) if ((v->vi[i] ^ s1.vi[i]) & 0xffff) { if (cmp_bad < 12) printf("VUCMP pc=%x vi%u ref=%x novo=%x\n", pc, i, s1.vi[i], v->vi[i]); bad = 1; }
    for (i = 0; i < n; i += 4) if (memcmp(v->data + i, m1 + i, 4)) { if (cmp_bad < 12) printf("VUCMP pc=%x mem %x ref=%08x novo=%08x\n", pc, i, rd32(m1 + i), rd32(v->data + i)); bad = 1; break; }
    if (v->q != s1.q || pc1 != p1 || v->clip != s1.clip) { if (cmp_bad < 12) printf("VUCMP pc=%x q %x/%x ciclos %u/%u pc1 %x/%x clip %x/%x\n", pc, s1.q, v->q, s1.cycle, v->cycle, p1, pc1, s1.clip, v->clip); bad = 1; }
    cmp_bad += bad;
}
void vu_init(void) { cap0 = getenv("PS2_VUCAP0"); cap_dir = getenv("PS2_VUCAP"); if (getenv("PS2_VUCAP_DE")) cap_from = (u32)atoi(getenv("PS2_VUCAP_DE")); vu_interp = getenv("PS2_VUINTERP") != 0; }
void vu_report(void) { printf("VU1: %u execucoes traduzidas, %u interpretadas, %u devolvidas no meio, %u buscas\n", native, no_unit, bails, vu_searches); if (vu_compare) printf("VUCMP: %u execucoes comparadas, %u diferentes\n", cmp_runs, cmp_bad); }
void vu0_run(Ctx *c, u32 pc) {
    static Vu v; int i;
    v.vf = (float (*)[4])c->vf; v.acc = (float *)&c->vacc; v.micro = vu_mem; v.data = vu_mem + 0x4000; v.mmask = 0xfff; v.dmask = 0xfff;
    for (i = 0; i < 16; i++) v.vi[i] = c->vi[i];
    v.q = v_lanei(c->vq, 0); v.i = v_lanei(c->vimm, 0); v.r = c->vi[20] & 0x7fffff; v.clip = c->vi[18];
    {   /* programa ja achado e codigo da VU0 sem mudar desde entao: direto, sem a procura */
        static struct { u32 id, pc; const VuUnit *u; } had[64]; const u32 k = pc >> 3 & 63; const u64 t0 = ticks();
        if (had[k].u && had[k].id == code_id[0] && had[k].pc == pc && !vu_compare && !cap0) { u32 s, r; v.cycle += 64; s = v_begin(); r = had[k].u->fn(&v, pc); v_end(s); if (r != ~0u) run_fast(c, &v, r); }
        else { run_checked(c, &v, pc); if (!vu_interp) { had[k].u = find_unit(&v, pc); had[k].id = code_id[0]; had[k].pc = pc; } }
        prof.vu0 += ticks() - t0; } hw_stats.vu0++;
    for (i = 1; i < 16; i++) c->vi[i] = v.vi[i] & 0xffff;
    c->vq = v_set1(cl(u2f(v.q))); c->vimm = v_set1(cl(u2f(v.i))); c->vi[20] = v.r; c->vi[16] = v.status; c->vi[17] = v.mac; c->vi[18] = v.clip;
}
u32 vu1_pc(void) { return pc1; }
void vu1_run(Ctx *c, int cont, u32 pc, u32 top, u32 itop) {
    v1.vf = vf1; vf1[0][3] = 1; v1.acc = acc1; v1.micro = vu_mem + 0x8000; v1.data = vu_mem + 0xc000; v1.mmask = v1.dmask = 0x3fff; v1.is1 = 1; v1.top = top; v1.itop = itop;
#ifdef VU_COPIA_B
    v1.b = VU_COPIA_B;
#endif
    (void)cont; { u64 t0 = ticks(), g0 = prof.gs; run_checked(c, &v1, pc); prof.vu1 += ticks() - t0 - (fila_on ? 0 : prof.gs - g0); } hw_stats.vu1++;
}
#ifndef VU_COPIA_B
u32 vu_buscas(void) { return vu_searches; }
#endif

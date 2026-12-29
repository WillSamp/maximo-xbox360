/* VIF: interpreta o fluxo que vai para as VUs (codigo, dados compactados e pacotes diretos ao GS). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sistema.h"
#include "fila.h"
#include "vuvec.h"
typedef struct { u8 *b, *raw; u32 n, cap; u32 cl, wl, mode, mask, row[4], col[4], base, ofst, tops, itops, dbf, last_pc; } Vif;
static Vif vif[2]; static int unlit = 1, own_light, new_mat, light_skin, world_on; static u8 world[64];   /* desde o ultimo programa novo: veio luz (862)? veio material (871)? A luz que esta la e de um personagem? */
/* Na pausa o jogo pula o primeiro preparo do quadro (ver vif_run): sem zerar aqui, o cenario herda o rascunho das sombras do quadro anterior (placas claras no chao). */
#ifdef VU_RECEITAS
void vu_new_frame(void);
#else
#define vu_new_frame() ((void)0)
#endif
/* DESLIGADO (vu1_split = 0): no console a etapa ficou 23% mais lenta que com a VU1 na linha da VIF (11 mil quadros de cada).
 * A VU1 em linha propria (nucleo 2, ao lado desta): enquanto ela calcula um lado da memoria, a VIF desempacota no outro, como no PS2. So vai junto o que o fluxo manda para
 * o lado livre (endereco relativo a TOPS, com OFST); todo o resto espera a VU1 parar. PS2_VUATRASO=1 (PC): sem linha, cada calculo fica para o ultimo instante permitido;
 * se a imagem nao muda, nenhuma ordem intermediaria muda. */
int vu1_line, vu1_split = 0; static int lazy = -1, waiting_run; static struct { u32 cont, pc, top, itop; } job; static u32 job_sent __attribute__((aligned(128))), job_done __attribute__((aligned(128))); static Ctx *job_c;
int vif_leve;                                        /* 1: quadro da outra copia: so acompanha o que fica guardado (programas, constantes, registradores), sem calcular */
static u32 n_start, n_side, n_wait, n_busy;
static void vu1_idle(void) {
    if (vu1_line) { u32 k = 0; if (__atomic_load_n(&job_done, __ATOMIC_ACQUIRE) != job_sent) { n_busy++; while (__atomic_load_n(&job_done, __ATOMIC_ACQUIRE) != job_sent) fila_spin(&k); } }
    else if (waiting_run) { waiting_run = 0; vu1_run(job_c, (int)job.cont, job.pc, job.top, job.itop); }
}
void vif1_idle(void) { vu1_idle(); }
/* Laco da linha da VU1. */
void vu1_loop(Ctx *c, const int *stop) {
    u32 mine = 0, k = 0;
    for (;;) {
        if (__atomic_load_n(&job_sent, __ATOMIC_ACQUIRE) == mine) { if (__atomic_load_n(stop, __ATOMIC_ACQUIRE)) return; fila_spin(&k); continue; }
        k = 0; vu1_run(c, (int)job.cont, job.pc, job.top, job.itop); __atomic_store_n(&job_done, ++mine, __ATOMIC_RELEASE);
    }
}
void vif_report(void) { printf("VIF1: %u programas, %u envios ao lado livre, %u que esperam, %u esperas de fato\n", n_start, n_side, n_wait, n_busy); }
void vif1_new_frame(void) { vu1_idle(); vu_new_frame(); world_on = 0; unlit = 1; memset(vu_mem + 0xc000 + 862 * 16, 0, 9 * 16); }
static u32 rd(const u8 *p) { u32 x; memcpy(&x, p, 4); return LE32(x); }

void vif_feed(int u, const u8 *p, u32 bytes) {
    Vif *f = &vif[u];
    if (f->n + bytes > f->cap) {                     /* alinhado em 16: os caminhos rapidos leem vetores daqui */
        u8 *raw, *b; f->cap = (f->n + bytes) * 2; raw = malloc(f->cap + 16); b = raw + (16 - ((size_t)raw & 15)); if (f->n) memcpy(b, f->b, f->n); free(f->raw); f->raw = raw; f->b = b;
    }
    memcpy(f->b + f->n, p, bytes); f->n += bytes;
}
static u32 elem(const u8 *p, u32 vl, u32 usn) {
    if (vl == 0) return rd(p);
    if (vl == 1) { u32 x = p[0] | p[1] << 8; return usn ? x : (u32)(s32)(s16)x; }
    return usn ? p[0] : (u32)(s32)(s8)p[0];
}
static u32 unpack_reads(u32 cl, u32 wl, u32 num) { if (!wl) wl = 256; if (wl <= cl) return num; return cl * (num / wl) + (num % wl < cl ? num % wl : cl); }
static void unpack(int u, Vif *f, u32 code, const u8 *p) {
    u32 vn = code >> 26 & 3, vl = code >> 24 & 3, m = code >> 28 & 1, num = code >> 16 & 255, usn = code >> 14 & 1, a = code & 0x3ff, k, cyc = 0;
    u32 wl = f->wl ? f->wl : 256, cl = f->cl, size = vl == 3 ? 2 : (vn + 1) * (4 >> vl); u8 *mem = vu_mem + (u ? 0xc000 : 0x4000); u32 lim = u ? 0x3ff : 0xff;
    if (!num) num = 256;
    if (u && (code >> 15 & 1)) a += f->tops;
    if (!m && !f->mode && vl != 3 && wl <= cl && (a & lim) + (num - 1) / wl * cl + wl <= lim + 1) {   /* formatos comuns, sem mascara nem soma */
        u8 *q = mem + (a & lim) * 16; const u32 gap = (cl - wl) * 16;
        if (vn == 3 && vl == 0 && !gap) { memcpy(q, p, num * 16); return; }
        #define ROWS(OP, STEP) for (k = 0; k < num; k++) { b_store(q, OP(b_loadu(p))); p += STEP; q += 16; if (++cyc == wl) { cyc = 0; q += gap; } } return
        if (vl == 0) switch (vn) { case 3: ROWS(, 16); case 2: ROWS(b_xyz0, 12); case 1: ROWS(b_dup8, 8); }
        else if (vl == 2 && vn == 3) { if (usn) { ROWS(b_u8x4, 4); } ROWS(b_s8x4, 4); }
    }
    for (k = 0; k < num; k++) {
        u32 d[4] = { 0, 0, 0, 0 }, i, c4 = cyc > 3 ? 3 : cyc; u8 *q = mem + (a & lim) * 16;
        if (wl <= cl || cyc < cl) {
            if (vl == 3) { u32 x = p[0] | p[1] << 8; d[0] = (x & 31) << 3; d[1] = (x >> 5 & 31) << 3; d[2] = (x >> 10 & 31) << 3; d[3] = (x >> 15) << 7; }
            else {
                u32 es = 4 >> vl; for (i = 0; i <= vn; i++) d[i] = elem(p + i * es, vl, usn);
                if (vn == 0) d[1] = d[2] = d[3] = d[0]; else if (vn == 1) { d[2] = d[0]; d[3] = d[1]; }
            }
            p += size;
        }
        for (i = 0; i < 4; i++) {
            u32 sel = m ? f->mask >> (c4 * 8 + i * 2) & 3 : 0, x = d[i];
            if (sel == 3) continue;
            if (sel == 1) x = f->row[i]; else if (sel == 2) x = f->col[c4];
            else if (vl != 3 && f->mode) { x += f->row[i]; if (f->mode == 2) f->row[i] = x; }
            x = LE32(x); memcpy(q + i * 4, &x, 4);
        }
        a++; cyc++;
        if (cyc >= wl) { cyc = 0; if (cl > wl) a += cl - wl; }
    }
}
static u32 code_need(u32 code, u32 cl, u32 wl) {     /* bytes de dados depois do codigo */
    const u32 cmd = code >> 24 & 0x7f, num = code >> 16 & 255, imm = code & 0xffff;
    if (cmd == 0x20) return 4; if (cmd == 0x30 || cmd == 0x31) return 16; if (cmd == 0x4a) return (num ? num : 256) * 8;
    if (cmd == 0x50 || cmd == 0x51) return (imm ? imm : 65536) * 16;
    if (cmd >= 0x60) { u32 vl = cmd & 3, vn = cmd >> 2 & 3; return (unpack_reads(cl, wl, num ? num : 256) * (vl == 3 ? 2 : (vn + 1) * (4 >> vl)) + 3) & ~3u; }
    return 0;
}
/* Com a linha de montagem: o jogo so percorre os codigos, para interromper no ponto certo do fluxo; quem executa e a outra linha. */
static u32 skip, irq, scan_cl, scan_wl, orfa;       /* orfa: ordem de programa (0x4a) no fim de um pedaco, com o conteudo no seguinte (a ordem viaja na etiqueta da DMA) */
#define cl scan_cl
#define wl scan_wl
int vif_soma;                                        /* 1: o fluxo ja usou o modo que soma nos registradores; resumos deixam de valer */
void vif1_scan(Ctx *c, const u8 *p, u32 bytes) {
    u32 at = 0, seg = 0; int meio = 0;
    if (bytes == 8 && !skip && !orfa && !irq) { u64 v; memcpy(&v, p, 8); if (!v) return; }   /* etiqueta com duas ordens vazias */
    if (orfa) {
        const u32 code = orfa, n = code_need(code, cl, wl); orfa = 0;
        if (bytes >= n && fila_micro(p, (code & 0xffff) * 8 & 0x3fff, n)) { at = seg = n; meio = 1; if (at == bytes) return; }
        else { const u32 z = LE32(code); fila_vif((const u8 *)&z, 4); skip = n; }
    }
    while (at < bytes) {
        if (skip) { const u32 n = skip < bytes - at ? skip : bytes - at; at += n; skip -= n; }
        else { const u32 code = rd(p + at), cmd = code >> 24 & 0x7f;
            if (cmd == 0x4a && !(code >> 31)) {
                const u32 n = code_need(code, cl, wl); if (at + 4 + n <= bytes) { if (at > seg) { if (meio) fila_resto(p + seg, at - seg); else fila_vif(p + seg, at - seg); seg = at; meio = 1; } if (fila_micro(p + at + 4, (code & 0xffff) * 8 & 0x3fff, n)) { at += 4 + n; seg = at; meio = 1; continue; } }
            }
            if (cmd == 0x4a && !(code >> 31) && at + 4 == bytes) { if (at > seg) { if (meio) fila_resto(p + seg, at - seg); else fila_vif(p + seg, at - seg); } orfa = code; return; }
            if (cmd == 5 && (code & 3) == 2) vif_soma = 1;
            at += 4; irq = code >> 31; skip = code_need(code, cl, wl); if (cmd == 1) { cl = code & 255; wl = code >> 8 & 255; } else if (cmd == 7) hw_vif_mark(1, code & 0xffff); }
        if (!skip && irq) { irq = 0; if (meio) fila_resto(p + seg, at - seg); else fila_vif(p + seg, at - seg); seg = at; hw_vif_irq(c, 1); }
    }
    if (meio) fila_resto(p + seg, bytes - seg); else fila_vif(p + seg, bytes - seg);
}
#ifndef VU_COPIA_B
/* Modelos e cenario (blocos por REF) sao 90% do fluxo e nao mudam: depois de tres quadros iguais vao so pelo endereco, sem copia. Conferidos de novo a cada 64 usos; o que mudar uma vez
 * passa a ser sempre copiado. So blocos que comecam e terminam em ordem inteira, sem programa (0x4a), marca (0x07) nem interrupcao, que o jogo precisa ver na hora. */
enum { BLOCOS = 4096, RESUMOS = 1 << 20 }; static Bloco bl[BLOCOS]; static u8 resumos[RESUMOS] __attribute__((aligned(16))); static u32 n_resumos; u32 vif_refs, vif_copias; extern u32 fila_quadro;
void vif1_esquece(void) { if (fila_on) { fila_drain(); fila_confere(); } memset(bl, 0, sizeof bl); n_resumos = 0; }
static int inteiro(const u8 *p, u32 n, u32 *c1, u32 *w1) {
    u32 at = 0, l = cl, w = wl; while (at < n) { const u32 code = rd(p + at), cmd = code >> 24 & 0x7f; if (code >> 31 || cmd == 7 || cmd == 0x4a) return 0; at += 4 + code_need(code, l, w); if (cmd == 1) { l = code & 255; w = code >> 8 & 255; } }
    *c1 = l; *w1 = w; return at == n;
}
/* Resumo de um bloco: tudo menos ordens vazias, esperas, pacotes ao GS e dados de desenho (enderecos relativos a TOPS). De varias trocas de lado seguidas (MSCNT) ficam uma ou duas.
 * Com modo de soma (0x05) os dados relativos mexem nos registradores: ai nao ha resumo. */
static void resume(Bloco *b) {
    u32 at = 0, l = b->cl0, w = b->wl0, o = n_resumos, cnt = 0; u8 *const d = resumos;
    #define CODIGO(x) { const u32 z = LE32(x); memcpy(d + o, &z, 4); o += 4; }
    b->leve = 0; if (b->n + n_resumos + 64 > RESUMOS) return;
    while (at < b->n) {
        const u32 code = rd(b->p + at), cmd = code >> 24 & 0x7f, need = code_need(code, l, w); int fica = 1; at += 4;
        if (cmd == 0x05) return; if (cmd == 1) { l = code & 255; w = code >> 8 & 255; }
        if (!cmd || cmd == 0x06 || cmd == 0x10 || cmd == 0x11 || cmd == 0x13 || cmd == 0x50 || cmd == 0x51 || cmd >= 0x60 && code >> 15 & 1) fica = 0;
        if (cmd == 0x17) { cnt = cnt == 2 ? 1 : cnt + 1; at += need; continue; }   /* a paridade basta, mas nunca zero: MSCNT tambem poe em uso uma BASE nova */
        if (fica) { while (cnt) { CODIGO(0x17000000u) cnt--; } memcpy(d + o, b->p + at - 4, 4 + need); o += 4 + need; }
        at += need;
    }
    while (cnt) { CODIGO(0x17000000u) cnt--; }
    while (o & 15) CODIGO(0u)
    #undef CODIGO
    b->leve = d + n_resumos; b->nleve = o - n_resumos; n_resumos = o;
}
void vif1_bloco(Ctx *c, const u8 *p, u32 n) {
    u32 k = ((u32)((size_t)p >> 4) * 2654435761u ^ n * 40503u) >> 20, t, c1, w1; u64 h;
    if (skip || orfa || n < 128) goto copia;
    for (t = 0; t < 8; t++, k = k + 1 & BLOCOS - 1) if (!bl[k].p || bl[k].p == p && bl[k].n == n) break;
    if (t == 8 || bl[k].copia) goto copia;
    if (bl[k].p && bl[k].igual >= 3 && ++bl[k].uso < 64) { if (bl[k].cl0 != cl || bl[k].wl0 != wl) goto copia; cl = bl[k].cl1; wl = bl[k].wl1; fila_ref(&bl[k]); vif_refs++; return; }
    if (bl[k].p && bl[k].igual < 3 && bl[k].quadro == fila_quadro) goto copia;
    h = n; for (t = gs_hash(p, n, &h); t + 8 <= n; t += 8) { u64 v; memcpy(&v, p + t, 8); h = (h ^ v) * 0x9e3779b97f4a7c15ull; h ^= h >> 29; }
    if (!bl[k].p) { if (!inteiro(p, n, &c1, &w1)) { bl[k].copia = 1; bl[k].p = p; bl[k].n = n; goto copia; } bl[k].p = p; bl[k].n = n; bl[k].h = h; bl[k].cl0 = (u16)cl; bl[k].wl0 = (u16)wl; bl[k].cl1 = (u16)c1; bl[k].wl1 = (u16)w1; }
    else if (bl[k].h != h) { static u32 ditos; if (bl[k].igual >= 3 && ditos++ < 20) printf("VIF1: bloco fixo mudou em %x (%u bytes)\n", (u32)(p - c->ram), n); bl[k].copia = 1; } else if (bl[k].igual < 3 && ++bl[k].igual == 3) resume(&bl[k]);
    bl[k].uso = 0; bl[k].quadro = fila_quadro;
copia: vif_copias++; vif1_scan(c, p, n);
}
#endif
#undef cl
#undef wl
static void start(Ctx *c, int u, Vif *f, int cont, u32 pc) {
    if (u) { u32 top; vu1_idle();
        /* Peca rigida sem luz propria, com material novo, depois de um personagem ou na posicao do mundo (chao depois de um tronco iluminado), e cenario: depois dos personagens o jogo ainda desenha pedacos do mundo, que herdavam a luz do ultimo deles (placas brilhantes no chao).
           So os programas rigidos: nas cenas, os personagens (programas com ossos, como 11e8) contam com a luz que ja estava la. */
        if (!cont) {
            const int rigid = pc == 0x1a8 || pc == 0x670 || pc == 0x688;
            const u8 *const mtx = vu_mem + 0xc000 + 822 * 16;   /* objeto -> tela; o mundo usa sempre a mesma, a do primeiro desenho do quadro */
            if (!world_on && pc == 0x1a8) { world_on = 1; memcpy(world, mtx, 64); }
            if (own_light) light_skin = !rigid; else if (rigid && (new_mat || light_skin || world_on && !memcmp(world, mtx, 64))) { memset(vu_mem + 0xc000 + 862 * 16, 0, 9 * 16); light_skin = 0; }
            new_mat = own_light = 0;
        }
        top = f->tops; f->dbf ^= 1; f->tops = f->base + (f->dbf ? f->ofst : 0); if (vif_leve) return; if (cont) pc = vu1_pc(); n_start++;
        if (lazy < 0) lazy = getenv("PS2_VUATRASO") != 0;
        if (vu1_line && vu1_split || lazy) { job.cont = (u32)cont; job.pc = pc; job.top = top & 0x3ff; job.itop = f->itops & 0x3ff; job_c = c; if (vu1_line) __atomic_store_n(&job_sent, job_sent + 1, __ATOMIC_RELEASE); else waiting_run = 1; }
        else vu1_run(c, cont, pc, top & 0x3ff, f->itops & 0x3ff); }
    else vu0_run(c, pc);
}
/* Devolve quanto executou. pre: a primeira ordem veio antes, e os dados dela comecam em b. */
static u32 vif_parse(Ctx *c, int u, const u8 *b, u32 n, const u32 *pre) {
    Vif *f = &vif[u]; u32 at = 0; size_t line = 0;
    while (pre || at + 4 <= n) {
        if (!pre) {
            u32 z; memcpy(&z, b + at, 4); if (!z) { at += 4; continue; }   /* ordem vazia: umas 6 mil por quadro */
            if ((size_t)(b + at) >> 7 != line) { line = (size_t)(b + at) >> 7; if (at + 640 < n) { line_ahead(b + at + 512); line_ahead(b + at + 384); } }   /* a fila ja saiu do cache quando chega a vez dela */
        }
        u32 code = pre ? *pre : rd(b + at), cmd = code >> 24 & 0x7f, imm = code & 0xffff, need = 0, i; const u8 *p; if (pre) at -= 4; pre = 0; p = b + (at + 4);
        need = code_need(code, f->cl, f->wl);
        if (at + 4 + need > n) break;             /* continua na proxima transferencia */
        switch (cmd) {
        case 0x07: if (!fila_on || !u) hw_vif_mark(u, imm); break;
        case 0x10: case 0x11: case 0x13: if (u) vu1_idle(); break;
        case 0x00: case 0x06: break;
        case 0x01: f->cl = imm & 255; f->wl = imm >> 8; break;
        case 0x02: f->ofst = imm & 0x3ff; f->dbf = 0; f->tops = f->base; break;
        case 0x03: f->base = imm & 0x3ff; break;
        case 0x04: f->itops = imm & 0x3ff; break;
        case 0x05: f->mode = imm & 3; break;
        case 0x14: case 0x15: start(c, u, f, 0, imm * 8); break;
        case 0x17: start(c, u, f, 1, 0); break;
        case 0x20: f->mask = rd(p); break;
        case 0x30: for (i = 0; i < 4; i++) f->row[i] = rd(p + i * 4); break;
        case 0x31: for (i = 0; i < 4; i++) f->col[i] = rd(p + i * 4); break;
        case 0x4a: if (u) vu1_idle(); vu_load_code(u, (imm * 8) & (u ? 0x3fff : 0xfff), p, need); hw_stats.micro += need; break;
        case 0x50: case 0x51: if (u) vu1_idle(); if (!u || !vif_leve) gs_packet(1, p, need / 16); break;
        default:
            if (cmd >= 0x60) {
                if (u && vif_leve && code >> 15 & 1 && f->mode != 2) break;   /* dados de desenho */
                if (u) { if (code >> 15 & 1 && f->ofst) n_side++; else { n_wait++; vu1_idle(); } }
                /* Preparo do quadro (constantes em 871): o cenario nao recebe luz do jogo, so os objetos moveis. Sem isto ele herda em 862-870 a luz do ultimo
                   personagem ou o rascunho das sombras (alfa -1: arbustos somem). Deducao pela imagem: zero e o valor neutro.
                   So ate a primeira luz do quadro (862): depois dela ha novos preparos, e zerar ali deixava o Maximo preto. */
                if (u && code == 0x6c09035e) own_light = 1; else if (u && code == 0x6c040367) new_mat = 1;
                if (u && code == 0x6c09035e) unlit = 0; else if (u && unlit && code == 0x6c040367) memset(vu_mem + 0xc000 + 862 * 16, 0, 9 * 16);
                unpack(u, f, code, p);
            }
            else { ev(c, "VIF%u: codigo desconhecido %08x", u, code, 0, 0); }
        }
        at += 4 + need;
        if (code >> 31 && (!fila_on || !u)) hw_vif_irq(c, u);            /* bit I: a rotina do jogo costuma mandar o proximo lote de texturas */
    }
    return at;
}
void vif_run(Ctx *c, int u) { Vif *f = &vif[u]; const u32 at = vif_parse(c, u, f->b, f->n, 0); if (at) memmove(f->b, f->b + at, f->n - at); f->n -= at; }
/* Dados alinhados em 16, com folga depois do fim: sem sobra da vez anterior, executa no lugar, sem copiar. */
void vif_direct(Ctx *c, int u, const u8 *p, u32 n) {
    Vif *f = &vif[u]; u32 code, at; const u32 *pre = 0;
    if (f->n == 4 && code_need(code = rd(f->b), f->cl, f->wl) <= n) { pre = &code; f->n = 0; }
    if (f->n) { vif_feed(u, p, n); vif_run(c, u); return; }
    at = vif_parse(c, u, p, n, pre); if (at < n) vif_feed(u, p + at, n - at);
}

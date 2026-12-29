/* Hardware do EE visto pelo jogo: registradores, DMA, interrupcoes e vblank. Transferencias terminam na hora. */
#include <stdio.h>
#include "sistema.h"
#include "gfx.h"
#include "fila.h"

static u32 reg[0x10000 / 16];                        /* 0x10000000 a 0x1000ffff, um registrador a cada 16 bytes */
static u64 gs_reg[0x2000 / 16];                      /* 0x12000000: registradores privilegiados do GS */
static u32 intc_stat, dmac_stat; static int in_irq;
static struct { u32 fn, arg; } intc_h[16][4], dmac_h[16][4];
HwStats hw_stats; Prof prof; int hw_late;

#define REG(a) reg[((a) & 0xffff) >> 4]
enum { VBLANK_START = 2, VBLANK_END = 3 };

static u32 add(void *table, u32 n, u32 fn, u32 arg) {
    struct { u32 fn, arg; } (*t)[4] = table; int i;
    for (i = 0; i < 4; i++) if (!t[n & 15][i].fn) { t[n & 15][i].fn = fn; t[n & 15][i].arg = arg; return (u32)i + 1; }
    return ~0u;
}
u32 hw_add_intc(u32 n, u32 fn, u32 arg) { return add(intc_h, n, fn, arg); }
u32 hw_add_dmac(u32 n, u32 fn, u32 arg) { return add(dmac_h, n, fn, arg); }
void hw_remove_intc(u32 n, u32 id) { if (id - 1 < 4) intc_h[n & 15][id - 1].fn = 0; }
void hw_remove_dmac(u32 n, u32 id) { if (id - 1 < 4) dmac_h[n & 15][id - 1].fn = 0; }

static void raise_intc(Ctx *c, u32 n) {
    int i; intc_stat |= 1u << n;
    for (i = 0; i < 4; i++) if (intc_h[n][i].fn) { in_irq++; call_game(c, intc_h[n][i].fn, n, intc_h[n][i].arg, 0); in_irq--; }
}
static void raise_dmac(Ctx *c, u32 n) {
    int i; dmac_stat |= 1u << n;
    for (i = 0; i < 4; i++) if (dmac_h[n][i].fn && n != 5) { in_irq++; call_game(c, dmac_h[n][i].fn, n, dmac_h[n][i].arg, 0); in_irq--; }
}
u64 gs_priv(u32 off) { return gs_reg[(off & 0x1fff) >> 4]; }
void (*on_vblank)(Ctx *c);
/* 294,912 MHz a 50 quadros por segundo; dentro do quadro avanca um pouco a cada leitura. */
static u32 count_reads, count_base, cycles_per_field = 5898240;   /* 50 Hz; hw_set_rate troca para 60 */
void hw_set_rate(int hz) { cycles_per_field = 294912000u / (u32)hz; }
u32 ps2_count(Ctx *c) { (void)c; if (count_reads < 5000) count_reads++; return count_base + count_reads * 1000u; }
static u32 pcr_base, pcr1;
u32 ps2_pcr_read(Ctx *c, int n) { return n ? pcr1 : (ps2_count(c) - pcr_base) & 0x7fffffffu; }
void ps2_pcr_write(Ctx *c, int n, u32 v) { if (n) pcr1 = v; else pcr_base = ps2_count(c) - v; }
/* Quadros que passaram no relogio enquanto o jogo preparava um so: ele ve todos, e anda o tempo certo mesmo abaixo de 60 por segundo. */
int hw_missed, hw_film;                              /* hw_film: filme na tela, sempre a 60 */
static void vblank_once(Ctx *c);
void hw_vblank(Ctx *c) { if (in_irq) return; hw_vif1_go(c); vblank_once(c); while (hw_missed > 0) { hw_missed--; hw_late = 1; vblank_once(c); hw_late = 0; } }
static void vblank_once(Ctx *c) {
    hw_stats.vblanks++; count_reads = 0; count_base += cycles_per_field; iop_vblank(c); if (on_vblank) on_vblank(c); if (!pads_late) iop_pads(c);   /* depois de on_vblank, que espera a hora do quadro e le o controle */
    gs_reg[0x1000 >> 4] ^= 1u << 13;                 /* CSR.FIELD alterna a cada campo */
    gs_reg[0x1000 >> 4] |= 8;                        /* CSR.VSINT */
    raise_intc(c, VBLANK_START); raise_intc(c, VBLANK_END);
}

static int por_ref;                                 /* o tag da lista aponta para dados de fora dela (REF) */
static void sink(Ctx *c, int ch, u32 a, u32 qwc) {
    if (ch == 2) { hw_stats.gif_qw += qwc; gs_packet(2, ptr(c, a), qwc); }
    else if (ch <= 1) { if (ch) hw_stats.vif1_qw += qwc; if (ch && fila_on) { if (por_ref) vif1_bloco(c, ptr(c, a), qwc * 16); else vif1_scan(c, ptr(c, a), qwc * 16); } else vif_feed(ch, ptr(c, a), qwc * 16); }
}
static u32 dma_addr(u32 a) { return a & 0x80000000u ? 0x70000000u | (a & 0x3fff) : a & 0x1fffffff; }
/* O envio do quadro (feito em 0x1859d0) interrompe o jogo para pedir texturas, e a rotina usa a lista "atual", que o jogo so troca logo depois da partida.
 * No PS2 a interrupcao demora o bastante; aqui o envio espera hw_vif1_go. Cedo demais, os lotes seguintes saiam da lista do outro quadro (texturas piscando). */
static int vif1_held, vif1_going;
static void dma_start(Ctx *c, u32 base, int ch);
void hw_vif1_go(Ctx *c) { if (vif1_held) { vif1_held = 0; vif1_going = 1; dma_start(c, 0x10009000, 1); vif1_going = 0; } }
static void dma_start(Ctx *c, u32 base, int ch) {
    if (vif1_held) hw_vif1_go(c);
    if (ch == 1 && !in_irq && !vif1_going && (u32)c->r[31].lo == 0x185a58) { vif1_held = 1; return; }
    u32 chcr = REG(base), madr = REG(base + 0x10), qwc = REG(base + 0x20) & 0xffff, sadr = 0x70000000u | (REG(base + 0x80) & 0x3fff), i;
    u32 mode = chcr >> 2 & 3, tags = 0;
    hw_stats.dma[ch]++; por_ref = 0;
    if (ch == 8 || (ch == 9 && mode != 1)) {         /* scratchpad <-> RAM */
        for (i = 0; i < qwc; i++) { u32 m = dma_addr(madr) + i * 16, s = 0x70000000u | ((sadr + i * 16) & 0x3fff); if (ch == 8) st128(c, m, ld128(c, s)); else st128(c, s, ld128(c, m)); }
    } else if (mode == 1) {
        u32 tadr = REG(base + 0x30), stack[2] = { 0, 0 }, spos = sadr; int sp = 0, end = 0;
        if (qwc) sink(c, ch, dma_addr(madr), qwc);
        while (!end) {
            u32 t = dma_addr(tadr), w0 = ld32(c, t), w1 = ld32(c, t + 4), n = w0 & 0xffff, data = tadr + 16;
            if (++tags > 100000) { ev(c, "DMA canal %u: lista sem fim em %x", ch, tadr, 0, 0); break; }
            por_ref = 0;
            switch (w0 >> 28 & 7) {
            case 0: data = w1; end = 1; tadr += 16; break;
            case 1: tadr = data + n * 16; break;
            case 2: tadr = w1; break;
            case 3: case 4: data = w1; tadr += 16; por_ref = ch == 1 && data < 0x70000000u; break;
            case 5: if (sp < 2) stack[sp++] = data + n * 16; tadr = w1; break;
            case 6: if (sp) tadr = stack[--sp]; else end = 1; break;
            case 7: end = 1; break;
            }
            if (ch == 9) for (i = 0; i < n; i++, spos += 16) st128(c, 0x70000000u | (spos & 0x3fff), ld128(c, dma_addr(data) + i * 16));
            else { if (ch <= 1 && (chcr & 0x40)) { if (ch && fila_on) vif1_scan(c, ptr(c, t + 8), 8); else vif_feed(ch, ptr(c, t + 8), 8); } sink(c, ch, dma_addr(data), n); por_ref = 0; }
            if ((w0 >> 31) && (chcr & 0x80)) end = 1;   /* IRQ do tag com TIE ligado */
        }
        REG(base + 0x30) = tadr;
    } else if (qwc) sink(c, ch, dma_addr(madr), qwc);
    if (ch == 1 && fila_on) fila_solta();
    if (!ch || ch == 1 && !fila_on) vif_run(c, ch);
    if (ch != 8 && ch != 9 && hw_stats.dma[ch] <= 3) ev(c, "DMA canal %u modo %u tags=%u qwc=%u", ch, mode, tags, qwc);
    REG(base) = chcr & ~0x100u; REG(base + 0x20) = 0;
    raise_dmac(c, ch);
}
static int dma_channel(u32 a) {
    switch (a & 0xff00) { case 0x8000: return 0; case 0x9000: return 1; case 0xa000: return 2; case 0xb000: return 3; case 0xb400: return 4;
        case 0xd000: return 8; case 0xd400: return 9; }
    return -1;
}

static u32 vif_stat[2], vif_mark[2];
void hw_vif_mark(int u, u32 v) { vif_mark[u] = v; vif_stat[u] |= 0x40; }
void hw_vif_irq(Ctx *c, int u) { vif_stat[u] |= 0x800; raise_intc(c, 4 + (u32)u); vif_stat[u] &= ~0x800u; }
u64 mmio_read(Ctx *c, u32 a, int n) {
    static u32 last, spins;
    a &= 0x1fffffff;
    if ((a >> 16) == 0x1100) { u64 v = 0; int i; if (a & 0x8000) fila_drain(); for (i = n - 1; i >= 0; i--) v = v << 8 | vu_mem[(a & 0xffff) + i]; return v; }
    if (a == last) { if (++spins > 3000000) ev(c, "esperando hardware em %x", a, spins = 0, 0, 0); } else { last = a; spins = 0; }
    if ((a >> 16) == 0x1200) {
        if ((a & 0x1ff0) == 0x1000) return (gs_reg[0x100] | 2 | 0x551b0000ull | 1u << 14) >> (a & 4) * 8;   /* FINISH, FIFO vazia */
        return gs_reg[(a & 0x1fff) >> 4] >> (a & 4) * 8;
    }
    if ((a >> 16) != 0x1000) return 0;
    if (vif1_held && ((a & 0xff00) == 0x9000 || a >> 8 == 0x10003c || a == 0x1000e010)) hw_vif1_go(c);
    switch (a) {
    case 0x1000f130: return 0;                       /* porta serial livre */
    case 0x1000f000: if (spins && spins % 16 == 0) hw_vblank(c); return intc_stat;
    case 0x1000e010: return dmac_stat | REG(a);
    case 0x1000f520: return 0x1201;
    case 0x10000000: case 0x10000800: case 0x10001000: case 0x10001800: REG(a) += 64; return REG(a) & 0xffff;
    case 0x10002010: return 0;                       /* IPU parada */
    case 0x10003800: return vif_stat[0]; case 0x10003c00: return vif_stat[1];   /* parada, FIFO vazia */
    case 0x10003830: return vif_mark[0]; case 0x10003c30: return vif_mark[1];
    case 0x10003020: return 0;                       /* GIF parada */
    }
    return a & 15 ? 0 : REG(a);
}
void mmio_write(Ctx *c, u32 a, u64 v, int n) {
    int ch;
    a &= 0x1fffffff;
    if ((a >> 16) == 0x1100) { int i; if (a & 0x8000) fila_drain(); if (a & 0x8000) { vu_antes_de_escrever(); vu_antes_de_escrever_b(); vu_antes_de_escrever_c(); } for (i = 0; i < n; i++) { vu_mem[(a & 0xffff) + i] = (u8)(v >> i * 8); if (a & 0x8000) vu_mem_b[(a & 0xffff) + i] = vu_mem_c[(a & 0xffff) + i] = (u8)(v >> i * 8); } if (!(a & 0x4000)) { vu_code_changed(a >> 15 & 1, a & 0x3ff8, 8); if (a & 0x8000) { vu_code_changed_b(1, a & 0x3ff8, 8); vu_code_changed_c(1, a & 0x3ff8, 8); printf("VU1: codigo escrito pelo processador em %x\n", a); } } return; }
    if ((a >> 16) == 0x1200) {
        if ((a & 0x1ff0) == 0x1000) gs_reg[0x100] &= ~(v & 0x1f); else if (!(a & 15)) { if ((a & 0x1fff) == 0x90 && gs_reg[9] != v) { prof.flips++; if (fila_on) fila_flip(); else { vif1_new_frame(); gfx_flip(); } } gs_reg[(a & 0x1fff) >> 4] = v; }
        return;
    }
    if ((a >> 16) != 0x1000) return;
    if (a == 0x1000f180) { putchar((int)(v & 0x7f)); return; }
    if (a == 0x1000f000) { intc_stat &= ~(u32)v; return; }
    if (a == 0x1000e010) { dmac_stat &= ~((u32)v & 0xffff); REG(a) ^= (u32)v & 0xffff0000u; return; }
    if (a >= 0x10004000 && a < 0x10007000) {         /* filas de VIF0, VIF1 e GIF, escritas de 128 bits em duas metades */
        static u8 q[3][16]; int u = (int)(a >> 12 & 3), i;
        for (i = 0; i < n; i++) q[u][(a & 15) + i] = (u8)(v >> i * 8);
        if ((a & 15) + (u32)n == 16) { hw_stats.fifo++; if (u == 1 && fila_on) vif1_scan(c, q[u], 16); else if (u < 2) { vif_feed(u, q[u], 16); vif_run(c, u); } else gs_packet(2, q[2], 1); }
        return;
    }
    if (a >= 0x10007000 && a < 0x10008000) return;
    if (a & 15) return;
    if (a == 0x10003810 || a == 0x10003c10) { if (v & 8) vif_stat[a >> 10 & 1] &= ~0xf00u; return; }   /* FBRST.STC */
    if (a == 0x10003830 || a == 0x10003c30) { vif_mark[a >> 10 & 1] = (u32)v; vif_stat[a >> 10 & 1] &= ~0x40u; return; }
    REG(a) = (u32)v; ch = dma_channel(a);
    if (ch >= 0 && !(a & 0xff) && (v & 0x100)) { const u64 t0 = ticks(), v = prof.vu0, w = prof.wait; dma_start(c, a & ~0xffu, ch); if (!in_irq) prof.dma += ticks() - t0 - (prof.vu0 - v) - (prof.wait - w); }
}

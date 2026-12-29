#include <math.h>
/* Runtime de diagnostico: carrega o jogo, roda a partir da entrada e registra o que ele pede. */
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include "tabela.h"
#include "boot.h"
#include "sistema.h"
#include "hd.h"
#include "fila.h"
#include "som.h"
#include "gfx.h"
int gfx_pc_image(u32 *rgb, int *w, int *h); extern int gfx_pc_draw, gfx_pc_near;

static jmp_buf boot_end; static char *boot_result; static int boot_result_size;

#define SYSTAB 0x80012000u
static int nlog, limit = 400; static u32 max_vblanks = 120; static u32 spins_sys, heap_end; static s32 sema[256]; static u8 sema_used[256];
static void stop(Ctx *c, const char *why, u32 a) {
    fila_drain();
    { u32 i, n = 0; printf("PILHA:"); for (i = W(29) & 0x1fffffc; i < 0x1fffff0 && n < 24; i += 4) { u32 v = ld32(c, i);
        if (v > 0x100008 && v < 0x2b4580 && !(v & 3) && (ld32(c, v - 8) >> 26 == 3 || (ld32(c, v - 8) & 0xfc00003fu) == 9)) { printf(" %x", v); n++; } } printf("\n"); }
    printf("GRAFICOS: %u vblanks, %u pacotes GIF, %u primitivas, %u vertices, %u imagens (%u bytes), VIF1 %u qw, VU0 %u e VU1 %u execucoes, microcodigo %u bytes, %u instr. desconhecidas\n",
        hw_stats.vblanks, gs_stats.tags, gs_stats.prims, gs_stats.vertices, gs_stats.images, gs_stats.image_bytes, hw_stats.vif1_qw, hw_stats.vu0, hw_stats.vu1, hw_stats.micro, vu_unknown);
    vu_report(); vif_report();
    if (gs_mode) printf("LOTES: %u reusos, %u texturas criadas, %u vivas, %u envios, %u gravados, %u casos fora do previsto\n", gfx_stats.hits, gfx_stats.misses, gfx_stats.live, gfx_stats.uploads, gfx_stats.applied, gfx_stats.odd);
    printf("PARADA: %s em 0x%08x | ra=%08x sp=%08x v1=%d\n", why, a, W(31), W(29), (int)W(3)); fflush(stdout);
    snprintf(boot_result, boot_result_size, "%s em 0x%08x", why, a); longjmp(boot_end, 1);
}
void ps2_trap(Ctx *c, u32 pc, u32 w, const char *why) { if (getenv("PS2_PILHA")) __builtin_trap(); printf("TRAP palavra %08x\n", w); stop(c, why, pc); }
/* Acessos fora da memoria comum: hardware (0x1xxxxxxx), scratchpad (0x7xxxxxxx) e espelhos sem cache. */
__attribute__((noinline)) u64 slow_ld(Ctx *c, u32 a, int n) { const u8 *p; if (is_mmio(a)) return mmio_read(c, a, n); p = ptr(c, a); if (n == 4) return LE32(((const Mem1 *)p)->w); if (n == 8) return LE64(((const Mem1 *)p)->d); if (n == 2) return LE16(((const Mem1 *)p)->h); return *p; }
__attribute__((noinline)) void slow_st(Ctx *c, u32 a, u64 v, int n) { u8 *p; if (is_mmio(a)) { mmio_write(c, a, v, n); return; } p = ptr(c, a); if (n == 4) ((Mem1 *)p)->w = LE32((u32)v); else if (n == 8) ((Mem1 *)p)->d = LE64(v); else if (n == 2) ((Mem1 *)p)->h = LE16((u16)v); else *p = (u8)v; }
__attribute__((noinline)) Q slow_ldq(Ctx *c, u32 a) { Q q; if (is_mmio(a)) { q.lo = mmio_read(c, a, 8); q.hi = mmio_read(c, a + 8, 8); return q; } q.v = v_swapd(((Mem *)ptr(c, a))->q); return q; }
__attribute__((noinline)) void slow_stq(Ctx *c, u32 a, Q q) { if (is_mmio(a)) { mmio_write(c, a, q.lo, 8); mmio_write(c, a + 8, q.hi, 8); return; } ((Mem *)ptr(c, a))->q = v_swapd(q.v); }
__attribute__((noinline)) V4 slow_ldv(Ctx *c, u32 a) { if (is_mmio(a)) return vget_q(slow_ldq(c, a)); return v_swapw(((Mem *)ptr(c, a))->q); }
__attribute__((noinline)) V4 slow_ldq4(Ctx *c, u32 a) { if (is_mmio(a)) return slow_ldq(c, a).v; return v_swapd(((Mem *)ptr(c, a))->q); }
__attribute__((noinline)) void slow_stq4(Ctx *c, u32 a, V4 v) { Q q; if (!is_mmio(a)) { ((Mem *)ptr(c, a))->q = v_swapd(v); return; } q.v = v; slow_stq(c, a, q); }
/* Um float do scratchpad para as quatro posicoes, e de volta (o & 3 nunca acontece: LWC1 e SWC1 sao alinhados). */
__attribute__((noinline)) V4 slow_ldw4(Ctx *c, u32 a) { if (is_mmio(a)) return v_seti((u32)mmio_read(c, a, 4)); if (a & 3) return v_seti((u32)slow_ld(c, a, 4));
#ifdef __ALTIVEC__
    { static const u8 o[16] __attribute__((aligned(16))) = { 3, 2, 1, 0, 3, 2, 1, 0, 3, 2, 1, 0, 3, 2, 1, 0 }; const u8 *p = ptr(c, a); const __vector unsigned char m = vec_ld(0, p); return (V4)vec_perm(m, m, vec_perm(vec_lvsl(0, p), vec_lvsl(0, p), *(const __vector unsigned char *)o)); }
#else
    return _mm_castsi128_ps(_mm_set1_epi32((int)((Mem1 *)ptr(c, a))->w));
#endif
}
__attribute__((noinline)) void slow_stw4(Ctx *c, u32 a, V4 v) {
    if (is_mmio(a)) { mmio_write(c, a, v_lanei(v, 0), 4); return; }
#ifdef __ALTIVEC__
    { u32 *p = (u32 *)ptr(c, a); const V4 s = v_swapw(v); __asm__("stvewx %1,%y0" : "=Z"(*p) : "v"(s)); }
#else
    ((Mem1 *)ptr(c, a))->w = v_lanei(v, 0);
#endif
}
__attribute__((noinline)) void slow_stv(Ctx *c, u32 a, V4 v) { Q q; if (!is_mmio(a)) { ((Mem *)ptr(c, a))->q = v_swapw(v); return; } q.v = v_pairs(v); slow_stq(c, a, q); }
void ps2_vcallms(Ctx *c, u32 pc, u32 a) { (void)pc; vu0_run(c, a); }

static const Module *overlay(Ctx *c) {
    static u32 id = ~0u; static const Module *m; u32 n = ld32(c, 0x515b04); char s[16]; int i;
    if (ld32(c, 0x515b00) != 0x336f574du) return 0;
    if (n != id) { id = n; m = 0; sprintf(s, "ovl%u", n); for (i = 0; i < n_modules; i++) if (!strcmp(modules[i].name, s)) m = &modules[i]; }
    return m;
}
static Fn find_fn(Ctx *c, u32 a) {
    const Module *m = a >= 0x515b00 ? overlay(c) : 0; int lo, hi;
    if (!m) { static const Module *game; int i; if (!game) for (i = 0; i < n_modules; i++) if (!strcmp(modules[i].name, "main")) game = &modules[i]; m = game; if (a >= m->base + m->size) stop(c, "chamada fora do codigo", a); }
    lo = 0; hi = m->n - 1;
    while (lo <= hi) { int k = (lo + hi) / 2; if (m->tab[k].addr == a) return m->tab[k].fn; if (m->tab[k].addr < a) lo = k + 1; else hi = k - 1; }
    if (getenv("PS2_PILHA")) __builtin_trap(); stop(c, "funcao nao descoberta", a); return 0;
}
/* Achados recentes: a busca na tabela inteira custava uma dezena de desvios errados por chamada. So o codigo fixo; o das fases troca de lugar. */
__attribute__((hot)) u64 dispatch_r(Ctx *c, u32 a, FN_ARGS) {
    static struct { u32 a; Fn fn; } had[1024]; const u32 k = (a >> 2 ^ a >> 11) & 1023; Fn fn;
    fn = had[k].fn; if (UNLIKELY(had[k].a != a)) { fn = find_fn(c, a); if (a < 0x515b00) { had[k].fn = fn; had[k].a = a; } }
    return fn(c, g29, g4, g5, g6, g7, g8, f12, f13, f14);
}
void dispatch(Ctx *c, u32 a) { dispatch_r(c, a, c->r[29].lo, c->r[4].lo, c->r[5].lo, c->r[6].lo, c->r[7].lo, c->r[8].lo, c->f[12], c->f[13], c->f[14]); }
void call_game(Ctx *c, u32 fn, u32 a0, u32 a1, u32 a2) {
    Q save[32]; Q hi = c->hi, lo = c->lo; V4 f[32], facc = c->facc; u32 sa = c->sa; int fcc = c->fcc;
    memcpy(save, c->r, sizeof save); memcpy(f, c->f, sizeof f);
    R(4) = SX32(a0); R(5) = SX32(a1); R(6) = SX32(a2); R(29) -= 256;
    dispatch(c, fn);
    memcpy(c->r, save, sizeof save); memcpy(c->f, f, sizeof f); c->hi = hi; c->lo = lo; c->sa = sa; c->facc = facc; c->fcc = fcc;
}
void ev(Ctx *c, const char *fmt, u32 a, u32 b, u32 d, u32 e) {
#ifdef __XSDK__
    if (!strncmp(fmt, "DISCO", 5)) return;
#endif
    printf(fmt, a, b, d, e); putchar('\n'); if (++nlog >= limit) stop(c, "limite de log", 0);
}
/* Canal de depuracao da Sony (Deci2): e por ele que os printf do jogo saem. */
static u32 d2_handler, d2_opt;
static u32 deci2(Ctx *c, int op, u32 p) {
    u32 i, a, n;
    switch (op) {
    case 1: d2_opt = ld32(c, p + 4); d2_handler = ld32(c, p + 8); return 1;
    case 3: if (d2_handler) { call_game(c, d2_handler, 3, 0, d2_opt); call_game(c, d2_handler, 4, 0, d2_opt); } return 1;
    case 4: return 1;
    case -6: a = ld32(c, p + 4); n = ld32(c, p + 8) & 0xffff; printf("JOGO: ");
        for (i = 12; i < n; i++) { int ch = ld8(c, a + i); putchar(ch >= 32 && ch < 127 ? ch : '.'); } printf("\n"); return n;
    default: return 1;
    }
}
void ps2_syscall(Ctx *c, u32 pc) {
    int n = (int)W(3); u32 a0 = W(4), a1 = W(5), a2 = W(6), r = 0;
    int quiet = 0; static u32 flushes;
    /* O jogo espera o quadro chamando FlushCache em laco: depois de alguns seguidos, passa um vblank. */
    if (n == 100) { if (++flushes >= 32) { flushes = 0; hw_vblank(c); } } else flushes = 0;
    switch (n < 0 ? -n : n) { case 47: case 64: case 65: case 66: case 67: case 68: case 100: case 118: case 119: case 120: case 121: case 122: case 124: case 48: case 69: case 70: case 86: case 104: quiet = 1; }
    if (!quiet) printf("SYSCALL %d pc=%08x (%x, %x, %x)\n", n, pc, a0, a1, a2);
    if (!quiet && ++nlog >= limit) stop(c, "limite de log", pc);
    if (quiet && ++spins_sys > 2000000) stop(c, "laco de syscalls", pc);
    n = n < 0 ? -n : n;
    /* tabela de syscalls do kernel, que a libkernel procura na memoria e altera */
    if (n < 256 && n != 116 && ld32(c, SYSTAB + n * 4) >= 0x80000000u) { /* TODO: remendo da libkernel, ainda sem emulacao */ R(2) = 0; return; }
    if (n < 256 && n != 116 && ld32(c, SYSTAB + n * 4)) { dispatch(c, ld32(c, SYSTAB + n * 4)); return; }
    switch (n) {
    case 2: hw_set_rate(a1 == 3 ? 50 : 60); printf("VIDEO modo %u (%s)\n", a1, a1 == 3 ? "PAL 50 Hz" : "60 Hz");
        mmio_write(c, 0x12000020, (a0 & 1) | (a2 & 1) << 1, 8); break;   /* SetGsCrt */
    case 116: st32(c, SYSTAB + (a0 & 255) * 4, a1); break;
    case 60: r = (a1 == ~0u ? 0x2000000u : a1 + a2) - 0x2a0; heap_end = a1 == ~0u ? 0x2000000u - a2 : a1; break;
    case 61: r = heap_end = a1 == ~0u ? heap_end : a0 + a1; break;
    case 62: r = heap_end; break;
    case 64: { u32 i; r = ~0u; for (i = 1; i < 256; i++) if (!sema_used[i]) { sema_used[i] = 1; sema[i] = (s32)ld32(c, a0 + 8); r = i; break; }
        if (r == ~0u) ev(c, "semaforos esgotados", 0, 0, 0, 0); break; }
    case 65: sema_used[a0 & 255] = 0; r = a0; break;
    case 66: case 67: sema[a0 & 255]++; r = a0; break;
    case 68: { int tries = 0; while (sema[a0 & 255] <= 0 && tries++ < 8) hw_vblank(c);
        if (sema[a0 & 255] <= 0) { ev(c, "semaforo %u nunca liberado (ra=%x)", a0, W(31), 0, 0); } else sema[a0 & 255]--; r = a0; break; }
    case 69: case 70: if (sema[a0 & 255] > 0) { sema[a0 & 255]--; r = a0; } else r = ~0u; break;
    case 16: r = hw_add_intc(a0, a1, W(7)); break;
    case 17: hw_remove_intc(a0, a1); break;
    case 19: hw_remove_dmac(a0, a1); break;
    case 47: r = 1; break;
    case 18: iop_set_handler(a0, a1); r = hw_add_dmac(a0, a1, W(7)); break;
    case 118: r = (u32)-1; break;                    /* sceSifDmaStat: transferencia concluida */
    case 119: r = iop_set_dma(c, a0, a1); break;
    case 121: iop_set_reg(a0, a1); break;
    case 122: r = iop_get_reg(a0); break;
    case 124: r = deci2(c, (s32)a0, a1); break;
    case 127: r = 0x2000000; break;
    }
    R(2) = SX32(r);
}
#ifdef TRACO
/* Comparar duas versoes do codigo gerado: funcao chamada e topo da pilha. */
u32 trace_h; static u8 once_[0x600000 / 32];
void trace_fn(Ctx *c, u32 a) { if (getenv("TRACO_UNICO")) { static FILE *g; if (hw_stats.vblanks < 2150) return; if (a < 0x600000 && !(once_[a >> 5] >> (a >> 2 & 7) & 1)) { once_[a >> 5] |= 1 << (a >> 2 & 7); if (!g) g = fopen("unico.txt", "w"); fprintf(g, "%x\n", a); fflush(g); } return; } const u32 h_ = trace_h; trace_h = 0; static FILE *f; static u32 b[4096], n; static u32 from, lim; if (!f) { f = fopen("traco.bin", "wb"); from = (u32)atoi(getenv("TRACO_DE")); lim = 0; } if (hw_stats.vblanks < from || lim > 60000000) return; b[n++] = a; b[n++] = h_; if (n == 64) { fwrite(b, 4, n, f); fflush(f); n = 0; lim += 64; } }
#endif
/* A cada quadro: salva a tela nos quadros pedidos (PS2_FOTOS=10,50) e para no limite. */
/* O jogo foi feito para 60 quadros por segundo: muita coisa anda um tanto por quadro. A 30, a camera (0x178b30) e a logica inteira (0x14a8a0: personagens, tempos, fisica)
 * dao duas voltas por quadro, cada uma com metade do tempo do quadro (0x313958). Na segunda, os botoes ja nao sao "recem-apertados" (0x30fc0c: agora, antes, apertou, soltou). */
enum { FRAME_DT = 0x313958, PAD_EDGES = 0x30fc0c }; int one_pass;   /* diagnostico: 1 desliga */
static u32 cam_dt, logic_dt, logic_edges; static int cam_in, logic_in;
static int passes(Ctx *c) { const float t = u2f(ld32(c, FRAME_DT)); return !one_pass && t > 1.5f && t < 4.5f ? 2 : 1; }
void cam_begin(Ctx *c, u32 cam) {
    if (cam_in || cam_dt || passes(c) < 2) return;
    cam_dt = ld32(c, FRAME_DT); cam_in = 1; st32(c, FRAME_DT, f2u(u2f(cam_dt) * 0.5f)); call_game(c, 0x178b30, cam, 0, 0); cam_in = 0;
}
void cam_end(Ctx *c) { if (cam_dt) { st32(c, FRAME_DT, cam_dt); cam_dt = 0; } }
void logic_begin(Ctx *c, u32 ctx) {
    if (logic_in || logic_dt || passes(c) < 2) return;
    prof.dobro++; logic_dt = ld32(c, FRAME_DT); logic_in = 1; st32(c, FRAME_DT, f2u(u2f(logic_dt) * 0.5f)); call_game(c, 0x14a8a0, ctx, 0, 0); logic_in = 0;
    logic_edges = ld32(c, PAD_EDGES + 4); st32(c, PAD_EDGES + 4, 0);
}
void logic_end(Ctx *c) { if (logic_dt) { st32(c, FRAME_DT, logic_dt); st32(c, PAD_EDGES + 4, logic_edges); logic_dt = 0; } }
/* Com quadro perdido a passada vale mais de 1/60: o que o jogo soma (pulo, arrancada, escudo) segue o tempo da passada. */
static float air_n = 1;
void air_step(Ctx *c) { const float t = u2f(ld32(c, FRAME_DT)); air_n = t > 1 && t < 4.5f ? t : 1; }
u32 air_push(u32 bits) { return f2u(u2f(bits) * air_n); }
u32 air_pow(u32 bits) { return air_n == 1 ? bits : f2u(powf(u2f(bits), air_n)); }
u32 run_step(u32 now, u32 next, u32 top) { const float v = u2f(now), w = v + (u2f(next) - v) * air_n; return w <= u2f(top) ? f2u(w) : next; }   /* perto do limite, como no original */
/* 0x18efa0 procura em qual trecho da animacao esta o tempo t, um quadro-chave (16 bytes, o tempo primeiro) por vez desde o comeco. Diz quantos da para pular; o ultimo passo fica
 * com o jogo, que decide como sempre. Compara os bits: valem como numero quando nenhum e negativo; negativo ou infinito para antes. Busca binaria nao serve: ha animacoes com
 * tempos fora de ordem (FOREST5 e DEADSEA1, 185 casos em 11 milhoes de buscas). */
u32 key_skip(Ctx *c, u32 key, u32 i, u32 last, u32 t) {
    const u32 a = key & 0x1ffffff; const u8 *p = c->ram + a; u32 k = 0, n; if (i + 1 >= last || last > 0xffff || t >= 0x7f800000u || !PLAIN(key) || a + (last - i + 1) * 16 > 0x2000000) return 0;
    for (n = last - i - 1; k < n; k++) { p += 16; if (!((size_t)p & 127)) line_ahead(p + 256); if (LE32(((const Mem4 *)p)->w) > t) break; }
    return k;
}
int start_level = -1;
void set_level(Ctx *c, u32 ctx) { printf("FASE %d no lugar de %d, quadro %u\n", start_level, (int)ld32(c, ctx + 0x19a78), hw_stats.vblanks); st32(c, ctx + 0x19a78, (u32)start_level); start_level = -1; }
int (*frame_hook)(void); u32 title_text; int title_seen;
static void frame_end(Ctx *c) {
    { const u32 root = ld32(c, 0x345590) & 0x1fffffff; title_text = root > 0x100000 && root < 0x300000 ? ld32(c, root) : 0; }
    {   /* credito do titulo no idioma atual; a tabela de textos dos idiomas comeca em 0x250b80 */
        static const char *const line[6] = { "Version 1.0  -  Made by Ryutta", "Version 1.0  -  Made by Ryutta", "Version 1.0  -  R\xe9" "alis\xe9 par Ryutta", "Versi\xf3n 1.0  -  Hecho por Ryutta", "Version 1.0  -  Erstellt von Ryutta", "Vers\xe3o 1.0  -  Feito por Ryutta" };
        const u32 now = ld32(c, 0x345590); int k = 5; while (k > 0 && ld32(c, 0x250b80 + (u32)k * 4) != now) k--; images_pt = k == 5; credit_glyphs = c->ram + 0x250ba0; if (credit_text != line[k]) credit_text = line[k];
    }
#ifndef __XSDK__
    { static int o; if (title_seen != o) printf("TITULO visto no quadro %u\n", hw_stats.vblanks); o = title_seen; }
#endif
    spins_sys = 0; st32(c, 0x345450, 0x3f400000);    /* placar e textos: 0,75 da largura, para a tela 16:9 */
#ifndef __XSDK__
    { static int k = -1; if (k < 0) k = getenv("PS2_ATRASO") ? atoi(getenv("PS2_ATRASO")) : 0; if (!hw_late && hw_stats.vblanks > 1950) hw_missed = k; }   /* simula quadros perdidos */
#endif
    if (frame_hook) { if (frame_hook()) stop(c, "saida pedida", 0); return; }
#ifndef __XSDK__
    {   /* PS2_REPETE=controles.bin: repete uma partida gravada no console (8 bytes por quadro: perdidos, 0, botoes, lx, ly, rx, ry) */
        static FILE *rf; static int tried; u8 r[8]; if (!tried) { tried = 1; if (getenv("PS2_REPETE")) rf = fopen(getenv("PS2_REPETE"), "rb"); }
        if (rf) { if (!hw_late && fread(r, 1, 8, rf) == 8) { hw_missed = r[0]; pads[0].connected = 1; pads[0].buttons = (u16)(r[2] << 8 | r[3]); pads[0].lx = r[4]; pads[0].ly = r[5]; pads[0].rx = r[6]; pads[0].ry = r[7]; } else if (!hw_late) { printf("REPETE: fim da gravacao no quadro %u\n", hw_stats.vblanks); fclose(rf); rf = 0; pads[0].buttons = 0; } }
        else if (!getenv("PS2_REPETE"))
    {   /* roteiro de botoes: PS2_BOTOES="100x,160v,200x" aperta X no quadro 100 por 6 quadros, e assim por diante */
        const char *b = getenv("PS2_BOTOES"); static const char key[] = "x^osv<>nSEL1R"; u16 on = 0; char stick = 0;   /* w a d z: analogico para cima, esquerda, direita, baixo por 60 quadros; q e: camera */
        static const u16 bit[] = { PAD_CROSS, PAD_TRIANGLE, PAD_CIRCLE, PAD_SQUARE, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_UP, PAD_START, PAD_SELECT, PAD_L1, PAD_L2, PAD_R1 };
        while (b && *b) { u32 at = (u32)strtoul(b, (char **)&b, 10); const char *k = *b ? strchr(key, *b) : 0; if (k && hw_stats.vblanks >= at && hw_stats.vblanks < at + 6) on |= bit[k - key]; if (*b && strchr("wadzqe", *b) && hw_stats.vblanks >= at && hw_stats.vblanks < at + 60) stick = *b; if (*b) b++; if (*b == ',') b++; }
        pads[0].connected = 1; pads[0].buttons = on; pads[0].lx = pads[0].ly = pads[0].rx = pads[0].ry = 128; if (stick == 'w') pads[0].ly = 0; else if (stick == 'z') pads[0].ly = 255; else if (stick == 'a') pads[0].lx = 0; else if (stick == 'd') pads[0].lx = 255; else if (stick == 'q') pads[0].rx = 0; else if (stick == 'e') pads[0].rx = 255;
    }
    }
    if (getenv("PS2_RASTRO")) { gs_trace = (u32)atoi(getenv("PS2_RASTRO")) == hw_stats.vblanks; if (gs_trace) printf("PMODE %llx DISPFB1 %llx DISPLAY1 %llx DISPFB2 %llx DISPLAY2 %llx\n", (unsigned long long)gs_priv(0), (unsigned long long)gs_priv(0x70), (unsigned long long)gs_priv(0x80), (unsigned long long)gs_priv(0x90), (unsigned long long)gs_priv(0xa0)); }
    const char *s = getenv("PS2_FOTOS"); static u32 rgb[1024 * 1024]; int w, h, y, x;
    if (s) { const char *q = s; gfx_pc_draw = gfx_pc_near = 0; while (*q) { u32 at = (u32)strtoul(q, (char **)&q, 10); if (at >= hw_stats.vblanks && at - hw_stats.vblanks <= 3) gfx_pc_draw = 1; if (at >= hw_stats.vblanks && at - hw_stats.vblanks < 150) gfx_pc_near = 1; if (*q) q++; } if (!gs_mode) gs_draw = gfx_pc_draw; }
    while (s && *s) {
        if ((u32)strtoul(s, (char **)&s, 10) == hw_stats.vblanks && (fila_drain(), gs_mode ? gfx_pc_image(rgb, &w, &h) : gs_frame(rgb, 1024, 1024, &w, &h))) {
            char n[64]; FILE *f; snprintf(n, sizeof n, "build/quadro%05u.ppm", hw_stats.vblanks); f = fopen(n, "wb");
            if (f) { fprintf(f, "P6 %d %d 255\n", w, h); for (y = 0; y < h; y++) for (x = 0; x < w; x++) { u32 p = rgb[y * w + x]; fputc(p >> 16 & 255, f); fputc(p >> 8 & 255, f); fputc(p & 255, f); } fclose(f); }
        }
        if (*s) s++;
    }
#endif
    if (hw_stats.vblanks >= max_vblanks) stop(c, "limite de quadros", 0);
}
static int fails;
#define CK(e) do { if (!(e)) { printf("FALHOU: %s\n", #e); fails++; } } while (0)
static void selftest(Ctx *c) {
    Q a = {{0x0706050403020100ull, 0x0f0e0d0c0b0a0908ull}}, b = {{0x1716151413121110ull, 0x1f1e1d1c1b1a1918ull}}, q; int i;
    st128(c, 0x1000, a); CK(c->ram[0x1000] == 0 && c->ram[0x100f] == 15); CK(ld32(c, 0x1004) == 0x07060504); CK(ld16(c, 0x100e) == 0x0f0e);
    for (i = 0; i < 8; i++) { u64 v; int k; u64 want = 0;
        for (k = 7; k >= 0; k--) want = want << 8 | c->ram[0x1000 + i + k];
        v = op_ldr(c, 0x1000 + i, 0x1122334455667788ull); v = op_ldl(c, 0x1007 + i, v); CK(v == want);
        op_sdr(c, 0x1101 + i, want); op_sdl(c, 0x1108 + i, want); CK(!memcmp(c->ram + 0x1101 + i, c->ram + 0x1000 + i, 8));
        v = op_lwr(c, 0x1000 + i, 0x5566778855667788ull); v = op_lwl(c, 0x1003 + i, v); CK(v == SX32((u32)want));
        op_swr(c, 0x1201 + i, (u32)want); op_swl(c, 0x1204 + i, (u32)want); CK(!memcmp(c->ram + 0x1201 + i, c->ram + 0x1000 + i, 4)); }
    q = op_qfsrv(b, a, 4); CK(q.lo == 0x0b0a090807060504ull && q.hi == 0x131211100f0e0d0cull);
    q = op_pextlb(b, a, 0); CK(q.lo == 0x1303120211011000ull); q = op_pextub(b, a, 0); CK(q.lo == 0x1b0b1a0a19091808ull);
    q = op_ppacb(b, a, 0); CK(q.lo == 0x0e0c0a0806040200ull && q.hi == 0x1e1c1a1816141210ull);
    q = op_pcpyud(a, b, 0); CK(q.lo == a.hi && q.hi == b.hi); q = op_pcpyld(a, b, 0); CK(q.lo == b.lo && q.hi == a.lo);
    q = op_pextlw(b, a, 0); CK(q.lo == 0x1312111003020100ull); q = op_paddub(b, b, 0); CK(q.lo == 0x2e2c2a2826242220ull);
    CK(op_mult(c, 0, (u32)-3, 5, 1, 0) == (u64)-15ll && c->hi.lo == ~0ull); op_div(c, 1, (u32)-7, 2, 1); CK(c->lo.hi == (u64)-3ll && c->hi.hi == (u64)-1ll);
    CK(ps_div(1, 0) == u2f(0x7f7fffff)); CK(ftoi(-1e20f) == 0x80000000u); CK(clampu(0x7f800000) == 0x7f7fffff);
    vset(c, 3, a); q = vget(c, 3); CK(q.lo == a.lo && q.hi == a.hi);
    printf("AUTOTESTE: %d falhas\n", fails); memset(c->ram, 0, 0x2000);
}
/* Portugues no lugar do italiano: troca os ponteiros da tabela de textos (0x250b94 guarda a raiz do italiano).
 * Os textos vao para 0x90000-0xfffff, area do kernel do PS2 que aqui esta livre. */
#define PT_BASE 0x90000u
#define PT_MAX 0x70000u
static void load_ptbr(Ctx *c, const char *main_bin) {
    char p[1024]; u8 h[12], e[8]; FILE *f; u32 n, size, i, k, en = ld32(c, 0x250b80), it = ld32(c, 0x250b94), len = (u32)strlen(main_bin); static const char none[] = "No storage device found.";
    if (len < 8 || len >= sizeof p) return;
    memcpy(p, main_bin, len + 1); strcpy(p + len - 8, "ptbr.bin");
    f = fopen(p, "rb"); if (!f) { printf("PTBR: arquivo ausente, ficam os textos originais\n"); return; }
#define U(b, o) ((u32)(b)[o] | (u32)(b)[(o) + 1] << 8 | (u32)(b)[(o) + 2] << 16 | (u32)(b)[(o) + 3] << 24)
    if (fread(h, 1, 12, f) != 12 || memcmp(h, "TXT2", 4) || it != 0x24ca40 || en != 0x23bdb0 || (size = U(h, 8)) > PT_MAX) { printf("PTBR: arquivo invalido\n"); fclose(f); return; }
    n = U(h, 4); if (n > 20000 || fseek(f, 12 + (long)n * 8, SEEK_SET) || fread(c->ram + PT_BASE, 1, size, f) != size) { printf("PTBR: arquivo cortado\n"); fclose(f); return; }
    fseek(f, 12, SEEK_SET);
    /* Cada linha tem texto, posicao e marcas (tamanho da letra no 3o byte, ultima linha no 2o). A traducao segue as linhas do ingles, entao posicao e marcas vem dele; o tamanho da letra continua o do italiano. */
    for (k = 0; k + 2 < 4168; k += 3) {
        const u32 pe = ld32(c, en + k * 4 + 4), we = ld32(c, en + k * 4 + 8), pi = ld32(c, it + k * 4 + 4), wi = ld32(c, it + k * 4 + 8); u32 st = we >> 16 & 255;
        const u32 wt = wi >> 16 & 255; if (st == 4) st = 10; else if (st == 2) st = 8; else if (!st && pi != 0xfe700000u && wt >= 5 && wt <= 8) st = wt;
        st32(c, it + k * 4 + 4, pe); st32(c, it + k * 4 + 8, (we & 0xff00ffffu) | st << 16);
    }
    for (i = 0; i < n && fread(e, 1, 8, f) == 8; i++) {
        const u32 x = U(e, 0), lang = x >> 24, root = lang < 6 ? ld32(c, 0x250b80 + lang * 4) : 0; k = x & 0xfffff; if (!root || k >= 4168 - 2 || U(e, 4) >= size) continue;
        st32(c, root + k * 4, PT_BASE + U(e, 4)); if (lang != 5 && root != en && !(x >> 20 & 1)) { st32(c, root + k * 4 + 4, ld32(c, en + k * 4 + 4)); st32(c, root + k * 4 + 8, ld32(c, en + k * 4 + 8)); }
    }
    memcpy(c->ram + 0x23bc60, none, sizeof none);     /* enchimento das linhas sem uso em todos os idiomas */
    if (ld32(c, 0x2a8978) == 0x65766153) { memcpy(c->ram + 0x2a8978, "Salvo", 5); memcpy(c->ram + 0x2a8980, "Vazio\0", 7); }   /* textos fora da tabela, na tela de salvar */
    fclose(f); printf("PTBR: %u linhas; exemplo: %s\n", i, (char *)c->ram + ld32(c, it + 27 * 4));
}
int maximo_boot(const char *main_bin, const char *iso, int max_log, char *result, int result_size) {
    static Ctx ctx; Ctx *c = &ctx; FILE *f; size_t n;
    limit = max_log; boot_result = result; boot_result_size = result_size;
    c->ram = calloc(1, 0x2000010); c->spr = calloc(1, 0x4010);
    if (!c->ram || !c->spr) { snprintf(result, result_size, "sem memoria"); return -1; }
    fp_mode(); c->vf[0][3] = 1.0f; c->cop0[15] = 0x2e20; c->cop0[12] = 0x70010001u;   /* interrupcoes ligadas */
    selftest(c); if (fails) { snprintf(result, result_size, "autoteste: %d falhas", fails); return -1; }
    memset(&c->vf[3], 0, 16); memset(&c->hi, 0, 32);
    f = fopen(main_bin, "rb"); if (!f) { snprintf(result, result_size, "nao achei main.bin"); return -1; }
    n = fread(c->ram + 0x100000, 1, 0x1f00000, f); fclose(f); printf("main.bin: %u bytes\n", (unsigned)n);
    load_ptbr(c, main_bin);
    { char p[1024]; const size_t m = strlen(main_bin); if (m >= 8 && m + 8 < sizeof p) { memcpy(p, main_bin, m - 8); strcpy(p + m - 8, "imagens.bin"); images_load(c, p); } }
    if (!disc_open(iso)) { snprintf(result, result_size, "nao achei a ISO"); return -1; }
#ifndef __XSDK__
    if (getenv("PS2_UMAPASSADA")) one_pass = 1;
    if (getenv("PS2_PADANTIGO")) pads_late = 1;   /* para repetir partidas gravadas ate a versao 29 */
    if (getenv("PS2_GPU")) gs_mode = 1; if (getenv("PS2_VUCMP")) vu_compare = 1; vu_init();
    if (getenv("PS2_WAV") && !som_open(iso)) printf("SOM: nao abriu\n");
    if (getenv("PS2_PAR")) fila_dupla = atoi(getenv("PS2_PAR"));
    if (gs_mode && getenv("PS2_FILA")) fila_start(c);
    if (getenv("PS2_FASE")) start_level = atoi(getenv("PS2_FASE"));
    if (getenv("PS2_HD")) hd_open(getenv("PS2_HD"));
    if (getenv("PS2_CARTAO")) card_open(getenv("PS2_CARTAO"));   /* prefixo dos .sav; sem ele, encaixe vazio */
#else
    if (!som_open(iso)) printf("SOM: sem memoria ou sem ISO\n");
    if (gs_mode && !fila_start(c)) printf("FILA: sem memoria ou sem linha, tudo em um nucleo\n");
#endif
    on_vblank = frame_end; if (getenv("PS2_QUADROS")) max_vblanks = (u32)atoi(getenv("PS2_QUADROS"));
    if (!setjmp(boot_end)) { dispatch(c, entry_point); stop(c, "main retornou", 0); }
    fila_stop();
#ifndef __XSDK__
    if (getenv("PS2_RAM")) { FILE *q = fopen(getenv("PS2_RAM"), "wb"); if (q) { fwrite(c->ram, 1, 0x2000000, q); fclose(q); } }   /* memoria do jogo no fim, para estudo */
#endif
    return nlog;
}
#ifndef __XSDK__
int main(int argc, char **argv) {
    char p[1024], r[128]; int n;
    snprintf(p, sizeof p, "%s/main.bin", argc > 1 ? argv[1] : "build/gerado");
    n = maximo_boot(p, argc > 2 ? argv[2] : "maximo.iso", argc > 3 ? atoi(argv[3]) : 1000, r, sizeof r); printf("RESULTADO: %d eventos, %s\n", n, r);
    return n < 0;
}
#endif

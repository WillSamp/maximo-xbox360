#ifndef SISTEMA_H
#define SISTEMA_H
#include "ps2rt.h"
/* Registra um evento; ao atingir o limite, encerra a execucao. */
void ev(Ctx *c, const char *fmt, u32 a, u32 b, u32 d, u32 e);
/* Chama uma funcao do jogo (interrupcao ou callback) preservando os registradores. */
void call_game(Ctx *c, u32 fn, u32 a0, u32 a1, u32 a2);
void iop_set_handler(u32 ch, u32 fn);
u32 iop_get_reg(u32 reg);
void iop_set_reg(u32 reg, u32 v);
u32 iop_set_dma(Ctx *c, u32 list, u32 n);
#endif
/* Bits do DualShock 2, 1 = apertado. */
enum { PAD_SELECT = 1, PAD_L3 = 2, PAD_R3 = 4, PAD_START = 8, PAD_UP = 0x10, PAD_RIGHT = 0x20, PAD_DOWN = 0x40, PAD_LEFT = 0x80, PAD_L2 = 0x100, PAD_R2 = 0x200,
    PAD_L1 = 0x400, PAD_R1 = 0x800, PAD_TRIANGLE = 0x1000, PAD_CIRCLE = 0x2000, PAD_CROSS = 0x4000, PAD_SQUARE = 0x8000 };
extern volatile u32 pad_motor[2];   /* pedido do jogo: bit 0 motor fraco, bits 1 a 8 forca do motor forte */
typedef struct { int connected; u16 buttons; u8 lx, ly, rx, ry; } Pad;   /* analogicos: 128 = centro */
extern Pad pads[2];
void iop_vblank(Ctx *c); void iop_pads(Ctx *c); extern int pads_late;
void images_load(Ctx *c, const char *path); enum { IMG_FONT = 1, IMG_BACK = 2, IMG_NEW = 4, IMG_SKY = 8, IMG_PANEL = 16, IMG_HUD = 32, IMG_HIT = 64 /* golpes em portugues */ }; int images_patch(u32 w, u32 h, u32 *argb); extern int images_pt; extern u32 *images_font;   /* imagens.c */
extern int (*card_device)(int on); void card_open(const char *prefix); void card_wait(void); void card_refuse(void); s32 card_call(Ctx *c, u32 fn, u32 param);   /* cartao.c: sem card_open, o jogo ve o encaixe vazio */
/* Medicao de tempo por parte do sistema, em ciclos da base de tempo do Xbox (no PC fica zerada). */
typedef struct { u64 gs, vu0, vu1, vif, wait, dma, up, state, small, fast, clut, pontos, w_flip, w_anel, w_ritmo, w_placa, w_tela, dobro, leve; u32 flips; } Prof;   /* w_*: esperas do jogo (quadros em andamento, fila cheia, relogio), dos lotes (placa atrasada) e do desenho (troca na TV) */   /* vif inclui vu1; up, state e small sao partes de gs */
extern Prof prof;
static inline u64 ticks(void) {
#ifdef __XSDK__
    u64 t; __asm__ volatile("mftb %0" : "=r"(t)); return t;
#else
    return 0;
#endif
}
extern int (*frame_hook)(void);                      /* chamado a cada quadro; diferente de 0 encerra o jogo */
#ifndef HW_H
#define HW_H
typedef struct { u32 vblanks, dma[10], gif_qw, vif1_qw, fifo, vu0, vu1, micro; } HwStats;
typedef struct { u32 tags, writes, prims, vertices, images, image_bytes, finish, drawn, pixels; } GsStats;
extern HwStats hw_stats; extern GsStats gs_stats;
u32 hw_add_intc(u32 n, u32 fn, u32 arg);
u32 hw_add_dmac(u32 n, u32 fn, u32 arg);
void hw_remove_intc(u32 n, u32 id);
void hw_remove_dmac(u32 n, u32 id);
void hw_vblank(Ctx *c); extern int hw_film, movies_off; extern int hw_missed, hw_late;   /* quadros atrasados a entregar; 1 enquanto entrega um deles */
void hw_set_rate(int hz);
/* Memorias das VUs e entrada dos caminhos graficos (path 0: VU1, 1: VIF1 direto, 2: DMA do GIF). */
u32 vu_buscas(void); extern u8 vu_mem[], vu_mem_b[], vu_mem_c[]; void vu_code_changed_b(int unit, u32 off, u32 n); void vu_code_changed_c(int unit, u32 off, u32 n); void vu_antes_de_escrever(void); void vu_antes_de_escrever_b(void); void vu_antes_de_escrever_c(void); extern u32 vu_unknown;
void vu0_run(Ctx *c, u32 pc);
void vu1_run(Ctx *c, int cont, u32 pc, u32 top, u32 itop);
u32 vu1_pc(void);
u32 gs_hash(const u8 *p, u32 n, u64 *h); void vu_code_changed(int unit, u32 off, u32 n); void vu_load_code(int unit, u32 off, const u8 *p, u32 n);
extern int vu_compare; void vu_report(void); void vu_init(void);
void hw_vif_mark(int unit, u32 v);
void hw_vif_irq(Ctx *c, int unit);
void vif_feed(int unit, const u8 *p, u32 bytes);
void vif_run(Ctx *c, int unit); void vif_direct(Ctx *c, int unit, const u8 *p, u32 n); void vif1_new_frame(void); void vif1_scan(Ctx *c, const u8 *p, u32 bytes); void vif1_bloco(Ctx *c, const u8 *p, u32 bytes); void vif1_esquece(void);
extern int gs_trace;                                 /* 1 lista cada primitiva */
extern int gs_draw;                                  /* 0 pula o desenho */
u64 gs_priv(u32 off);                                /* registrador privilegiado do GS */
int gs_frame(u32 *rgb, int maxw, int maxh, int *w, int *h);
extern void (*on_vblank)(Ctx *c);                    /* chamado a cada quadro */
void gs_packet(int path, const u8 *p, u32 qwc);
#endif
#ifndef DISCO_H
#define DISCO_H
int disc_open(const char *path);
int disc_read(u32 lsn, void *dst, u32 sectors);
int disc_find(const char *path, u32 *lsn, u32 *size);
#endif

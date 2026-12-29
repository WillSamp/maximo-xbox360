#ifndef FILA_H
#define FILA_H
#include "ps2rt.h"
extern u32 fila_terceiro[3], fila_proprio[], fila_segue[]; void fila_solta(void); extern int fila_teste; int fila_texto(char *s, int n, double por_ms); extern int fila_on, fila_dupla;                      /* fila_dupla: dois nucleos na VU1, um quadro cada; ligar antes de fila_start */
int fila_start(Ctx *c); void fila_stop(void);
int fixo(const u8 *p, u32 n); void fixo_esquece(void);   /* fixo.c */
void fila_drain(void);                               /* espera tudo o que foi pedido terminar */
void fila_vif(const u8 *p, u32 n); void fila_resto(const u8 *p, u32 n); void fila_ref(const void *bloco);
/* Bloco fixo do fluxo da VIF1 (vif1_bloco). leve: resumo para quem so acompanha o quadro do outro; 0 se nao houver. */
typedef struct { const u8 *p; u64 h; u32 n, quadro; const u8 *leve; u32 nleve; u16 cl0, wl0, cl1, wl1; u8 igual, uso, copia; } Bloco; void fila_confere(void); int fila_micro(const u8 *p, u32 off, u32 n);
/* Programas da VU1 que o jogo reenvia (uns 40, centenas de vezes por quadro): guardados uma vez, viajam so pelo numero. */
enum { MICROS = 512 }; typedef struct { const u8 *src; u8 *data; u32 n, frame; } Micro; extern Micro micros[MICROS];
 void fila_gs(int path, const u8 *p, u32 qwc); void fila_flip(void);
void fila_place(int which); void fila_rest(u32 *n); void fila_nap(void); void fila_spin(u32 *n);   /* espera curta: dorme so depois de ~1 ms */
extern int vu1_line, vu1_split; void vu1_loop(Ctx *c, const int *stop); void vif1_idle(void); void vif_report(void);                          /* da plataforma: escolhe o nucleo (1: VU1, 2: GS) */
void gs_run(int path, const u8 *p, u32 qwc);
#endif

#ifndef GPU_H
#define GPU_H
#include <stdbool.h>
#include <stdint.h>
bool gpu_init(void);
bool gpu_pending(void);
void gpu_draw(uint32_t width, uint32_t height);
void gpu_redraw(uint32_t width, uint32_t height);        /* repete o ultimo quadro */
void gpu_shot(int n);
extern volatile int gpu_smooth;                      /* 1: bordas suaves */
extern volatile uint32_t gpu_nv, gpu_ni;             /* tamanho do ultimo quadro */
float gpu_busy(void); float gpu_gap(void);          /* ms que a placa ficou entre o fim de um quadro e o comeco do seguinte */                                /* ms que a placa trabalhou num quadro recente, medidos pelo relogio dela */
extern volatile int gpu_stop;                        /* 1: ninguem mais desenha, o jogo nao deve esperar */
#endif

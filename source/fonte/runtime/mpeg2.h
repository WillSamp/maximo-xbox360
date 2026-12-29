#ifndef MPEG2_H
#define MPEG2_H
#include "ps2rt.h"
/* MPEG-2 dos videos do jogo: quadros progressivos, 4:2:0, previsao e DCT so de quadro (e o que os PSS usam). */
typedef struct { int w, h, stride; u8 *y, *cb, *cr; } MFrame;
typedef struct Mpeg2 Mpeg2;
Mpeg2 *m2_open(void); void m2_close(Mpeg2 *m);
/* Decodifica uma imagem inteira (do codigo de inicio ate o proximo; p precisa de 8 bytes de folga no fim). Devolve o proximo quadro na ordem de exibicao, ou 0. */
const MFrame *m2_picture(Mpeg2 *m, const u8 *p, u32 n);
const MFrame *m2_last(Mpeg2 *m);                     /* fim do video: o quadro guardado */
void m2_argb(const MFrame *f, u32 *out);             /* w x h, 0x80RRGGBB */
extern void (*m2_parallel)(void (*fn)(void *, int), void *x, int n);   /* quem reparte as fatias; em serie se ninguem trocar */
#endif

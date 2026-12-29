#ifndef HD_H
#define HD_H
#include "ps2rt.h"
/* Texturas em alta definicao, reconhecidas como no PCSX2: XXH3 dos blocos crus da memoria de video, XXH3 da paleta, formato e tamanho. */
typedef struct { u64 tex, pal; u32 bits; } HdKey;   /* bits: formato 0-5, log2 da largura 6-9, log2 da altura 10-13 */
u64 hd_blocks(const u8 *vram, const u32 *block, u32 n); u64 hd_palette(const u32 *clut, u32 n);
int hd_open(const char *path);                       /* texturas.bin (recomp/hd.c) */
extern int hd_on;
/* Linha dos lotes. A textura original vale ate a HD chegar. */
void hd_request(int slot, const HdKey *k, u32 frame); void hd_cancel(int slot); void hd_touch(int slot, u32 frame);
int hd_load(void);                                   /* linha de leitura: 1 se leu algo */
typedef struct { u32 found, missing, loaded, dropped, bytes; } HdStats; extern HdStats hd_stats;
/* Da plataforma: poe (0 se nao coube) e tira a HD de uma vaga. Dados em DXT5, todos os niveis em seguida. */
int gfx_hd_put(int slot, int w, int h, int levels, const u8 *dxt5, u32 bytes); void gfx_hd_drop(int slot);
#endif

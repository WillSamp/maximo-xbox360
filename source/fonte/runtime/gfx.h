#ifndef GFX_H
#define GFX_H
#include "ps2rt.h"
/* Lotes de desenho independentes da placa: o GS vira triangulos com estado simples, e cada plataforma os desenha.
 * Posicao em coordenadas de recorte (-1 a 1, y para cima), z de 0 a 1 (maior = mais perto), textura em s/q, t/q. */
typedef struct { float x, y, z; u32 argb; float s, t, q, pad; } GVtx;   /* 32 bytes: dois vetores alinhados */
enum { GB_NONE, GB_ALPHA, GB_ADD, GB_DARK, GB_LIGHT, GB_SUB, GB_COUNT };   /* Cs; Cs*As + Cd*(1-As); Cs*As + Cd; Cd*(1-As); Cd*As + Cd; Cd - Cs */
enum { GZ_ALWAYS, GZ_GEQUAL, GZ_GREATER };
enum { GS_NONE, GS_INC, GS_DEC, GS_TEST, GS_COUNT };       /* estencil das sombras: conta +1, conta -1, so onde a conta nao e zero (e a zera) */
enum { GFX_TARGETS = 4, GFX_TARGET_SIZE = 256 };         /* alvos fora da tela, usados depois como textura */
enum { GTEX_WHITE = 0, GTEX_SCENE = 0xffff, GTEX_FOG = 0xfffe /* neblina: cor do vertice, forca pela profundidade ja desenhada */, GTEX_TARGET = 0xff00 /* + alvo (1 a GFX_TARGETS) */ };
typedef struct {
    u32 first, count, ifirst, icount;                /* icount: tiras 3D guardam cada ponto uma vez (first, count) e os triangulos em ix (numeros a partir do comeco de v); 0: tres pontos por triangulo */
    u16 tex; u8 copy;              /* copy: guarda a cena ate aqui em GTEX_SCENE, sem desenhar */
    u8 blend, color_write, depth_write, depth, stencil, clamp_s, clamp_t, tcc, target, green; u16 lut; int aref;   /* aref -1: sem teste de alfa; green: o alfa da textura e o verde dela. target 0: tela. Os alvos sao desenhados antes da tela. */
} GCmd;
enum { GFX_MAXV = 180000, GFX_SLACK = 16, GFX_MAXC = 8192, GFX_TEXTURES = 1024, GFX_VIDEO = 4 /* depois delas, quadros de video em rodizio */ };
typedef struct { GVtx *v; u32 nv; GCmd *c; u32 nc; u32 id; u32 *ix, ni; } GFrame;

/* Da plataforma. Cor da textura: 0xAARRGGBB, com 128 valendo 1,0 no alfa e na modulacao, como no GS. */
int gfx_tex_create(int slot, int w, int h, const u32 *argb);
void gfx_tex_free(int slot);
void gfx_submit(GFrame *f);                          /* quadro pronto */
GFrame *gfx_next(void);                              /* quadro livre para encher */

extern int gs_mode;                                  /* 0: GS em software; 1: lotes */
typedef struct { u32 hits, misses, uploads, applied, live, odd; } GfxStats;
extern GfxStats gfx_stats;
void gfx_flip(void);
extern const u8 *credit_glyphs; extern const char *credit_text;   /* linha embaixo do titulo e do menu principal */
int gfx_video(int slot, int w, int h, const u32 *argb);   /* poe um quadro de video no rodizio; slot -1: solta todos */
void gfx_video_frame(int slot, int w, int h, const u8 *glyphs, const char *text, const char *hint);        /* gs.c: tela so com o video, centrado; slot -1: preta */
#endif

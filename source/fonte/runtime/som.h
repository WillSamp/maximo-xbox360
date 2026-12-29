#ifndef SOM_H
#define SOM_H
#include "ps2rt.h"
/* Som: o que o driver MJOLNM2R fazia no SPU2, em software. O jogo so enfileira pedidos; quem mistura e outra linha (ou o WAV de teste). */
enum { SOM_RATE = 48000, SOM_VOICES = 48, SOM_STREAMS = 2 };
int som_open(const char *iso);                       /* abre a ISO por conta propria */
int som_bank(u32 file);                              /* arquivo 100 a 114: carrega o banco de efeitos */
void som_play(u32 id, u32 chan, u32 l, u32 r, u32 adsr); void som_pitch(u32 chan, u32 pitch); void som_vol(u32 chan, u32 l, u32 r);
void som_off(u32 lo, u32 hi, int now);               /* mascara de canais */
void som_pause(u32 lo, u32 hi, int on); void som_pause_all(int on);
void som_global(u32 master, u32 effects, u32 music, u32 music2);
void som_stream(int k, u32 file, u32 rel, int hold); void som_stream_go(int k); void som_stream_stop(int k); void som_stream_vol(int k, u32 l, u32 r);
void som_stream_fade(int k, u32 target, u32 ms, int stop);
int som_stream_state(int k);                         /* 0 parado, 1 carregando, 2 segurado, 3 tocando */
u32 som_busy(int group);                             /* canais em uso, 16 por grupo, 2 bits cada, como no driver */
void som_mix(float *left, float *right, int n);      /* linha do som */
int som_load(void);                                  /* linha de leitura: 1 se leu algo */
extern int som_on;
/* Som dos videos: pares de 16 bits a 48 kHz; comeca a tocar em som_movie_go. */
void som_movie_start(void); void som_movie_push(const s16 *lr, int n); void som_movie_go(void); void som_movie_stop(void); u32 som_movie_played(void); u32 som_movie_ahead(void);
#endif

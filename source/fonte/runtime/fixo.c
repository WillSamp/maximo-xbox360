/* Trechos que o jogo manda por DMA e que nao mudam (texturas, ~770 KB por quadro): depois de FIXO_QUADROS quadros iguais, podem ir para a fila so pelo endereco.
 * O resumo e refeito a cada 64 usos, em quadros diferentes para cada trecho; o que mudar uma vez passa a ser sempre copiado.
 * Medido nas 21 fases: quem mudou depois de 3 quadros iguais tinha menos de 4 KB ou menos de 11 quadros iguais. */
#include <stdio.h>
#include "sistema.h"
#include "fila.h"
enum { FIXOS = 1024, FIXO_QUADROS = 16 };
static struct { const u8 *p; u64 h; u32 n, quadro; u8 igual, uso, copia; } fx[FIXOS]; u32 fixo_mudou; extern u32 fila_quadro;
void fixo_esquece(void) { memset(fx, 0, sizeof fx); }   /* antes de cada leitura de disco, com a fila ja vazia */
int fixo(const u8 *p, u32 n) {
    u32 k = ((u32)((size_t)p >> 4) * 2654435761u ^ n * 40503u) >> 22, t; u64 h = n;
    for (t = 0; t < 8; t++, k = k + 1 & FIXOS - 1) if (!fx[k].p || fx[k].p == p && fx[k].n == n) break;
    if (t == 8 || fx[k].copia) return 0;
    if (fx[k].igual >= FIXO_QUADROS && ++fx[k].uso < 64) return 1;
    if (fx[k].p && fx[k].igual < FIXO_QUADROS && fx[k].quadro == fila_quadro) return 0;
    for (t = gs_hash(p, n, &h); t + 8 <= n; t += 8) { u64 v; memcpy(&v, p + t, 8); h = (h ^ v) * 0x9e3779b97f4a7c15ull; h ^= h >> 29; }
    fx[k].quadro = fila_quadro;
    if (!fx[k].p) { fx[k].p = p; fx[k].n = n; fx[k].h = h; return 0; }
    if (fx[k].h != h) { if (fx[k].igual >= FIXO_QUADROS && fixo_mudou++ < 20) printf("FIXO: trecho mudou (%u bytes)\n", n); if (fx[k].igual >= 3) fx[k].copia = 1; fx[k].igual = 0; fx[k].h = h; return 0; }
    if (fx[k].igual >= FIXO_QUADROS) { fx[k].uso = 0; return 1; }
    if (++fx[k].igual == FIXO_QUADROS) fx[k].uso = (u8)(k * 7 & 63);   /* espalha as conferencias */
    return 0;
}

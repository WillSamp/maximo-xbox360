#ifndef BOOT_H
#define BOOT_H
/* Roda o inicio do jogo ate ele parar. Devolve quantos eventos registrou, ou -1 em erro; result recebe o motivo. */
int maximo_boot(const char *main_bin, const char *iso, int max_log, char *result, int result_size);
#endif

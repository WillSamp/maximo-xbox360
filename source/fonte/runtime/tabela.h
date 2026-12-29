#ifndef TABELA_H
#define TABELA_H
#include "ps2rt.h"
typedef struct { u32 addr; Fn fn; } Entry;
typedef struct { const char *name; u32 base, size; const Entry *tab; int n; } Module;
extern const Module modules[]; extern const int n_modules; extern const u32 entry_point;
#endif

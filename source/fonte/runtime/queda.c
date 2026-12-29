/* So no PC: se o programa cair, diz onde (enderecos para addr2line -e exe) em vez de sumir calado. */
#if defined(_WIN32) && !defined(__XSDK__)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
static LONG WINAPI fell(EXCEPTION_POINTERS *e) {
    CONTEXT x = *e->ContextRecord; int i; const ULONG64 base = (ULONG64)GetModuleHandleA(0);
    printf("\nQUEDA %08lx acesso %llu em %llx\n", e->ExceptionRecord->ExceptionCode, (unsigned long long)e->ExceptionRecord->ExceptionInformation[0], (unsigned long long)e->ExceptionRecord->ExceptionInformation[1]);
    for (i = 0; i < 24 && x.Rip; i++) {
        ULONG64 im, fr; void *hd; RUNTIME_FUNCTION *f = RtlLookupFunctionEntry(x.Rip, &im, 0); printf("QUEDA pilha 0x%llx\n", (unsigned long long)(x.Rip - base + 0x140000000ull));
        if (f) RtlVirtualUnwind(0, im, x.Rip, f, &x, &hd, &fr, 0); else { x.Rip = *(ULONG64 *)x.Rsp; x.Rsp += 8; }
    }
    fflush(stdout); return EXCEPTION_EXECUTE_HANDLER;
}
__attribute__((constructor)) static void watch(void) { SetUnhandledExceptionFilter(fell); }
#endif
/* PS2_PERFIL=arquivo: onde a linha do jogo gasta o tempo (amostras do endereco a cada milesimo), para addr2line. PS2_PERFIL_DE=quadro inicial. */
#if defined(_WIN32) && !defined(__XSDK__)
#include <stdlib.h>
#include "sistema.h"
static HANDLE game; static u32 hits[1 << 20]; static const char *out;
static DWORD WINAPI sampler(void *x) {
    const ULONG64 base = (ULONG64)GetModuleHandleA(0); const u32 from = getenv("PS2_PERFIL_DE") ? (u32)atoi(getenv("PS2_PERFIL_DE")) : 0; (void)x; timeBeginPeriod(1);
    for (;;) { CONTEXT c; Sleep(1); if (hw_stats.vblanks < from) continue; c.ContextFlags = CONTEXT_CONTROL; SuspendThread(game); if (GetThreadContext(game, &c)) { const ULONG64 a = (c.Rip - base) >> 4; hits[a < (1 << 20) - 1 ? a : (1 << 20) - 1]++; } ResumeThread(game); }
    return 0;
}
static void dump(void) { FILE *f = fopen(out, "w"); u32 i; if (!f) return; for (i = 0; i < 1 << 20; i++) if (hits[i]) fprintf(f, "0x%llx %u\n", 0x140000000ull + ((ULONG64)i << 4) + 8, hits[i]); fclose(f); }
__attribute__((constructor)) static void profile(void) { if (!(out = getenv("PS2_PERFIL"))) return; DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &game, 0, FALSE, DUPLICATE_SAME_ACCESS); CreateThread(0, 0, sampler, 0, 0, 0); atexit(dump); }
#endif

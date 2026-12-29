/* Emulacao em alto nivel do IOP: recebe os pacotes SIF do jogo e responde as chamadas RPC no lugar dos modulos. */
#include <stdio.h>
#include <stdlib.h>
#include "sistema.h"
#include "som.h"
#include "fila.h"

static int dbc_kind(u32 cmd) { return (cmd >> 16 & 3) == 3; }
static u32 cmd_buf, sif0_handler; static u32 sregs[8];
enum { CMD_INIT = 0x80000002u, RPC_END = 0x80000008u, RPC_BIND = 0x80000009u, RPC_CALL = 0x8000000Au };

void iop_set_handler(u32 ch, u32 fn) { if (ch == 5) sif0_handler = fn; }

u32 iop_get_reg(u32 reg) {
    if (reg == 4) return 0x70000;                    /* SMFLAG: SIF, comandos e boot prontos */
    if (reg == 2) return 0x1f0000;                   /* buffer de comandos do IOP (so um endereco simbolico) */
    if (reg == 0x80000002u) return 1;                /* RPC ja iniciado */
    return reg & 0x80000000u ? sregs[reg & 7] : 0;
}
void iop_set_reg(u32 reg, u32 v) { if (reg & 0x80000000u) sregs[reg & 7] = v; }

static void cd_search(Ctx *c, u32 send, u32 recv) {
    char name[256]; u32 i, lsn, size, dst = ld32(c, send + 292) & 0x1fffffff; int ok;
    for (i = 0; i < 255; i++) name[i] = (char)ld8(c, send + 36 + i);
    name[255] = 0; ok = disc_find(name, &lsn, &size);
    printf("DISCO procura %s: %s\n", name, ok ? "achou" : "NAO ACHOU");
    if (ok) {                                        /* sceCdlFILE: lsn, tamanho, nome[16], data[8] */
        const char *base = name; for (i = 0; name[i]; i++) if (name[i] == '\\') base = name + i + 1;
        for (i = 0; i < 36; i += 4) st32(c, dst + i, 0);
        st32(c, dst, lsn); st32(c, dst + 4, size); for (i = 0; i < 15 && base[i]; i++) st8(c, dst + 8 + i, (u8)base[i]);
    }
    st32(c, recv, (u32)ok);
}
static void cd_read(Ctx *c, u32 send, u32 recv) {
    u32 lsn = ld32(c, send), n = ld32(c, send + 4), dst = ld32(c, send + 8), status = ld32(c, send + 16) & 0x1fffffff, pos = ld32(c, send + 20) & 0x1fffffff;
    hw_vif1_go(c); vif1_esquece(); fixo_esquece(); int ok = (dst & 0x1ffffff) + (u64)n * 2048 <= 0x2000000 && disc_read(lsn, ptr(c, dst & 0x1fffffff), n);
    ev(c, "DISCO le setor %u (%u) -> %x ok=%u", lsn, n, dst, ok);
    if (status) { st32(c, status, 0); st32(c, status + 4, 0); }   /* nenhuma sobra desalinhada para copiar */
    if (pos) st32(c, pos, n * 2048);
    if (recv) st32(c, recv, (u32)ok);
}

/* Driver de som MJOLNM2R: fila de comandos (numero, quantidade de parametros, parametros), em palavras de 16 bits. */
static const char *const banks[] = { "VILLAGE", "VBOSS", "FOREST", "FBOSS", "SHIP", "CRYSTAL", "CBOSS", "VAULT", "DEADSEA", "SEABOSS",
    "SOUL1", "SOUL2", "BATTLE", "ACHILLE", "INTFACE" };      /* arquivos 100 a 114 da tabela do driver */
/* Comando 6: manda um trecho de arquivo para a memoria do EE. */
static void sound_file_to_ee(Ctx *c, u32 file, u32 off, u32 dst, u32 size) {
    static u8 sec[2048]; char path[64]; u32 lsn, len, i;
    if (file < 100 || file > 114) { ev(c, "SOM arquivo %u desconhecido", file, 0, 0, 0); return; }
    snprintf(path, sizeof path, "\\PSXDATA\\SOUND\\ENGLISH\\%s.BD", banks[file - 100]);
    if (!disc_find(path, &lsn, &len)) { ev(c, "SOM arquivo %u nao achado", file, 0, 0, 0); return; }
    for (i = 0; i < size; i++) {
        u32 p = off + i; if (!i || !(p & 2047)) { if (!i) hw_vif1_go(c); vif1_esquece(); fixo_esquece(); disc_read(lsn + p / 2048, sec, 1); }
        st8(c, dst + i, p < len ? sec[p & 2047] : 0);
    }
    ev(c, "SOM envia arquivo %u -> %x (%u bytes)", file, dst, size, 0);
}
static u32 music_state;                              /* estado do driver: 0 tocando, 3 parado e pronto */
/* Canais de fluxo (0: vozes, 1: musica), ainda sem som: so o estado, para o jogo que espera por eles. Comandos com os nomes do driver:
 * 41 e 3e StartStream (canal, arquivo, referencia de 32 bits, volume, opcoes de 32 bits), 42 StreamAfterFlags (solta o que esta segurado), 5 StopStream, 43 StopAllStreams, 26 StopAllMusic. */
static const char *const voices[] = { "VLG2_S1", "VLG2_S2", "VLG2_S3", "VLG2_S4", "VLG3_S1", "VLG3_S2", "VLG4_S1", "VLG4_S2", "VBSS_S1", "VBSS_S2", "VBSS_S3", "FST2_S1", "FBSS_S1", "FBSS_S2",
    "FBSS_S3", "FST5_S1", "FST5_S2", "CRY1_S1", "CRY3_S1", "CRY3_S2", "CRY4_S1", "CRY4_S3", "SEA1_S1", "SOL2_S1", "SOL2_S2", "BTL1_S1", "BTL2_S1" };   /* arquivos 200 a 226 */
static struct { int on, hold; u32 file, start, frames; } stream[2]; static u32 sound_calls;
static void stream_go(int k) { stream[k].hold = 0; stream[k].start = hw_stats.vblanks; }
static void stream_start(int k, u32 file, u32 flags) {
    char path[64]; u32 lsn, len; if (k < 0 || k > 1) return;
    stream[k].on = 1; stream[k].file = file; stream[k].frames = 0;      /* musica: repete para sempre */
    if (file >= 200 && file < 227) { snprintf(path, sizeof path, "\\PSXDATA\\DIALOGS\\ENGLISH\\%s.VSO", voices[file - 200]); if (disc_find(path, &lsn, &len)) stream[k].frames = (u32)((u64)(len / 32) * 28 * 60 / 48000)   /* estereo */; }
    stream_go(k); stream[k].hold = (flags & 2) != 0;                    /* carregado e segurado no inicio */
}
/* Comandos de som com os nomes do driver original. Mascaras: 32 canais em P32(0), os outros 16 em P32(2). */
static void sound_command(Ctx *c, u32 cmd, u32 a) {
#define P(i) ((u32)ld16(c, a + 4 + (i) * 2))
#define P32(i) (P(i) << 16 | P((i) + 1))
    int k;
    switch (cmd) {
    case 0x3c: som_play(P(0), P(1), P(2), P(3), P32(4)); break;             /* PlayResidentSFXWRelVol */
    case 3: som_pitch(P(0), P(1)); break;                                   /* SetChannelPitch */
    case 0x3b: som_vol(P(0), P(1), P(2)); break;                            /* SetChanRelVol */
    case 4: case 0x47: som_off(P(0) < 32 ? 1u << P(0) : 0, P(0) >= 32 ? 1u << (P(0) - 32) : 0, cmd == 0x47); break;   /* StopSingleSFX, ExtinguishSound */
    case 0x1e: case 0x48: som_off(~0u, ~0u, 1); break;                      /* StopAllChannels, StopAllRegularSounds */
    case 0x1f: som_off(P32(0), P32(2), 0); break;                           /* StopMultipleSFX */
    case 0x44: case 0x45: som_pause(P32(0), P32(2), cmd == 0x44); break;    /* PauseMultipleSfx, ResumeMultipleSfx */
    case 0xa: case 0xb: som_pause_all(cmd == 0xa); break;                   /* PauseAll, ResumeAll */
    case 0x39: som_global(P(0), P(1), P(2), P(3)); break;                   /* SetGlobalRelVols */
    case 6: som_bank(P(0)); break;                                          /* TransferResidentSampleBank */
    case 0x41: case 0x3e: som_stream((int)P(0), P(1), P(4), (P32(5) & 2) != 0); break;   /* USR_StartStream */
    case 0x42: som_stream_go((int)P(0)); break;                             /* StreamAfterFlags */
    case 5: som_stream_stop((int)P(0)); break;                              /* StopStream */
    case 0x43: som_stream_stop(0); som_stream_stop(1); break;               /* StopAllStreams */
    case 0x26: som_stream_stop(1); break;                                   /* StopAllMusic */
    case 0x1c: som_stream_fade(1, 0, P(0), 1); break;                       /* FadeOutAllMusic */
    case 0x1d: som_stream_fade((int)P(0), P(1), P(2), 0); break;            /* FadeMusicVolumeStream */
    case 0x3d: for (k = 0; k < 2; k++) if ((int)P(0) == k) som_stream_vol(k, P(1), P(1)); break;   /* SetStreamRelVol */
    }
}
static void stream_command(Ctx *c, u32 cmd, u32 a) {
    const int k = (int)ld16(c, a + 4), n = k == 0 || k == 1; int i;
    if (cmd == 0x41 || cmd == 0x3e) stream_start(k, ld16(c, a + 6), (u32)ld16(c, a + 14) << 16 | ld16(c, a + 16));
    else if (cmd == 0x42) { if (n && stream[k].on && stream[k].hold) stream_go(k); }
    else if (cmd == 5) { if (n) stream[k].on = 0; }
    else if (cmd == 0x43) stream[0].on = stream[1].on = 0;
    else if (cmd == 0x26) { for (i = 0; i < 2; i++) if (stream[i].file < 100) stream[i].on = 0; }
}
static void mjolnir(Ctx *c, u32 send, u32 recv) {
    u32 n = ld16(c, send), a = send + 16, i, k;
    for (i = 0; i < n && a < send + 2048; i++) {
        u32 cmd = ld16(c, a), np = ld16(c, a + 2); (void)k;
#ifndef __XSDK__                                     /* no console, gravar isto custava mais que tocar o som */
        if (cmd != 0x2e && cmd != 9) { printf("SOM cmd %x:", cmd); for (k = 0; k < np && k < 16; k++) printf(" %04x", ld16(c, a + 4 + k * 2)); printf("\n"); }
#endif
        stream_command(c, cmd, a); if (som_on) sound_command(c, cmd, a);
        if (cmd == 0x2e) music_state = ld16(c, a + 4) == 2 ? 3 : 0;   /* gEEControlStatus: 2 pausa, 1 retoma */
        if (cmd == 6 && np >= 6) sound_file_to_ee(c, ld16(c, a + 4), (u32)0, (u32)ld16(c, a + 8) << 16 | ld16(c, a + 10), (u32)ld16(c, a + 12) << 16 | ld16(c, a + 14));
        a += 4 + np * 2;
    }
    st32(c, recv + 8, (u32)ld16(c, send + 4) << 16 | ld16(c, send + 6));   /* ultima chamada processada */
    st32(c, recv + 0x4c, music_state);
    /* Resto da tabela gToEEStatus como o driver original em repouso (AdpcmGetStatus, lido da informacao de depuracao do MJOLNM2R.IRX):
     * sem isto o jogo le "CD ocupado" para sempre. */
    #define ST(i, v) st32(c, recv + (i) * 4, (u32)(v))
    ST(0, 75); ST(1, 4); ST(4, 0); ST(6, -1);        /* tamanho, canais, banco ja transferido, nenhum canal carregando */
    ST(7, 1); ST(8, 1); ST(9, 1); ST(10, 0); ST(11, 0); ST(12, 0); ST(13, 0); ST(14, 0x0a); ST(15, 0x14);   /* CD livre, disco pronto, livre e pronto, bandeja fechada, em pausa, DVD de PS2 */
    for (i = 48; i < 74; i++) ST(i, 0); ST(3, ++sound_calls);
    for (i = 0; i < 2; i++) {
        if (som_on) { const int s = som_stream_state(i); stream[i].on = s != 0; stream[i].hold = s == 2; }
        else if (stream[i].on && !stream[i].hold && stream[i].frames && hw_stats.vblanks - stream[i].start > stream[i].frames) stream[i].on = 0;
        if (stream[i].on) { ST(48 + i * 4, 0x8000 | (stream[i].hold ? 0x4000 : 0)); ST(49 + i * 4, stream[i].hold ? 5 : 6); ST(51 + i * 4, stream[i].file); } else ST(51 + i * 4, -1);
    }
    ST(57, -1); ST(66, -1); ST(74, -1);
    if (som_on) for (i = 0; i < 3; i++) ST(45 + i, som_busy(i));
    #undef ST
}

/* Controles (libpad2/libdbc). O jogo entrega dois buffers de 128 bytes por controle; o driver os renova a cada quadro:
 * [0] estado, [2] tamanho dos dados, [4] valido, [28] dados do DualShock 2 e em seguida o perfil, [124] contador. */
Pad pads[2]; volatile u32 pad_motor[2];
static u32 pad_buf[2], pad_count, dbc_buf;
#ifndef __XSDK__
/* PS2_WAV=arquivo: grava o som do jogo, 1/60 de segundo por quadro. */
static void wav_frame(void) {
    static FILE *f; static int tried; static float l[800], r[800]; static u32 total; s16 o[1600]; int i; u32 h[11];
    if (!som_on) return; if (!tried) { tried = 1; f = fopen(getenv("PS2_WAV"), "wb"); }
    while (som_load()) { } som_mix(l, r, 800); if (!f) return;
    h[0] = 0x46464952; h[1] = 36 + total + 3200; h[2] = 0x45564157; h[3] = 0x20746d66; h[4] = 16; h[5] = 2 << 16 | 1; h[6] = 48000; h[7] = 192000; h[8] = 16 << 16 | 4; h[9] = 0x61746164; h[10] = total + 3200;
    fseek(f, 0, SEEK_SET); fwrite(h, 4, 11, f); fseek(f, 44 + (long)total, SEEK_SET); for (i = 0; i < 800; i++) { o[i * 2] = (s16)(l[i] * 32767); o[i * 2 + 1] = (s16)(r[i] * 32767); } fwrite(o, 4, 800, f); total += 3200;
}
#endif
extern int pads_late;
void iop_vblank(Ctx *c) {
#ifndef __XSDK__
    wav_frame();
#endif
    if (pads_late) iop_pads(c);
}
int pads_late;                                       /* repetir partidas gravadas ate a versao 29: o controle chegava um quadro depois */
void iop_pads(Ctx *c) {
    int p, i, k; pad_count++;
    if (dbc_buf) for (p = 0; p < 2; p++) st32(c, dbc_buf + 0x400 + p * 4, (u32)pads[p].connected);   /* tabela de portas conectadas, logo apos o buffer de RPC */
    for (p = 0; p < 2; p++) if (pad_buf[p]) {
        const Pad *q = &pads[p]; u32 b = pad_buf[p]; u16 btn = (u16)~q->buttons;
        for (k = 0; k < 2; k++, b += 128) {
            st8(c, b, q->connected ? 1 : 0); st8(c, b + 2, q->connected ? 18 : 0); st32(c, b + 4, (u32)q->connected);
            st8(c, b + 28, (u8)btn); st8(c, b + 29, (u8)(btn >> 8));
            st8(c, b + 30, q->rx); st8(c, b + 31, q->ry); st8(c, b + 32, q->lx); st8(c, b + 33, q->ly);
            for (i = 0; i < 12; i++) {               /* pressao: dir, esq, cima, baixo, tri, circ, x, quad, L1, R1, L2, R2 */
                static const u16 bit[12] = { PAD_RIGHT, PAD_LEFT, PAD_UP, PAD_DOWN, PAD_TRIANGLE, PAD_CIRCLE, PAD_CROSS, PAD_SQUARE, PAD_L1, PAD_R1, PAD_L2, PAD_R2 };
                st8(c, b + 34 + i, q->buttons & bit[i] ? 255 : 0);
            }
            st32(c, b + 46, 0xffffffffu); st8(c, b + 50, 0); st32(c, b + 124, pad_count * 2 - k);
        }
    }
}
static void dbc(Ctx *c, u32 num, u32 b) {
    if (num != 0x8000091bu) dbc_buf = b & 0x1fffffff;
    switch (num) {
    case 0x80000901u: { u32 port = ld32(c, b + 8); if (port < 2) pad_buf[port] = ld32(c, b + 40) & 0x1fffffff; printf("CONTROLE %u aberto, buffer %x\n", port, ld32(c, b + 40)); st32(c, b + 36, port); break; }
    case 0x8000091au: printf("CONTROLE consulta %08x %08x %08x\n", ld32(c, b), ld32(c, b + 4), ld32(c, b + 8));
        if (dbc_kind(ld32(c, b + 4))) { st32(c, b + 8, 1); st8(c, b + 12, 3); st32(c, b + 140, 1); }   /* vibracao do DualShock 2: motor fraco e motor forte */
        else { st32(c, b + 8, 4); st32(c, b + 12, 0xffffffffu); st32(c, b + 140, 4); }                    /* perfil completo do DualShock 2 */
        break;
    case 0x8000091bu: {                              /* sceVibSetActParam: porta; em +12, tamanhos do perfil e dos dados, dados (9 bits), perfil */
        const u32 port = ld32(c, b), v = ld8(c, b + 20) | (ld32(c, b + 16) > 1 ? (u32)ld8(c, b + 21) << 8 : 0); static int k; if (k++ < 40) printf("VIBRA %u: %x\n", port, v);
        if (port < 2) pad_motor[port] = v & 511; st32(c, b + 4, 1); break; }
    default: st32(c, b + 4, 1);
    }
}

/* Resultado de uma chamada: grava em recv e devolve. */
static void rpc_call(Ctx *c, u32 sid, u32 num, u32 send, u32 send_size, u32 recv, u32 recv_size) {
    u32 i, r = 0;
    if (((send ^ recv) & 0x1ffffff) != 0) for (i = 0; i < recv_size; i++) st8(c, recv + i, 0);   /* a libdbc usa o mesmo buffer para ida e volta */
    switch (sid) {
    case 0x80000006u: { static u32 module; char s[64];
        if (num == 0xff) r = 0x30323532u;            /* versao "2520" */
        else { for (i = 0; i < 63; i++) s[i] = (char)ld8(c, send + 8 + i); s[63] = 0; printf("MODULO %s\n", s); r = ++module; }
        break; }
    case 0x80000592u: break;
    case 0x80000593u:
        if (num == 3) r = 0x14;                      /* DVD de PS2 */
        else if (num == 4) r = 0;                    /* sem erro */
        else if (num == 12) r = 10;                  /* parado e pronto */
        else r = 1;
        break;
    case 0x80000595u: if (num == 1) { cd_read(c, send, recv_size >= 4 ? recv : 0); return; } ev(c, "DISCO comando %u", num, 0, 0, 0); r = 1; break;
    case 0x80000597u: cd_search(c, send, recv); return;
    case 0x8000059au: case 0x8000059cu: r = 2; break;/* disco pronto */
    case 0x6d6a6c6eu: mjolnir(c, send, recv); return;
    case 0x80000900u: case 0x8000091bu: dbc(c, num, send); return;
    case 0x80000400u:                                /* memory card: cartao.c */
        if (num == 0xfe) { st32(c, recv, 0); st32(c, recv + 4, 0x20a); st32(c, recv + 8, 0x20e); return; }
        r = (u32)card_call(c, num, send); break;
    default: ev(c, "RPC %08x fn=%x env=%u rec=%u", sid, num, send_size, recv_size);
    }
    if (recv_size >= 4) st32(c, recv, r);
}

static u32 last_data_src, last_data_size;
static void reply(Ctx *c, u32 pkt, u32 cid, u32 sid) {
    u32 b = cmd_buf, i;
    if (!b || !sif0_handler) { ev(c, "SIF: resposta sem destino %x", cid, 0, 0, 0); return; }
    for (i = 0; i < 64; i += 4) st32(c, b + i, 0);
    st32(c, b, 64); st32(c, b + 8, RPC_END);
    for (i = 16; i < 32; i += 4) st32(c, b + i, ld32(c, pkt + i));   /* rec_id, pkt_addr, rpc_id, cliente */
    st32(c, b + 32, cid); st32(c, b + 36, sid); st32(c, b + 40, 0x1e0000); st32(c, b + 44, 0x1e0000);
    call_game(c, sif0_handler, 5, 0, 0);
}
u32 iop_set_dma(Ctx *c, u32 list, u32 n) {
    static u32 id; u32 i;
    for (i = 0; i < n; i++, list += 16) {
        u32 src = ld32(c, list), dst = ld32(c, list + 4), size = ld32(c, list + 8), cmd = ld32(c, src + 8);
        if (dst != 0x1f0000) { last_data_src = src; last_data_size = size; continue; }
        if (cmd == CMD_INIT) { if (!ld32(c, src + 12)) cmd_buf = ld32(c, src + 16) & 0x1fffffff; ev(c, "SIF init buf=%x", cmd_buf, 0, 0, 0); }
        else if (cmd == RPC_BIND) { u32 sid = ld32(c, src + 32); ev(c, "RPC conecta %08x", sid, 0, 0, 0); reply(c, src, cmd, sid); }
        else if (cmd == RPC_CALL) {
            u32 sid = ld32(c, src + 52), sz = ld32(c, src + 36);
            rpc_call(c, sid, ld32(c, src + 32), sz ? last_data_src : 0, sz, ld32(c, src + 40) & 0x1fffffff, ld32(c, src + 44));
            reply(c, src, cmd, sid);
        } else ev(c, "SIF comando %x opt=%x", cmd, ld32(c, src + 12), 0, 0);
    }
    return ++id;
}

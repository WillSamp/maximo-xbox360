/* Maximo vs Army of Zin no Xbox 360. O jogo roda em uma thread e gera lotes; esta os desenha na placa de video.
 * Sem medidor nem atalhos na tela; so BACK+START, que volta ao painel. Medidas em game:/default.log. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/text.h"
#include "xsdk/thread.h"
#include "boot.h"
#include "gfx.h"
#include "gpu.h"
#include "fila.h"
#include "som.h"
#include "hd.h"
#include "xsdk/audio.h"
#include "xsdk/xam.h"
#include "sistema.h"
static volatile int livre;                                /* 1: ate 60 por segundo quando a cena cabe; 0: 30 fixo */

enum { GAME_STACK = 8 * 1024 * 1024, TIMEOUT_MS = 5000, TB_HZ = 49875000, PRETO = 0xFF000000 };
static volatile int game_done, quit, show_meter; static int headless;
static char result[128] = "";
static struct { float fps, game, vu0, vu1, gs; } meter;

static FILE *replay; static int replay_missed;
static int test_level;                                   /* fase.txt */
static uint32_t script_lag;                              /* so no Xenia: atraso do roteiro, contado do titulo na tela */
static uint8_t axis(int v, int invert) { v = (invert ? -v : v) / 256 + 128; return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }
static void read_pads(void)
{
	static const struct { uint16_t x, p; } map[] = { { INPUT_GAMEPAD_A, PAD_CROSS }, { INPUT_GAMEPAD_B, PAD_CIRCLE }, { INPUT_GAMEPAD_X, PAD_SQUARE }, { INPUT_GAMEPAD_Y, PAD_TRIANGLE },
		{ INPUT_GAMEPAD_START, PAD_START }, { INPUT_GAMEPAD_BACK, PAD_SELECT }, { INPUT_GAMEPAD_LEFT_SHOULDER, PAD_L1 }, { INPUT_GAMEPAD_RIGHT_SHOULDER, PAD_R1 },
		{ INPUT_GAMEPAD_LEFT_THUMB, PAD_L3 }, { INPUT_GAMEPAD_RIGHT_THUMB, PAD_R3 }, { INPUT_GAMEPAD_DPAD_UP, PAD_UP }, { INPUT_GAMEPAD_DPAD_DOWN, PAD_DOWN },
		{ INPUT_GAMEPAD_DPAD_LEFT, PAD_LEFT }, { INPUT_GAMEPAD_DPAD_RIGHT, PAD_RIGHT } };
	if (headless) {                                      /* Xenia: joga sozinho ate a primeira fase, ou repete game:/repete.bin (controles.bin de uma partida) */
		static int tried; uint8_t r[8];
		if (!tried) { tried = 1; replay = fopen("game:/repete.bin", "rb"); movies_off = replay != NULL; }
		if (replay) { if (fread(r, 1, 8, replay) != 8) { replay_missed = 0; return; }   /* fim da gravacao: segue com os ultimos botoes, como no PC */ const Pad p = { 1, (uint16_t)(r[2] << 8 | r[3]), r[4], r[5], r[6], r[7] }; pads[0] = p; replay_missed = r[0]; return; }
		static const struct { uint32_t at; uint16_t p; } keys[] = { { 120, PAD_DOWN }, { 140, PAD_DOWN }, { 160, PAD_DOWN }, { 180, PAD_DOWN }, { 220, PAD_CROSS }, { 500, PAD_START }, { 1400, PAD_START }, { 1700, PAD_CROSS }, { 1850, PAD_CROSS }, { 2150, PAD_SELECT } /* pula o video */, { 2700, PAD_START }, { 2740, PAD_DOWN }, { 2780, PAD_DOWN }, { 2820, PAD_CROSS }, { 2880, PAD_CROSS }, { 3000, PAD_CROSS } /* salva */, { 3200, PAD_CROSS } /* substitui */ };
		Pad p = { 1, 0, 128, 128, 128, 128 };
		static int seen; if (title_seen && !seen) { seen = 1; script_lag = hw_stats.vblanks > 1300 ? hw_stats.vblanks - 1300 : 0; xsdk_log_write("roteiro: titulo no quadro %u", (unsigned)hw_stats.vblanks); }
		for (uint32_t k = 0; k < sizeof keys / sizeof keys[0]; k++) {
			const uint32_t at = keys[k].at + (keys[k].at >= 1400 ? script_lag : 0); if (keys[k].at >= 1400 && !seen || test_level && keys[k].at >= 2700) break;
			if (hw_stats.vblanks >= at && hw_stats.vblanks < at + 6) { p.buttons |= keys[k].p; static uint32_t last; if (last != k + 1) { last = k + 1; xsdk_log_write("roteiro: tecla %u (%04X) no quadro %u", (unsigned)k, keys[k].p, (unsigned)hw_stats.vblanks); } }
		}
		if (test_level && seen && hw_stats.vblanks > 2450 + script_lag) {   /* fase de teste: anda e ataca */
			if (hw_film) { if (hw_stats.vblanks > 2700 + script_lag && hw_stats.vblanks % 120 < 6) p.buttons |= PAD_SELECT; pads[0] = p; return; }   /* filme da propria fase */
			const uint32_t t = hw_stats.vblanks / 40; p.ly = t % 5 != 4 ? 0 : 128; p.lx = t % 7 == 3 ? 0 : t % 7 == 5 ? 255 : 128; if (hw_stats.vblanks % 60 < 6) p.buttons |= t & 1 ? PAD_SQUARE : PAD_CROSS;
		}
		pads[0] = p; return;
	}
	for (uint32_t i = 0; i < 2; i++) {
		INPUT_STATE in = { 0 }; Pad p = { !i, 0, 128, 128, 128, 128 };   /* o jogo sempre ve o controle 1 */
		if (XamInputGetState(i, 0, &in) == ERROR_SUCCESS) {
			const INPUT_GAMEPAD *g = &in.gamepad; const uint32_t end = INPUT_GAMEPAD_BACK | INPUT_GAMEPAD_START;
			p.connected = 1;
			for (uint32_t k = 0; k < sizeof map / sizeof map[0]; k++) if (g->buttons & map[k].x) p.buttons |= map[k].p;
			if (g->left_trigger > 60) p.buttons |= PAD_L2;
			if (g->right_trigger > 60) p.buttons |= PAD_R2;
			p.lx = axis(g->thumb_lx, 0); p.ly = axis(g->thumb_ly, 1); p.rx = axis(g->thumb_rx, 1); /* camera: para o lado do analogico */ p.ry = axis(g->thumb_ry, 1);
			if (!i && (g->buttons & end) == end) quit = 1;
		}
		pads[i] = p;
	}
}

static void rumble(void)
{
	static uint32_t old[2];
	for (uint32_t i = 0; i < 2; i++) {
		const uint32_t m = quit || game_done ? 0 : pad_motor[i]; if (m == old[i]) continue; old[i] = m;
		const INPUT_VIBRATION v = { (uint16_t)((m >> 1) * 257), m & 1 ? 0xB000 : 0 }; XamInputSetState(i, 0, &v);
	}
}
static volatile uint64_t gpu_ticks, snd_ticks; static uint64_t old_gpu, old_snd;
static unsigned audio_misses(void) { XsdkAudioStats a = { 0 }; if (som_on) xsdk_audio_stats(&a); return (unsigned)a.silent; }   /* tempo da linha que alimenta a placa */
/* Guarda os controles em game:/controles.bin para repetir a partida no PC (PS2_REPETE). */
static void record_pad(void)
{
	static FILE *f; static int tried; static uint8_t buf[8 * 300]; static uint32_t n; const Pad *p = &pads[0];
	if (!tried) { tried = 1; if (!headless) f = fopen("game:/controles.bin", "wb"); }
	if (!f) return;
	const uint8_t r[8] = { (uint8_t)hw_missed, 0, (uint8_t)(p->buttons >> 8), (uint8_t)p->buttons, p->lx, p->ly, p->rx, p->ry }; memcpy(buf + n, r, 8); n += 8;
	if (n == sizeof buf || quit) { fwrite(buf, 1, n, f); fflush(f); n = 0; }
}
static int half;                                         /* 1: ritmo de 30 por segundo */
static volatile int ask_storage;                         /* 1: a linha do jogo espera a escolha do disco, feita por quem desenha */
/* Chamado pelo jogo a cada quadro de video. */
static int on_frame(void)
{
	static uint64_t next, mark; static Prof old; uint64_t now = ticks();
	if (hw_late) return quit;                            /* quadro atrasado, ja contado abaixo */
	if (!headless) rumble();
	if (!mark) { mark = now; old = prof; }
	if (now - mark >= 2ull * TB_HZ) {
		const float s = (float)(now - mark) / TB_HZ, k = 1000.0f / TB_HZ; float n = (float)(prof.flips - old.flips);
		meter.fps = n / s; if (n < 1) n = 1;
#define PER(m) ((float)(prof.m - old.m) * k / n)
		meter.vu0 = PER(vu0); meter.vu1 = PER(vif); meter.gs = PER(gs); meter.game = (float)(now - mark) * k / n - PER(wait) - PER(vu0);
		xsdk_log_write("medidor: %.1f fps%s; nucleo 1: jogo %.1f (copias %.1f) vu0 %.1f espera %.1f; nucleo 2: vif %.1f (vu1 %.1f); nucleo 3: lotes %.1f (envio %.1f estado %.1f pequeno %.1f); placa %.1f (video %.1f); som %.1f%% (%u falhas); HD %u (%u MB, %u tiradas, %u sem), texturas %u, estranhos %u, vblank %u", (double)meter.fps, half ? " (30)" : livre ? " (ate 60)" : "", (double)meter.game, (double)PER(dma), (double)meter.vu0, (double)PER(wait), (double)meter.vu1, (double)PER(vu1),
			(double)meter.gs, (double)PER(up), (double)PER(state), (double)PER(small), (double)((float)(gpu_ticks - old_gpu) * k / n), (double)gpu_busy(), (double)((float)(snd_ticks - old_snd) * 100 / (float)(now - mark)), audio_misses(), hd_stats.loaded, hd_stats.bytes >> 20, hd_stats.dropped, hd_stats.missing, gfx_stats.live, gfx_stats.odd, hw_stats.vblanks); old_gpu = gpu_ticks; old_snd = snd_ticks;
		if (livre) xsdk_log_write("lotes: rapido %.2f ms (%.0f pontos) paleta %.2f estado %.2f envio %.2f resto %.2f; quadro com %u pontos e %u indices", (double)PER(fast), (double)((float)(prof.pontos - old.pontos) / n), (double)PER(clut), (double)PER(state), (double)PER(up), (double)(PER(gs) - PER(fast) - PER(clut) - PER(state) - PER(up)), gpu_nv, gpu_ni);
		if (livre) { XsdkPresentStats ps; static uint32_t f0, m0, b0; xsdk_present_stats(&ps); xsdk_log_write("esperas: jogo por quadro em andamento %.2f, fila %.2f, relogio %.2f; lotes pela placa %.2f; desenho pela TV %.2f | placa: ocupada %.1f parada %.1f | logica dupla %.0f%% | trocas %u repetidas %u | VU1: acompanhar %.1f ms, buscas %u", (double)PER(w_flip), (double)PER(w_anel), (double)PER(w_ritmo), (double)PER(w_placa), (double)PER(w_tela), (double)gpu_busy(), (double)gpu_gap(), (double)((float)(prof.dobro - old.dobro) * 100 / n), (unsigned)(ps.flips - f0), (unsigned)(ps.missed - m0), (double)PER(leve), (unsigned)(vu_buscas() - b0)); b0 = vu_buscas(); f0 = ps.flips; m0 = ps.missed; }
		if (fila_dupla == 6) { static uint32_t f[3]; xsdk_log_write("terceiro: sem %u, com os lotes %u, com o jogo %u; quadro proprio %u %u %u, seguindo %u %u %u (ms x100)", (unsigned)(fila_terceiro[0] - f[0]), (unsigned)(fila_terceiro[1] - f[1]), (unsigned)(fila_terceiro[2] - f[2]), (unsigned)fila_proprio[0], (unsigned)fila_proprio[1], (unsigned)fila_proprio[2], (unsigned)fila_segue[0], (unsigned)fila_segue[1], (unsigned)fila_segue[2]); memcpy(f, fila_terceiro, sizeof f); }
		if (fila_teste) { static int c; char t[200]; if (++c % 8 == 0) { fila_texto(t, sizeof t, TB_HZ / 1000.0); xsdk_log_write("modos:%s", t); } }
#ifdef VU_RECEITAS
		{ extern int vu_receitas_texto(char *, int); static int c; char t[400]; if (++c % 8 == 0) { vu_receitas_texto(t, sizeof t); xsdk_log_write("receitas:%s", t); } }
#endif
		mark = now; old = prof;
	}
	/* Relogio de 60 Hz: adiantado, espera; atrasado, entrega ao jogo os quadros que passaram (ate 3), e ele anda o tempo certo. */
	if (replay) { read_pads(); hw_missed = replay_missed; return quit; }   /* repeticao: na velocidade que der */
	/* Ritmo fixo de 30 por segundo: o jogo ve dois quadros de video por quadro seu e anda o tempo certo. No filme, 60: ele tem relogio proprio. */
	half = !hw_film && !livre; const int step = half ? 2 : 1;
	next += (uint64_t)step * (TB_HZ / 60); now = ticks(); hw_missed = step - 1;
	if (next < now) {
		const uint64_t late = (now - next) / (TB_HZ / 60);
		if (late <= 3) { hw_missed += (int)late; next += late * (TB_HZ / 60); } else { hw_missed = late < 30 ? 3 : 0; next = now; }   /* carregamento longo nao vira salto */
	}
	while (ticks() < next) if (next - ticks() > TB_HZ / 300) xsdk_thread_sleep(1);
	prof.wait += ticks() - now; prof.w_ritmo += ticks() - now;
	read_pads();                                         /* so agora, na hora de o jogo comecar o quadro: antes da espera chegava ate 15 ms velho */
	{   /* START na tela de titulo: pergunta onde salvar, uma vez */
		static int asked; static uint16_t before; if (!asked && title_seen && pads[0].buttons & ~before & PAD_START) { asked = 1; ask_storage = 1; while (ask_storage && !quit) xsdk_thread_sleep(5); mark = 0; } before = pads[0].buttons;
	}
	record_pad();
	return quit;
}
/* No 0 mora quem fala com a placa e o som, que nao podem esperar: quem calcula la fica com prioridade menor. */
void fila_place(int which) { if (which > 6) xsdk_thread_set_priority(XSDK_CURRENT_THREAD, which == 7 ? -2 : 0, NULL); xsdk_thread_move(which == 1 ? 4 : which == 3 ? 3 : which == 5 || which == 6 ? 5 : which == 7 ? 0 : which == 8 ? 3 : 1); }   /* 6 a 8: o segundo que calcula a VU1 */   /* jogo no 2 (nucleo 1), VU1 no nucleo 2, lotes ao lado de quem fala com a placa */
/* Som: uma linha mistura (256 amostras por vez, ate 43 ms adiante), outra le musica e vozes do HD. */
static volatile int snd_closed;
static uint32_t sound_thread(void *context)
{
	(void)context; fp_mode(); while (!som_on && !game_done && !quit) xsdk_thread_sleep(10);
	if (!som_on) { snd_closed = 1; return 0; }
	if (!NT_SUCCESS(xsdk_audio_open(XSDK_AUDIO_FRAMES_AHEAD_DEFAULT))) { xsdk_log_write("som: nao abriu"); snd_closed = 1; return 1; }
	xsdk_log_write("som: aberto");
	while (!game_done && !quit) {
		static float l[XSDK_AUDIO_FRAME_SAMPLES], r[XSDK_AUDIO_FRAME_SAMPLES]; float *f;
		if (!NT_SUCCESS(xsdk_audio_next_frame(100, &f))) continue;
		const uint64_t t0 = ticks(); som_mix(l, r, XSDK_AUDIO_FRAME_SAMPLES); memset(f, 0, XSDK_AUDIO_FRAME_FLOATS * sizeof(float));
		memcpy(f + XSDK_AUDIO_FRONT_LEFT * XSDK_AUDIO_FRAME_SAMPLES, l, sizeof l); memcpy(f + XSDK_AUDIO_FRONT_RIGHT * XSDK_AUDIO_FRAME_SAMPLES, r, sizeof r); snd_ticks += ticks() - t0;
		xsdk_audio_queue_frame();
	}
	xsdk_audio_close(); snd_closed = 1; return 0;
}
static uint32_t hd_reader(void *context) { (void)context; while (!game_done && !quit) if (!hd_load()) xsdk_thread_sleep(5); return 0; }
static uint32_t sound_reader(void *context) { (void)context; while (!game_done && !quit) if (!som_load()) xsdk_thread_sleep(5); return 0; }
static uint32_t game_thread(void *context)
{
	(void)context; frame_hook = on_frame; gs_mode = 1;
	{   /* teste: game:/fase.txt com 1 a 21 faz o proximo jogo novo comecar nessa fase */
		FILE *q = fopen("game:/fase.txt", "rb"); char t[8] = ""; if (q) { const size_t n = fread(t, 1, sizeof t - 1, q); t[n] = 0; fclose(q); const int k = atoi(t); if (k >= 1 && k <= 21) { start_level = k - 1; test_level = k; xsdk_log_write("teste: jogo novo comeca na fase %d", k); } }
	}
	const int events = maximo_boot("game:/main.bin", "game:/maximo.iso", 0x7fffffff, result, sizeof result);
	xsdk_log_write("maximo: %d eventos, %s", events, result); __sync_synchronize(); game_done = 1;
	return 0;
}
static bool fail(const char *what, NTSTATUS s) { if (NT_SUCCESS(s)) return false; xsdk_log_write("maximo: %s: 0x%08X", what, (unsigned)s); return true; }

/* ---- Onde salvar: a janela do proprio Xbox, e um pacote de jogo salvo ("save:") no disco escolhido ---- */
#define U16(s) (const uint16_t *)u##s
enum { BUSY = 5 /* ERROR_ACCESS_DENIED */, CANCELLED = 1223 };
static uint32_t save_user = XSDK_XAM_USER_NONE, save_device; static XsdkSave save; static uint32_t main_thread;
typedef uint32_t (*DeviceSelector)(uint32_t user, uint32_t type, uint32_t flags, uint32_t bytes /* 64 bits num registrador so */, uint32_t *device, XAM_OVERLAPPED *o);
/* As janelas do sistema so aparecem enquanto o jogo segue exibindo quadros. */
static void show_wait(const char *text)
{
	uint32_t address, w = 1280, h = 720; if (headless) { xsdk_thread_sleep(16); return; } (void)text;
	if (!NT_SUCCESS(xsdk_present_begin(&address, TIMEOUT_MS))) { xsdk_thread_sleep(16); return; }
	gpu_redraw(w, h); xsdk_gpu_resolve(address, w, h, PRETO); xsdk_present_end();   /* o titulo continua ao fundo */
}
static uint32_t wait_dialog(XAM_OVERLAPPED *o, uint32_t r, const char *text)
{
	if (r != ERROR_IO_PENDING) return r;
	while ((r = xsdk_xam_wait(o, 0, NULL)) == ERROR_IO_INCOMPLETE) show_wait(text);
	return r;
}
static uint32_t wait_save(uint32_t r)
{
	for (int i = 0; r == ERROR_IO_PENDING || r == ERROR_IO_INCOMPLETE; i++) { if (i > 1500) return ERROR_IO_INCOMPLETE; if (main_thread) { show_wait("Abrindo o jogo salvo..."); r = xsdk_save_wait(&save, 0); } else r = xsdk_save_wait(&save, 10); }
	return r;
}
/* xsdk_save_mount so conhece o HD interno: aqui, o disco que a pessoa escolheu. */
static int save_package(int on)
{
	uint32_t r;
	if (on) {
		static const uint16_t *title = U16("Maximo vs Army of Zin");
		save = (XsdkSave){ .user_index = save_user, .flush_result = ERROR_IO_PENDING, .data = { .device_id = save_device, .content_type = 1 } };
		strcpy(save.drive, "save"); strcpy(save.data.file_name, "MAXIMO"); for (int i = 0; title[i]; i++) save.data.display_name[i] = title[i];
		xsdk_xam_prepare(&save.overlapped);
		r = wait_save(xsdk_xam_returned(&save.overlapped, XamContentCreateEx(save_user, save.drive, &save.data, 4 /* abre ou cria */, &save.disposition, &save.license_mask, 0, 0, &save.overlapped)));
	} else { r = wait_save(xsdk_save_unmount(&save)); if (r == ERROR_SUCCESS && save.flush_result != ERROR_SUCCESS && save.flush_result != ERROR_IO_PENDING) r = save.flush_result; }
	if (r != ERROR_SUCCESS) xsdk_log_write("salvar: %s falhou: 0x%08X (extra 0x%08X)", on ? "abrir" : "fechar", (unsigned)r, (unsigned)save.overlapped.extended_error);
	return r == ERROR_SUCCESS;
}
static void choose_storage(void)
{
	static XAM_OVERLAPPED o; static uint32_t device, pressed; char tag[XSDK_XAM_GAMERTAG_BYTES]; HANDLE xam = 0; void *address = NULL;
	main_thread = 1; if (xsdk_xam_signed_in_user(&save_user, tag) != ERROR_SUCCESS) save_user = XSDK_XAM_USER_NONE;
	if (XexGetModuleHandle("xam.xex", &xam) || !NT_SUCCESS(XexGetProcedureAddress(xam, 0x2CB, &address)) || !address) xsdk_log_write("salvar: sem a janela de discos");
	for (int tries = 0; address; tries++) {
		uint32_t r = BUSY; (void)xsdk_system_ui_open(); for (int i = 0; i < 40; i++) show_wait("Escolha onde salvar o jogo");
		for (int i = 0; i < 120 && r == BUSY; i++) {   /* outra janela ainda aberta: insiste */
			device = 0; xsdk_xam_prepare(&o); r = xsdk_xam_returned(&o, ((DeviceSelector)address)(save_user == XSDK_XAM_USER_NONE ? 0xFF : save_user, 1, 0x200 /* mostra mesmo com um disco so */, 1u << 20, &device, &o));
			if (r == BUSY) show_wait("Escolha onde salvar o jogo");
		}
		r = wait_dialog(&o, r, "Escolha onde salvar o jogo"); xsdk_log_write("salvar: janela 0x%08X, disco %u, perfil %u", (unsigned)r, (unsigned)device, (unsigned)save_user);
		if (r == ERROR_SUCCESS && device) {
			save_device = device; if (save_package(1) && save_package(0)) { card_device = save_package; card_open("save:/maximo"); main_thread = 0; return; }
			if (save_user != XSDK_XAM_USER_NONE) { save_user = XSDK_XAM_USER_NONE; if (save_package(1) && save_package(0)) { card_device = save_package; card_open("save:/maximo"); main_thread = 0; return; } }
		} else if (r != ERROR_SUCCESS && r != CANCELLED && r != 0x65B) break;   /* a janela nao funciona neste painel */
		static const uint16_t *buttons[2]; buttons[0] = U16("Escolher de novo"); buttons[1] = U16("Jogar sem salvar"); pressed = 1; for (int i = 0; i < 40; i++) show_wait("");
		r = wait_dialog(&o, xsdk_xam_message_box(save_user == XSDK_XAM_USER_NONE ? 0xFF : save_user, U16("Nenhum disco escolhido"), U16("Sem um disco, o seu progresso n\u00E3o ser\u00E1 salvo."), buttons, 2, &pressed, &o), "");
		if (r != ERROR_SUCCESS || pressed == 1) { xsdk_log_write("salvar: sem disco (0x%08X)", (unsigned)r); card_refuse(); main_thread = 0; return; }
	}
	xsdk_log_write("salvar: usando a pasta do jogo"); card_open("game:/maximo"); main_thread = 0;
}

int main(void)
{
	uint32_t width = 1280, height = 720, address; int shots = 0, count = 0;
	livre = 1; fila_dupla = 6; { FILE *f = fopen("game:/teste.txt", "rb"); if (f) { char t[16] = ""; fread(t, 1, sizeof t - 1, f); fclose(f); show_meter = 1; if (!strncmp(t, "teste", 5)) fila_teste = 1, fila_dupla = 4; else if (t[0] >= '0' && t[0] <= '6') fila_dupla = t[0] - '0'; } }   /* sempre 60 por segundo, sem contador (decisao final). teste.txt: contador na tela e escolha dos nucleos */
	xsdk_log_write("maximo: versao 57 (%s)", livre ? "60 fps" : "30 fps");
	if (fail("gpu_open", xsdk_gpu_open()) || fail("text_open", xsdk_text_open()) || !gpu_init()) return 1;
	headless = fail("present_open", xsdk_present_open(XSDK_DISPLAY_720P, livre ? 3 : 2, 1, &width, &height));
	xsdk_log_write("maximo: placa pronta, video %ux%u", (unsigned)width, (unsigned)height);
	card_wait(); hd_open("game:/texturas.bin");
	HANDLE thread, snd, hdt;
	if (fail("som", xsdk_thread_create_on(&snd, 64 << 10, sound_thread, NULL, 0)) || fail("som (leitura)", xsdk_thread_create_on(&snd, 64 << 10, sound_reader, NULL, 3))) return 1;
	if (fail("thread", xsdk_thread_create_on(&thread, GAME_STACK, game_thread, NULL, 2))) return 1;
	if (hd_on) fail("texturas HD", xsdk_thread_create_on(&hdt, 64 << 10, hd_reader, NULL, 5));
	while (!game_done) {
		if (!gpu_pending()) { if (ask_storage) { choose_storage(); __sync_synchronize(); ask_storage = 0; } else xsdk_thread_sleep(1); continue; }
		if (headless) {
			static const uint32_t demo[] = { 2100, 2660, 3130, 3700 }, rerun[] = { 3000, 5300, 6000, 6500 }; const uint32_t *when = replay ? rerun : demo; const int last = 4;
			if (shots < last && hw_stats.vblanks >= when[shots] + (replay ? 0 : script_lag)) gpu_shot(shots++); else gpu_shot(-1);
			if (shots == last && ++count > 20) quit = 1;
			continue;
		}
		{ const uint64_t t0 = ticks(); if (fail("present_begin", xsdk_present_begin(&address, TIMEOUT_MS))) break; prof.w_tela += ticks() - t0; }
		{ const uint64_t t0 = ticks(); gpu_draw(width, height); gpu_ticks += ticks() - t0; }
		if (show_meter) {                                /* quadros novos mostrados, contados a cada meio segundo */
			static uint64_t from; static int shown; static char line[24] = ""; const uint64_t t = ticks(); if (!from) from = t; shown++;
			if (t - from >= TB_HZ / 2) { snprintf(line, sizeof line, fila_teste ? "%.0f fps  %d" : "%.0f fps", (double)((float)shown * (float)TB_HZ / (float)(t - from)), fila_dupla); from = t; shown = 0; }
			xsdk_text_draw(20, 40, 1, 0xFF60FF60, line);
		}
		xsdk_gpu_resolve(address, width, height, PRETO);
		xsdk_present_end();
		if (!count++) xsdk_log_write("maximo: primeiro quadro exibido");
	}
	gpu_stop = 1; const int asked = quit; quit = 1; if (!headless) rumble();
	for (int i = 0; i < 300 && !game_done; i++) xsdk_thread_sleep(10);
	for (int i = 0; !asked && !headless && i < 600; i++) {   /* fim inesperado: motivo na tela por 10 s */
		if (!NT_SUCCESS(xsdk_present_begin(&address, TIMEOUT_MS))) break;
		xsdk_gpu_set_target(width, height); xsdk_text_draw(80, 300, 2, 0xFFFF6060, "O jogo parou:"); xsdk_text_draw(80, 350, 2, 0xFFFFFFFF, result);
		xsdk_gpu_resolve(address, width, height, PRETO); xsdk_present_end();
	}
	for (int i = 0; i < 100 && !snd_closed; i++) xsdk_thread_sleep(10);   /* o som fecha antes de voltar ao painel */
	xsdk_text_close(); if (!headless) xsdk_present_close(); xsdk_gpu_close();
	xsdk_log_write("maximo: fim");
	return 0;
}

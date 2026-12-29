/* Desenha os lotes do GS na placa de video do Xbox 360. */
#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <altivec.h>
#undef bool
#undef vector
#undef pixel
#define bool _Bool
#include <string.h>
#include "maximo_shaders.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/shader.h"
#include "xsdk/texture.h"
#include "xsdk/thread.h"
#include "gfx.h"
#include "hd.h"
#include "sistema.h"
#include "gpu.h"

enum { STRIDE = sizeof(GVtx), FRAMES = 3, RINGS = 3, BATCH = 65535 / 3 * 3 };
static XsdkShader vs, fs, fog, smooth; static XsdkSamplerState samplers[8], nearest; static XsdkDepthStencilState depths[6 * GS_COUNT]; static XsdkBlendState blends[2 * GB_COUNT];
static XsdkTexture tex[GFX_TEXTURES + GFX_VIDEO + 1], scene, depth_copy, flat_scene, target[GFX_TARGETS + 1], shot; static volatile uint8_t dirty[GFX_TEXTURES + GFX_VIDEO + 1]; static uint32_t tex_bytes;
static GFrame frames[FRAMES]; static volatile uint32_t submitted, drawn; static uint32_t taken;
static volatile uint32_t *ring[RINGS], *iring[RINGS]; static uint32_t ibase;
volatile uint32_t gpu_nv, gpu_ni; volatile int gpu_stop, gpu_smooth = 1; static volatile uint32_t *clocks; static float busy; float gpu_busy(void) { return busy; } static float gap; float gpu_gap(void) { return gap; }

static bool bad(const char *what, NTSTATUS s) { if (NT_SUCCESS(s)) return false; xsdk_log_write("gpu: %s: 0x%08X", what, (unsigned)s); return true; }

/* ---- lado do jogo ---- */
int gfx_tex_create(int slot, int w, int h, const u32 *argb)
{
	if (tex_bytes > 96u << 20 || !NT_SUCCESS(xsdk_texture_create(&tex[slot], XSDK_FORMAT_A8R8G8B8, (uint32_t)w, (uint32_t)h, 1, true))) return 0;
	xsdk_texture_upload(&tex[slot], 0, argb, (uint32_t)w * 4);
	tex_bytes += tex[slot].size_bytes; __sync_synchronize(); dirty[slot] = 1;
	return 1;
}
int gfx_video(int slot, int w, int h, const u32 *argb)
{
	static int made[GFX_VIDEO + 1], mw, mh;
	if (slot < 0 || slot < GFX_VIDEO && (w != mw || h != mh)) { for (int i = 0; i < GFX_VIDEO + (slot < 0); i++) if (made[i]) { gfx_tex_free(GFX_TEXTURES + i); made[i] = 0; } mw = w; mh = h; if (slot < 0) return 1; }
	if (!made[slot]) return made[slot] = gfx_tex_create(GFX_TEXTURES + slot, w, h, argb);
	xsdk_texture_upload(&tex[GFX_TEXTURES + slot], 0, argb, (uint32_t)w * 4); __sync_synchronize(); dirty[GFX_TEXTURES + slot] = 1; return 1;
}
/* Texturas HD: DXT5 com todos os niveis. Quem le do disco cria e publica; quem desenha usa se estiver pronta. */
static XsdkTexture hdt[GFX_TEXTURES]; static volatile uint8_t hd_state[GFX_TEXTURES];   /* 1 pronta, 2 pronta e ainda nao vista pela placa */
int gfx_hd_put(int slot, int w, int h, int levels, const u8 *dxt5, u32 bytes)
{
	XsdkTexture t; (void)bytes; if (!NT_SUCCESS(xsdk_texture_create(&t, XSDK_FORMAT_DXT5, (uint32_t)w, (uint32_t)h, (uint32_t)levels, true))) return 0;
	for (int i = 0; i < levels; i++) { const uint32_t bw = (uint32_t)(w + 3) / 4, bh = (uint32_t)(h + 3) / 4; xsdk_texture_upload(&t, (uint32_t)i, dxt5, bw * 16); dxt5 += bw * bh * 16; w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1; }
	hdt[slot] = t; __sync_synchronize(); hd_state[slot] = 2; return 1;
}
void gfx_hd_drop(int slot) { hd_state[slot] = 0; __sync_synchronize(); xsdk_texture_free(&hdt[slot]); }
void gfx_tex_free(int slot) { tex_bytes -= tex[slot].size_bytes; xsdk_texture_free(&tex[slot]); }
/* Tres quadros: um enchendo, um pronto e um sendo lido. O jogo espera se adiantar demais. */
GFrame *gfx_next(void)
{
	if (taken - drawn >= FRAMES - 1) { const uint64_t t0 = ticks(); while (taken - drawn >= FRAMES - 1 && !gpu_stop) xsdk_thread_sleep(1); prof.gs -= ticks() - t0; prof.w_placa += ticks() - t0; }   /* espera pela tela nao e trabalho dos lotes */
	GFrame *f = &frames[taken++ % FRAMES]; f->nv = f->ni = f->nc = 0; return f;
}
void gfx_submit(GFrame *f) { (void)f; __sync_synchronize(); submitted++; }

/* ---- lado do desenho ---- */
bool gpu_init(void)
{
	static const XsdkVertexElement layout[] = { { .usage = XSDK_USAGE_POSITION, .format = XSDK_VERTEX_FLOAT3, .offset_bytes = 0 },
		{ .usage = XSDK_USAGE_COLOR, .format = XSDK_VERTEX_UBYTE4N, .offset_bytes = 12 }, { .usage = XSDK_USAGE_TEXCOORD, .format = XSDK_VERTEX_FLOAT3, .offset_bytes = 16 } };
	static const u32 white = 0x80808080u; static u32 whites[32 * 32];
	if (bad("vert", xsdk_shader_load(&vs, tela_vert.container, tela_vert.container_bytes)) || bad("frag", xsdk_shader_load(&fs, tela_frag.container, tela_frag.container_bytes)) ||
		bad("neblina", xsdk_shader_load(&fog, neblina_frag.container, neblina_frag.container_bytes)) || bad("suave", xsdk_shader_load(&smooth, suave_frag.container, suave_frag.container_bytes)) || bad("cena lisa", xsdk_texture_create(&flat_scene, XSDK_FORMAT_A8R8G8B8, 1280, 720, 1, true)) || bad("profundidade", xsdk_texture_create(&depth_copy, XSDK_FORMAT_D24S8, 1280, 720, 1, true)) ||
		bad("layout", xsdk_shader_set_vertex_layout(&vs, layout, 3, (const uint32_t[]){ STRIDE })) || bad("cena", xsdk_texture_create(&scene, XSDK_FORMAT_A8R8G8B8, 1280, 720, 1, true))) return false;
	for (int i = 1; i <= GFX_TARGETS; i++) if (bad("alvo", xsdk_texture_create(&target[i], XSDK_FORMAT_A8R8G8B8, GFX_TARGET_SIZE, GFX_TARGET_SIZE, 1, true))) return false;
	{ const XsdkSampler s = { .mag_filter = XSDK_FILTER_POINT, .min_filter = XSDK_FILTER_POINT, .mip_filter = XSDK_FILTER_POINT, .address_u = XSDK_ADDRESS_CLAMP, .address_v = XSDK_ADDRESS_CLAMP }; xsdk_texture_sampler_state(&nearest, &s); }
	for (int i = 0; i < 32 * 32; i++) whites[i] = white;
	if (!gfx_tex_create(GTEX_WHITE, 32, 32, whites)) { xsdk_log_write("gpu: sem textura branca"); return false; }
	for (uint32_t i = 0; i < 8; i++) {                   /* 4 a 7: texturas HD, com niveis menores e filtro anisotropico */
		const XsdkSampler s = { .mag_filter = XSDK_FILTER_LINEAR, .min_filter = XSDK_FILTER_LINEAR, .mip_filter = i & 4 ? XSDK_FILTER_LINEAR : XSDK_FILTER_POINT, .max_anisotropy = i & 4 ? 4 : 0, .address_u = i & 1 ? XSDK_ADDRESS_CLAMP : XSDK_ADDRESS_WRAP, .address_v = i & 2 ? XSDK_ADDRESS_CLAMP : XSDK_ADDRESS_WRAP };
		xsdk_texture_sampler_state(&samplers[i], &s);
	}
	for (uint32_t i = 0; i < 6 * GS_COUNT; i++) {        /* escrita de z + 2 * comparacao + 6 * estencil */
		static const uint32_t compare[3] = { XSDK_COMPARE_ALWAYS, XSDK_COMPARE_GREATER_EQUAL, XSDK_COMPARE_GREATER }, pass[GS_COUNT] = { XSDK_STENCIL_KEEP, XSDK_STENCIL_INCREMENT_WRAP, XSDK_STENCIL_DECREMENT_WRAP, XSDK_STENCIL_ZERO };
		const uint32_t st = i / 6; const XsdkDepthStencil d = { .depth_test = true, .depth_write = i & 1, .depth_compare = compare[i / 2 % 3], .stencil_test = st != GS_NONE, .stencil_compare = st == GS_TEST ? XSDK_COMPARE_NOT_EQUAL : XSDK_COMPARE_ALWAYS,
			.stencil_fail = XSDK_STENCIL_KEEP, .stencil_depth_fail = XSDK_STENCIL_KEEP, .stencil_pass = pass[st], .stencil_reference = 0, .stencil_read_mask = 0xFF, .stencil_write_mask = 0xFF };
		xsdk_gpu_depth_stencil_state(&depths[i], &d);
	}
	for (uint32_t i = 0; i < 2 * GB_COUNT; i++) {
		const uint32_t m = i % GB_COUNT; const XsdkBlend b = { .color_source = m == GB_DARK ? XSDK_BLEND_ZERO : m == GB_LIGHT ? XSDK_BLEND_DST_COLOR : m && m != GB_SUB ? XSDK_BLEND_SRC_ALPHA : XSDK_BLEND_ONE, .color_dest = m == GB_ALPHA || m == GB_DARK ? XSDK_BLEND_ONE_MINUS_SRC_ALPHA : m == GB_ADD || m == GB_LIGHT || m == GB_SUB ? XSDK_BLEND_ONE : XSDK_BLEND_ZERO, .color_op = m == GB_SUB ? XSDK_BLEND_OP_REVERSE_SUBTRACT : XSDK_BLEND_OP_ADD,
			.alpha_source = XSDK_BLEND_ONE, .alpha_dest = XSDK_BLEND_ZERO, .alpha_op = XSDK_BLEND_OP_ADD, .write_mask = i >= GB_COUNT ? XSDK_WRITE_ALL : 0 };
		xsdk_gpu_blend_state(&blends[i], &b);
	}
	for (int i = 0; i < FRAMES; i++) { frames[i].v = memalign(128, sizeof(GVtx) * (GFX_MAXV + GFX_SLACK)); frames[i].c = malloc(sizeof(GCmd) * GFX_MAXC); frames[i].ix = memalign(128, 4 * GFX_MAXV + 256); if (!frames[i].v || !frames[i].c || !frames[i].ix) { xsdk_log_write("gpu: sem memoria"); return false; } }
	for (int i = 0; i < RINGS; i++) if (!(ring[i] = xsdk_gpu_alloc((GFX_MAXV + GFX_SLACK) * STRIDE)) || !(iring[i] = xsdk_gpu_alloc(4 * GFX_MAXV + 256))) { xsdk_log_write("gpu: sem memoria de vertices"); return false; }
	if (!(clocks = xsdk_gpu_alloc(4096))) { xsdk_log_write("gpu: sem relogio"); return false; }
	for (int i = 0; i < 1024; i++) clocks[i] = 0;
	xsdk_gpu_set_depth_clear(0.0f, 0);
	return true;
}

static void begin(uint32_t w, uint32_t h, int offscreen)
{
	const float k[4] = { 1.0f, 0, 0, 0 }; (void)offscreen;
	xsdk_gpu_set_target(w, h); xsdk_gpu_set_scissor(0, 0, w, h);
	xsdk_gpu_set_shaders(&vs, &fs); xsdk_built_shader_set_literals(&tela_vert); xsdk_built_shader_set_literals(&tela_frag); xsdk_gpu_set_vertex_constants(TELA_VERT_PUSH, k, 1);
}

bool gpu_pending(void) { return submitted != drawn; }

static const XsdkTexture *texture_of(uint32_t t) { return t == GTEX_SCENE ? &scene : t > GTEX_TARGET && t <= GTEX_TARGET + GFX_TARGETS ? &target[t - GTEX_TARGET] : &tex[t]; }
/* Onde a cena 3D acaba e comecam placar, menus e textos: ali as bordas sao suavizadas, para as letras ficarem nitidas. nc: nada a suavizar. */
static uint32_t scene_end(const GFrame *f)
{
	uint32_t i, k, end = f->nc; bool deep = false;
	for (i = f->nc; i-- > 0;) {
		const GCmd *c = &f->c[i]; const GVtx *v = f->v + c->first; bool flat = !c->copy && !c->target && c->tex < GFX_TEXTURES;
		for (k = 0; flat && k < c->count; k += 1 + c->count / 8) flat = v[k].q == 1.0f && (v[k].z == 0.0f && !c->tex || v[k].z >= 0.2f && v[k].z <= 0.42f);
		if (!flat) break;
		end = i;
	}
	for (i = 0; i < end && !deep; i++) { const GCmd *c = &f->c[i]; deep = !c->copy && !c->target && c->depth_write && f->v[c->first].q != 1.0f; }
	return deep ? end : ~0u;
}
/* O jogo limpa a profundidade com um retangulo na tela toda, em z 0, sem testar. A placa so rejeita o que esta escondido ANTES de pintar (Hi-Z) enquanto ninguem grava profundidade sem testar
 * (docs/HARDWARE.md do xsdk, milestone 30): esse retangulo, primeiro comando de todo quadro, desligava isso no quadro inteiro. */
static bool clears_depth(const GFrame *f, const GCmd *c)
{
	const GVtx *v = f->v + c->first; bool l = false, r = false, t = false, b = false;
	if (!c->depth_write || c->depth != GZ_ALWAYS || c->icount || c->count != 6 || c->target || c->stencil || c->aref >= 0) return false;
	for (int k = 0; k < 6; k++) { if (v[k].z != 0.0f) return false; l |= v[k].x <= -1.0f; r |= v[k].x >= 1.0f; t |= v[k].y >= 1.0f; b |= v[k].y <= -1.0f; }
	return l && r && t && b;
}
/* Limpa profundidade e estencil pela copia da placa, que tambem prepara o Hi-Z; a cor fica se keep. ~0,3 ms. */
static void clean_depth(uint32_t width, uint32_t height, bool keep)
{
	begin(width, height, 0); xsdk_gpu_set_resolve_clears(!keep, true); xsdk_gpu_resolve_texture(&flat_scene, 0xFF000000); xsdk_gpu_set_resolve_clears(true, true);
}
/* Desenha os comandos de um alvo (0: tela). */
static void draw_commands(const GFrame *f, uint32_t base, int where, uint32_t width, uint32_t height)
{
	const uint32_t post = !where && gpu_smooth ? scene_end(f) : ~0u;
	int blend = -1, depth = -1, samp = -1, texture = -1; float k0 = 9, k1 = 9, k2 = 9, k3 = 9; bool fogged = false, wrote = false;   /* wrote: ha profundidade gravada desde a ultima limpeza */
	begin(width, height, where);
	for (uint32_t i = 0; i <= f->nc; i++) {
		if (i == post) {                                 /* copia a cena e a redesenha por cima, com as bordas misturadas; estencil e profundidade ficam */
			xsdk_gpu_set_resolve_clears(false, false); xsdk_gpu_resolve_texture(&flat_scene, 0xFF000000); xsdk_gpu_set_resolve_clears(true, true);
			begin(width, height, where); xsdk_gpu_set_shaders(&vs, &smooth); xsdk_built_shader_set_literals(&suave_frag);
			xsdk_gpu_set_blend(&blends[GB_NONE + GB_COUNT]); xsdk_gpu_set_depth_stencil(&depths[0]); xsdk_gpu_set_texture(SUAVE_FRAG_SAMPLER_0_0, &flat_scene, &samplers[3]);
			xsdk_gpu_set_vertices(0, base + f->nv * STRIDE, 6 * STRIDE); xsdk_gpu_draw(XSDK_PRIMITIVE_TRIANGLE_LIST, 6);
			xsdk_gpu_set_shaders(&vs, &fs); xsdk_built_shader_set_literals(&tela_frag); blend = depth = samp = texture = -1; k0 = 9; fogged = false;
		}
		if (i == f->nc) break;
		const GCmd *c = &f->c[i];
		if (c->target != where) continue;
		if (c->copy) {                                   /* copia a tela sem apagar o que ja foi desenhado */
			xsdk_gpu_set_resolve_clears(false, false); xsdk_gpu_resolve_texture(&scene, 0xFF000000); xsdk_gpu_set_resolve_clears(true, true);
			begin(width, height, where); blend = depth = samp = texture = -1; k0 = 9; continue;
		}
		int depth_write = c->depth_write;
		if (!where && depth_write && clears_depth(f, c)) {
			if (!wrote) depth_write = 0;                 /* ja esta limpa: so a cor */
			else if (!c->color_write && f->nc - i > 40) { clean_depth(width, height, true); begin(width, height, 0); blend = depth = samp = texture = -1; k0 = 9; fogged = wrote = false; continue; }   /* depois do ceu; a do fim, antes do placar, fica como o jogo fez */
		}
		if (depth_write) wrote = true;
		const bool is_fog = c->tex == GTEX_FOG;
		if (is_fog != fogged) {
			if (is_fog) { xsdk_gpu_set_resolve_clears(false, false); xsdk_gpu_resolve_depth_texture(&depth_copy); xsdk_gpu_set_resolve_clears(true, true); begin(width, height, where); blend = depth = -1; }
			xsdk_gpu_set_shaders(&vs, is_fog ? &fog : &fs); xsdk_built_shader_set_literals(is_fog ? &neblina_frag : &tela_frag);
			if (is_fog) { xsdk_gpu_set_texture(NEBLINA_FRAG_SAMPLER_0_0, &depth_copy, &nearest); if (dirty[c->lut]) { dirty[c->lut] = 0; xsdk_gpu_invalidate(tex[c->lut].address, tex[c->lut].size_bytes); } xsdk_gpu_set_texture(NEBLINA_FRAG_SAMPLER_0_1, &tex[c->lut], &nearest); }
			fogged = is_fog; samp = texture = -1; k0 = 9;
		}
		const int b = c->blend + GB_COUNT * c->color_write, d = depth_write + 2 * c->depth + 6 * c->stencil, s = c->clamp_s + 2 * c->clamp_t; const float r = c->aref < 0 ? -1.0f : ((float)c->aref + 0.5f) / 255.0f, a = c->tcc, l = c->blend == GB_LIGHT, w = c->green;
		if (b != blend) { xsdk_gpu_set_blend(&blends[b]); blend = b; }
		if (d != depth) { xsdk_gpu_set_depth_stencil(&depths[d]); depth = d; }
		if (!is_fog && (c->tex != texture || s != samp)) {
			const bool fine = c->tex && c->tex < GFX_TEXTURES && hd_state[c->tex]; const XsdkTexture *t = fine ? &hdt[c->tex] : texture_of(c->tex);
			if (fine && hd_state[c->tex] == 2) { hd_state[c->tex] = 1; xsdk_gpu_invalidate(t->address, t->size_bytes); }
			if (c->tex <= GFX_TEXTURES + GFX_VIDEO && dirty[c->tex]) { dirty[c->tex] = 0; xsdk_gpu_invalidate(t->address, t->size_bytes); }
			xsdk_gpu_set_texture(TELA_FRAG_SAMPLER_0_0, t, &samplers[fine ? s + 4 : s]); texture = c->tex; samp = s;
		}
		if (!is_fog && (r != k0 || a != k1 || l != k2 || w != k3)) { const float k[4] = { r, a, l, w }; xsdk_gpu_set_pixel_constants(TELA_FRAG_PUSH, k, 1); k0 = r; k1 = a; k2 = l; k3 = w; }
		if (c->icount) {
			xsdk_gpu_set_vertices(0, base, f->nv * STRIDE);
			for (uint32_t at = 0; at < c->icount; at += BATCH) xsdk_gpu_draw_indexed(XSDK_PRIMITIVE_TRIANGLE_LIST, ibase + (c->ifirst + at) * 4, c->icount - at < BATCH ? c->icount - at : BATCH, true);
			continue;
		}
		for (uint32_t at = 0; at < c->count; at += BATCH) {
			const uint32_t n = c->count - at < BATCH ? c->count - at : BATCH;
			xsdk_gpu_set_vertices(0, base + (c->first + at) * STRIDE, n * STRIDE); xsdk_gpu_draw(XSDK_PRIMITIVE_TRIANGLE_LIST, n);
		}
	}
}

/* Desenha o proximo quadro do jogo no alvo atual. */
void gpu_redraw(uint32_t width, uint32_t height) { if (!drawn) return; drawn--; gpu_draw(width, height); }
void gpu_draw(uint32_t width, uint32_t height)
{
	static uint32_t turn; const GFrame *f = &frames[drawn % FRAMES]; volatile uint32_t *dst = ring[turn++ % RINGS]; const uint32_t base = xsdk_gpu_address(dst);
	{ const uint8_t *src = (const uint8_t *)f->v; uint8_t *out = (uint8_t *)dst; for (uint32_t n = f->nv * STRIDE, i = 0; i < n; i += 32) { __builtin_prefetch(src + i + 512); vec_st(vec_ld(0, src + i), 0, out + i); vec_st(vec_ld(16, src + i), 16, out + i); } }
	{ const uint8_t *src = (const uint8_t *)f->ix; uint8_t *out = (uint8_t *)iring[(turn - 1) % RINGS]; ibase = xsdk_gpu_address(iring[(turn - 1) % RINGS]); for (uint32_t n = f->ni * 4, i = 0; i < n; i += 32) { __builtin_prefetch(src + i + 512); vec_st(vec_ld(0, src + i), 0, out + i); vec_st(vec_ld(16, src + i), 16, out + i); } if (f->ni) xsdk_gpu_invalidate(ibase, f->ni * 4); }
	{   /* seis vertices a mais: a tela inteira, para o passo das bordas (o anel tem folga) */
		volatile uint32_t *q = dst + f->nv * (STRIDE / 4); static const uint8_t o[6] = { 0, 1, 2, 2, 1, 3 };
		for (int k = 0; k < 6; k++, q += STRIDE / 4) { const float r = (float)(o[k] & 1), b = (float)(o[k] >> 1); const union { float f; uint32_t u; } p[4] = { { r * 2 - 1 }, { 1 - b * 2 }, { r }, { b } }; q[0] = p[0].u; q[1] = p[1].u; q[2] = 0; q[3] = 0x80808080u; q[4] = p[2].u; q[5] = p[3].u; q[6] = 0x3F800000u; q[7] = 0; }
	}
	xsdk_gpu_invalidate(base, (f->nv + 6) * STRIDE);
	const uint32_t mark = turn % 8 * 8, was = (turn + 2) % 8 * 8;   /* relogio da placa: seis quadros atras ja terminou */
	{ const uint64_t a = xsdk_gpu_clock_value(clocks + was), b = xsdk_gpu_clock_value(clocks + was + 4); if (b > a) busy = busy * 0.95f + (float)(b - a) / 498750.0f * 0.05f;
		const uint64_t z = xsdk_gpu_clock_value(clocks + (turn + 1) % 8 * 8 + 4); if (a > z && a - z < 50000000u) gap = gap * 0.95f + (float)(a - z) / 498750.0f * 0.05f; }
	xsdk_gpu_write_clock(xsdk_gpu_address(clocks) + mark * 4, true);
	/* Primeiro os alvos fora da tela (a memoria da placa e a mesma), depois a tela. */
	bool offscreen = false;
	for (int t = 1; t <= GFX_TARGETS; t++) {
		bool used = false; for (uint32_t i = 0; i < f->nc && !used; i++) used = f->c[i].target == t;
		if (!used) continue;
		offscreen = true;
		draw_commands(f, base, t, GFX_TARGET_SIZE, GFX_TARGET_SIZE);
		xsdk_gpu_set_resolve_clears(true, false); xsdk_gpu_resolve_texture(&target[t], 0xFF000000); xsdk_gpu_set_resolve_clears(true, true);
	}
	if (offscreen) clean_depth(width, height, false);    /* os alvos dividem a memoria da placa com a tela e desligam o Hi-Z */
	draw_commands(f, base, 0, width, height);
	xsdk_gpu_set_scissor(0, 0, width, height); xsdk_gpu_write_clock(xsdk_gpu_address(clocks) + (mark + 4) * 4, true);
	gpu_nv = f->nv; gpu_ni = f->ni; __sync_synchronize(); drawn++;
}

/* Sem tela (Xenia): desenha em uma textura e grava em game:/fotoN.ppm. */
void gpu_shot(int n)
{
	static uint32_t row[1280]; char name[32]; FILE *f;
	if (!shot.texels && bad("foto", xsdk_texture_create(&shot, XSDK_FORMAT_A8R8G8B8, 1280, 720, 1, true))) return;
	gpu_draw(1280, 720); xsdk_gpu_resolve_texture(&shot, 0xFF000000);
	const uint32_t fence = xsdk_gpu_fence();
	if (bad("espera", xsdk_gpu_wait(fence, 5000)) || n < 0) return;
	snprintf(name, sizeof name, "game:/foto%d.ppm", n); f = fopen(name, "wb"); if (!f) return;
	fprintf(f, "P6 1280 720 255\n");
	for (uint32_t y = 0; y < 720; y++) { static uint8_t out[1280 * 3]; xsdk_texture_download_rows(&shot, 0, y, 1, row, sizeof row); for (int x = 0; x < 1280; x++) { out[x * 3] = row[x] >> 16; out[x * 3 + 1] = row[x] >> 8; out[x * 3 + 2] = row[x]; } fwrite(out, 1, sizeof out, f); }
	fclose(f); xsdk_log_write("gpu: foto %d gravada", n);
}

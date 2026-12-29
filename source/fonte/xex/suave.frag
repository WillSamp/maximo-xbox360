#version 450
// Suaviza bordas (FXAA simples, de Timothy Lottes, dominio publico): onde o brilho muda de repente, mistura ao longo da borda. Pega tambem folhas e cercas recortadas por alfa.
layout(location = 0) in vec3 v_stq;
layout(location = 1) in vec4 v_color;
layout(location = 0) out vec4 o_color;
layout(set = 0, binding = 0) uniform sampler2D u_scene;
const vec2 PX = vec2(1.0 / 1280.0, 1.0 / 720.0);
const vec3 LUMA = vec3(0.299, 0.587, 0.114);
void main()
{
	vec2 p = (floor(v_stq.xy * vec2(1280.0, 720.0) + 0.25) + 0.5) * PX;   // centro exato do ponto, venha a coordenada no canto ou no meio dele: fora disso o filtro linear borra a tela toda
	vec3 m = texture(u_scene, p).rgb;
	float nw = dot(texture(u_scene, p + vec2(-1.0, -1.0) * PX).rgb, LUMA), ne = dot(texture(u_scene, p + vec2(1.0, -1.0) * PX).rgb, LUMA);
	float sw = dot(texture(u_scene, p + vec2(-1.0, 1.0) * PX).rgb, LUMA), se = dot(texture(u_scene, p + vec2(1.0, 1.0) * PX).rgb, LUMA), c = dot(m, LUMA);
	float lo = min(c, min(min(nw, ne), min(sw, se))), hi = max(c, max(max(nw, ne), max(sw, se)));
	float t = max(0.045, hi * 0.22), edge = clamp((hi - lo - t) / t, 0.0, 1.0);   // so contraste de borda; o detalhe das texturas fica
	vec3 r = m;
	if (edge > 0.0) {                                    // a maior parte da tela nao tem borda: ali para por aqui
		vec2 d = vec2((sw + se) - (nw + ne), (nw + sw) - (ne + se));
		float soft = max((nw + ne + sw + se) * 0.03125, 0.0078125);
		d = clamp(d / (min(abs(d.x), abs(d.y)) + soft), vec2(-8.0), vec2(8.0)) * PX;
		vec3 a = 0.5 * (texture(u_scene, p - d * 0.16666667).rgb + texture(u_scene, p + d * 0.16666667).rgb);
		vec3 b = a * 0.5 + 0.25 * (texture(u_scene, p - d * 0.5).rgb + texture(u_scene, p + d * 0.5).rgb);
		float l = dot(b, LUMA);
		r = (l < lo || l > hi) ? a : b;
	}
	o_color = vec4(mix(m, r, edge), 1.0);
}

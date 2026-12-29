#version 450
// Modulacao do GS: 128 vale 1,0. k.x: limite do teste de alfa (negativo: sem teste); k.y: 1 usa o alfa da textura; k.z: 1 escreve o alfa no lugar da cor (mistura Cd*As + Cd); k.w: 1 le o alfa da textura no verde.
layout(location = 0) in vec3 v_stq;
layout(location = 1) in vec4 v_color;
layout(location = 0) out vec4 o_color;
layout(push_constant) uniform Push { vec4 k; } pc;
layout(set = 0, binding = 0) uniform sampler2D u_texture;
void main()
{
	vec4 t = texture(u_texture, v_stq.xy / v_stq.z) * 1.9921875;
	t.a = mix(t.a, t.g, pc.k.w);
	float a = v_color.a * mix(1.0, t.a, pc.k.y);
	if (a <= pc.k.x) discard;
	o_color = vec4(min(mix(v_color.rgb * t.rgb, vec3(a * 1.9921875), pc.k.z), vec3(1.0)), min(a * 1.9921875, 1.0));
}

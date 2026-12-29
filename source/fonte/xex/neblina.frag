#version 450
// Neblina do jogo: a profundidade da cena (24 bits), sem os 8 bits baixos, escolhe na tabela (128 distancias) a cor e quanto dela cobre o pixel. 128 vale 1,0.
layout(location = 0) in vec3 v_stq;
layout(location = 1) in vec4 v_color;
layout(location = 0) out vec4 o_color;
layout(set = 0, binding = 0) uniform sampler2D u_depth;
layout(set = 0, binding = 1) uniform sampler2D u_table;
void main() {
	float n = min(floor(texture(u_depth, v_stq.xy).r * 65536.0), 127.0);
	vec4 t = texture(u_table, vec2((n + 0.5) / 128.0, 0.5)) * 1.9921875;
	o_color = vec4(min(v_color.rgb * t.rgb, vec3(1.0)), min(t.a * v_color.a * 1.9921875, 1.0));
}

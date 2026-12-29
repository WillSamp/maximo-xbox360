#version 450
// pos.x: escala horizontal (0,75 na tela larga, 1 nos alvos fora da tela).
// Vertice de um lote (GVtx). Entradas pela convencao do xsdk: 0 posicao, 1 cor, 2 textura.
layout(location = 0) in vec3 a_position;
layout(location = 1) in vec4 a_color;
layout(location = 2) in vec3 a_stq;
layout(location = 0) out vec3 v_stq;
layout(location = 1) out vec4 v_color;
layout(push_constant) uniform Push { vec4 k; } pos;
void main() { gl_Position = vec4(a_position.x * pos.k.x, a_position.y, a_position.z, 1.0); v_stq = a_stq; v_color = a_color.zyxw; }   // o byte mais baixo da palavra 0xAARRGGBB e o azul

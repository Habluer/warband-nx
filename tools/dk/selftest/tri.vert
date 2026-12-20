#version 450
layout(location = 0) in vec2 inPos;
layout(location = 0) out vec3 color;
void main() { gl_Position = vec4(inPos, 0.0, 1.0); color = vec3(inPos * 0.5 + 0.5, 0.5); }

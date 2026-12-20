#version 460
// Same math as the GLSL 1.10 Warband-style vertex shader used on the Mesa path.
layout (location = 0) in vec3 inPosition;
layout (location = 1) in vec3 inNormal;
layout (location = 2) in vec2 inTexCoord;
layout (location = 0) out vec2 Tex;
layout (location = 1) out vec4 Color;
layout (std140, binding = 0) uniform Draw
{
    mat4 matWorldViewProj;
    vec4 vMaterialColor;
} u;

void main()
{
    gl_Position = u.matWorldViewProj * vec4(inPosition, 1.0);
    float l = max(dot(inNormal, vec3(0.3, 0.8, 0.5)), 0.2);
    Color = u.vMaterialColor * l;
    Tex = inTexCoord;
}

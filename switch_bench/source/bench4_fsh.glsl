#version 460
layout (location = 0) in vec2 Tex;
layout (location = 1) in vec4 Color;
layout (location = 0) out vec4 outColor;
layout (binding = 0) uniform sampler2D diffuse_texture;

void main()
{
    outColor = texture(diffuse_texture, Tex) * Color * 4.0 / 4.0;
}

#version 450
/* Show a texture exactly as stored. SDL's own shader would gamma-convert the
 * float dye textures. */

layout(location = 0) in vec4 v_color;
layout(location = 1) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

layout(set = 2, binding = 0) uniform sampler2D u_texture;

void main()
{
    o_color = vec4(texture(u_texture, v_uv).rgb, 1.0);
}

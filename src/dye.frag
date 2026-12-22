#version 450
/* Dye advection: fluid2d_advect_dye() on the GPU. */

layout(location = 0) in vec4 v_color;
layout(location = 1) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

layout(set = 2, binding = 0) uniform sampler2D u_dye;        /* last frame */
layout(set = 2, binding = 1) uniform sampler2D u_velocity;   /* cells/second */

layout(set = 3, binding = 0) uniform Step {
    float dt;
    float scale;    /* dye texels per flow cell */
    float frame;    /* changes every step, to vary the dither */
};

/* Catmull-Rom weights for the four samples around a fraction t. */
vec4 cubic_weights(float t)
{
    return vec4(t * (-0.5 + t * (1.0 - 0.5 * t)),
                1.0 + t * t * (-2.5 + 1.5 * t),
                t * (0.5 + t * (2.0 - 1.5 * t)),
                t * t * (-0.5 + 0.5 * t));
}

void main()
{
    ivec2 size = textureSize(u_dye, 0);
    ivec2 last = size - 1;

    /* Pull from upstream, bicubically. */
    vec2 v = texture(u_velocity, v_uv).xy;
    vec2 from = clamp(floor(v_uv * vec2(size)) - v * dt * scale,
                      vec2(0.0), vec2(last));
    ivec2 base = ivec2(from);
    vec4 wx = cubic_weights(from.x - float(base.x));
    vec4 wy = cubic_weights(from.y - float(base.y));

    vec3 sum = vec3(0.0), lo = vec3(1.0), hi = vec3(0.0);
    for (int m = 0; m < 4; m++) {
        for (int n = 0; n < 4; n++) {
            ivec2 at = clamp(base + ivec2(n - 1, m - 1), ivec2(0), last);
            /* Splats only add, so cap the dye at full strength here. */
            vec3 c = min(texelFetch(u_dye, at, 0).rgb, vec3(1.0));
            sum += wy[m] * wx[n] * c;
            if ((m == 1 || m == 2) && (n == 1 || n == 2)) {
                lo = min(lo, c);
                hi = max(hi, c);
            }
        }
    }
    /* Limited to the four nearest cells, so sharp edges do not ring. */
    vec3 result = clamp(sum, lo, hi);

    /* The target holds half floats and rounds down, which would darken the dye
     * frame after frame. Adding a random part of one step first makes the
     * rounding right on average. Flat areas are already exact. */
    vec3 ulp = exp2(floor(log2(max(result, vec3(1e-4)))) - 10.0);
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy + 5.588238 * frame,
                                               vec2(0.06711056, 0.00583715))));
    o_color = vec4(result + ulp * noise * vec3(lessThan(lo, hi)), 1.0);
}

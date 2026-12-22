#version 450
/* The pool shader: the same picture as water_render() in water.c. */

layout(location = 0) in vec4 v_color;
layout(location = 1) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

/* Filled by water_pack(): left half gx, gy, lap, eye; right half foam, tube. */
layout(set = 2, binding = 1) uniform sampler2D u_fields;   /* 0 is SDL's own */

layout(set = 3, binding = 0) uniform Sizes {
    vec2 grid;      /* ripple cells */
    vec2 pixels;    /* output image the floor is laid out in */
};

/* The pool floor: square tiles with pale grout. p is in pixels. */
vec3 floor_colour(vec2 p)
{
    const float size = 80.0;
    vec2 cell = floor(p / size);
    vec2 f = p / size - cell;
    vec2 m = min(f, 1.0 - f);
    float grout = clamp(2.5 - min(m.x, m.y) * size, 0.0, 1.0);
    uint hash = (uint(int(cell.x)) * 73856093u) ^ (uint(int(cell.y)) * 19349663u);
    float shade = 0.92 + 0.16 * float((hash >> 7) % 16u) / 15.0;

    return mix(vec3(0.10, 0.52, 0.66) * shade, vec3(0.55, 0.78, 0.82), grout);
}

void main()
{
    /* Stay half a cell inside each half, so the two do not bleed together. */
    vec2 edge = 0.5 / grid;
    vec2 at = clamp(v_uv, edge, 1.0 - edge) * vec2(0.5, 1.0);
    vec4 a = texture(u_fields, at);
    vec4 b = texture(u_fields, at + vec2(0.5, 0.0));
    vec2 g = a.xy;

    /* Refraction: a sloping surface shifts the view of the floor. */
    vec3 col = floor_colour(v_uv * pixels - 0.5 + 22.0 * g);

    /* Caustics: crests focus light, troughs spread it. */
    float focus = clamp(-a.z * 1.4, -0.25, 1.0);
    float light = 1.0 + 0.6 * focus + 0.5 * focus * abs(focus);

    /* Glint: the sun mirrored towards the eye, above. */
    float inv = inversesqrt(dot(g, g) + 1.0);
    float facing = clamp((0.32 * g.x + 0.40 * g.y + 0.86) * inv, 0.0, 1.0);
    float glint = pow(facing, 64.0);

    /* Steeper water reflects more of the pale sky. */
    float sky = clamp(0.04 + 1.2 * (1.0 - inv), 0.0, 0.6);
    vec3 v = col * light * (1.0 - sky) + vec3(0.70, 0.85, 0.98) * sky + 0.9 * glint;

    v = mix(v, vec3(0.45, 0.10, 0.50), 0.7 * b.y);            /* drawn tube */
    v = mix(v, vec3(0.95), 0.75 * b.x);                       /* white water */
    v = mix(v, vec3(0.00, 0.05, 0.11), a.w * a.w * (3.0 - 2.0 * a.w)); /* eye */

    o_color = vec4(clamp(v, 0.0, 1.0), 1.0);
}

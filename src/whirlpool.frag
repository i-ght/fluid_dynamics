#version 450
/* A whirlpool in a muddy stream, its air core running down into a pipe.
 * Units are inches; y points down; the still surface is y = 0. */

layout(location = 0) in vec4 v_color;
layout(location = 1) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

layout(set = 3, binding = 0) uniform View {
    vec4 eye, forward, right, up;
    vec4 info;          /* time, see-through pipe, turn rate */
    vec4 core[20];      /* xyz: middle of the air core; w: its radius */
};

const vec3 mouth = vec3(0.8, 7.5, 0.0);
const vec3 slope = vec3(0.94, 0.342, 0.0);
const float pipe_radius = 3.0;

float hash(vec2 p)
{
    uvec2 q = uvec2(ivec2(p));
    uint h = q.x * 374761393u + q.y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float(h >> 24) / 255.0;
}

float noise(vec2 p)
{
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x),
               mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}

float fbm(vec2 p)
{
    return 0.5 * noise(p) + 0.3 * noise(p * 2.3) + 0.2 * noise(p * 5.1);
}

/* How far the surface lies below rest: the slight dish that the spin makes,
 * spiral wrinkles turning clockwise, and fine rings spreading out. */
float surface(vec2 p)
{
    float r = length(p), a = atan(p.y, p.x), t = info.x;
    float near = smoothstep(0.8, 2.2, r) * exp(-r * r / 30.0);
    return 0.68 / (r * r + 1.0)
         + 0.07 * near * sin(3.0 * (a + info.z * t) + 2.6 * r)
         + 0.012 * sin(5.0 * r - 15.0 * t) * smoothstep(1.8, 3.2, r) * exp(-r / 6.0);
}

float air_core(vec3 p)
{
    /* Nowhere near: skip the segments. */
    vec3 away = max(max(vec3(-2.6, -2.0, -2.6) - p, p - vec3(15.0, 13.0, 2.6)), 0.0);
    if (dot(away, away) > 4.0)
        return length(away);

    float d = 1e9;
    for (int k = 0; k < 19; k++) {
        vec3 a = core[k].xyz, ab = core[k + 1].xyz - a;
        float h = clamp(dot(p - a, ab) / dot(ab, ab), 0.0, 1.0);
        d = min(d, length(p - a - ab * h) - mix(core[k].w, core[k + 1].w, h));
    }
    return d;
}

/* Positive in water, negative in air, with a rounded lip where the funnel
 * meets the surface. */
float water(vec3 p)
{
    float a = p.y - surface(p.xz), b = air_core(p), k = 1.1;
    float h = clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0);
    return mix(b, a, h) - k * h * (1.0 - h);
}

vec3 water_normal(vec3 p)                     /* out of the water */
{
    vec2 e = vec2(0.03, 0.0);
    return -normalize(vec3(water(p + e.xyy) - water(p - e.xyy),
                           water(p + e.yxy) - water(p - e.yxy),
                           water(p + e.yyx) - water(p - e.yyx)));
}

/* What is mirrored from above: an overcast sky through the trees. */
vec3 sky(vec3 d)
{
    vec2 p = d.xz / (abs(d.y) + 0.35);
    vec3 col = mix(vec3(0.62, 0.66, 0.70), vec3(0.80, 0.84, 0.90), fbm(p * 1.5));
    float leaves = smoothstep(0.50, 0.62, fbm(p * 3.0 + 7.0) * 0.7 + noise(p * 17.0) * 0.3);
    float trunk = 1.0 - smoothstep(0.015, 0.05,
                                   abs(p.x - 0.35 + 0.25 * noise(p * 2.0 + 3.0)));
    return mix(col, vec3(0.10, 0.12, 0.07), max(leaves, trunk));
}

float floor_y(float x) { return 11.0 + 0.36 * (x - mouth.x); }

float pipe_shell(vec3 p)
{
    float along = dot(p - mouth, slope);
    float off = length(p - mouth - slope * along);
    return max(abs(off - pipe_radius) - 0.18, max(-along, along - 24.0));
}

vec3 bed(vec3 p)
{
    float pebbles = fbm(p.xz * 0.9), grain = noise(p.xz * 6.0);
    vec3 col = vec3(0.36, 0.27, 0.15) * (0.5 + 0.8 * pebbles + 0.25 * grain);
    float leaf = smoothstep(0.66, 0.70, fbm(p.xz * 0.55 + 20.0));
    return mix(col, vec3(0.48, 0.34, 0.13) * (0.8 + 0.4 * grain), leaf);
}

vec3 pipe_colour(vec3 p)
{
    float along = dot(p - mouth, slope);
    vec3 n = normalize(p - mouth - slope * along);
    float rust = smoothstep(0.52, 0.72, fbm(vec2(along, atan(n.z, n.y) * 3.0) * 0.8));
    vec3 col = mix(vec3(0.25, 0.62, 0.48), vec3(0.34, 0.24, 0.12), rust);
    col *= 0.55 + 0.45 * max(-n.y, 0.0);
    if (along < 0.25)
        col = vec3(0.60, 0.85, 0.72);              /* the lit rim of the mouth */
    return col;
}

/* Follow a ray through the water: to the bed, the pipe, or back into air. */
vec3 underwater(vec3 ro, vec3 rd)
{
    float t = 0.12, through = 1.0;
    vec3 col = vec3(0.0);
    const vec3 murk = vec3(0.24, 0.20, 0.11);

    for (int k = 0; k < 140 && t < 45.0; k++) {
        vec3 p = ro + rd * t;
        float air = water(p), shell = pipe_shell(p), ground = floor_y(p.x) - p.y;
        float clear = exp(-t / 45.0);

        if (air < 0.01) {
            /* The wall of the air core shines like quicksilver. */
            vec3 n = water_normal(p);
            float glance = 1.0 - abs(dot(n, rd));
            vec3 silver = mix(vec3(0.07, 0.08, 0.05), sky(reflect(rd, n)),
                              0.15 + 0.85 * glance * glance);
            silver += 0.65 * smoothstep(0.5, 0.95, glance);
            return col + through * mix(murk, silver, clear);
        }
        if (shell < 0.02) {
            vec3 wall = mix(murk, pipe_colour(p), clear);
            if (info.y < 0.5)
                return col + through * wall;
            col += through * 0.32 * wall;          /* see on through it */
            through *= 0.68;
            t += 0.6;
            continue;
        }
        if (ground < 0.02)
            return col + through * mix(murk, bed(p), clear);

        t += clamp(min(min(air * 0.6, shell), ground * 0.7), 0.02, 1.5);
    }
    return col + through * murk;
}

/* A jay's feather, riding round the funnel. Returns its cover at p. */
float feather(vec2 p, out vec3 colour)
{
    float angle = 1.0 - info.z * info.x;             /* clockwise */
    vec2 out_ = vec2(cos(angle), sin(angle)), along = vec2(-out_.y, out_.x);
    vec2 q = p - 2.9 * out_;
    float u = dot(q, along) / 2.1;                   /* -1 to 1 along it */
    float v = dot(q, out_) - 0.35 * u * u + 0.1;     /* across, a little bent */
    float wide = 0.42 * sqrt(max(1.0 - u * u, 0.0));

    colour = v > 0.05 ? vec3(0.13, 0.25, 0.62) : vec3(0.22, 0.23, 0.27);
    colour *= 0.8 + 0.35 * step(0.6, fract(u * 9.0 + abs(v) * 6.0));
    if (u < -0.72)                                   /* the white tip */
        colour = vec3(0.92);
    if (abs(v) < 0.035)
        colour = vec3(0.08);
    float quill = step(0.9, u) * step(u, 1.25) * step(abs(v), 0.035);
    if (quill > 0.0)
        colour = vec3(0.85);
    return max(smoothstep(wide, wide - 0.04, abs(v)), quill);
}

void main()
{
    vec2 at = v_uv * 2.0 - 1.0;
    vec3 ro = eye.xyz;
    vec3 rd = normalize(forward.xyz + at.x * right.xyz - at.y * up.xyz);
    if (rd.y < 0.02) {
        o_color = vec4(sky(rd), 1.0);
        return;
    }

    /* Down to the water. */
    float t = max((-0.6 - ro.y) / rd.y, 0.0);
    bool found = false;
    for (int k = 0; k < 220; k++) {
        float w = water(ro + rd * t);
        if (w > -0.004) {
            found = true;
            break;
        }
        t += max(-w * 0.7, 0.01);
        if (t > 90.0 || ro.y + rd.y * t > 16.0)
            break;
    }
    vec3 p = ro + rd * t;
    if (!found && ro.y + rd.y * t < 0.6) {       /* far off: flat water */
        p = ro - rd * (ro.y / rd.y);
        found = true;
    }
    if (!found) {
        o_color = vec4(underwater(p, rd), 1.0);
        return;
    }

    vec3 n = water_normal(p);
    float facing = clamp(dot(-rd, n), 0.0, 1.0);
    float mirror = 0.06 + 0.94 * pow(1.0 - facing, 4.0);
    vec3 below = underwater(p, refract(rd, n, 0.75));
    vec3 above = sky(reflect(rd, n));
    vec3 col = mix(below, above, clamp(mirror + 0.12, 0.0, 0.85));
    col += vec3(pow(max(dot(reflect(rd, n), normalize(vec3(-0.3, -1.0, 0.5))), 0.0), 120.0));

    vec3 plume;
    float cover = feather(p.xz, plume);
    if (p.y < 1.4)                                   /* it floats; not deep down */
        col = mix(col, plume, cover);

    o_color = vec4(clamp(col, 0.0, 1.0), 1.0);
}

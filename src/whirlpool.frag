#version 450
/* A whirlpool in a winter pond, swallowing ice, its air core running down into
 * a pipe.
 * Units are inches; y points down; the still surface is y = 0. */

layout(location = 0) in vec4 v_color;
layout(location = 1) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

layout(set = 3, binding = 0) uniform View {
    vec4 eye, forward, right, up;
    vec4 info;          /* time, see-through pipe, turn rate */
    vec4 ice[7];        /* xyz: middle of a lump; w: its size */
    vec4 ice_turn[7];   /* yaw and two tilts */
    vec4 leaf[5];       /* as for the ice */
    vec4 leaf_turn[5];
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

/* What is mirrored from above: a heavy winter sky through bare branches. */
vec3 sky(vec3 d)
{
    vec2 p = d.xz / (abs(d.y) + 0.35);
    vec3 col = mix(vec3(0.60, 0.65, 0.72), vec3(0.84, 0.87, 0.92), fbm(p * 1.5));
    vec2 bent = p + 0.25 * vec2(noise(p * 2.0), noise(p * 2.0 + 9.0));
    float twig = 1.0 - smoothstep(0.01, 0.07, abs(noise(bent * 4.0) - 0.5));
    twig *= smoothstep(0.42, 0.6, fbm(p * 1.4 + 7.0));
    float trunk = 1.0 - smoothstep(0.015, 0.05,
                                   abs(p.x - 0.35 + 0.25 * noise(p * 2.0 + 3.0)));
    return mix(col, vec3(0.13, 0.12, 0.12), max(twig * 0.45, trunk));
}

/* The skin of ice on the pond: floes drifting round, and solid further out.
 * Returns its cover at p; `shade` is its colour from above. */
float sheet(vec2 p, out vec3 shade)
{
    float r = length(p), spin = 0.07 * info.x;
    vec2 q = mat2(cos(spin), sin(spin), -sin(spin), cos(spin)) * p;
    q += 0.7 * vec2(noise(q * 0.8), noise(q * 0.8 + 5.0));

    vec2 cell = floor(q / 3.2);
    float first = 1e9, second = 1e9, pick = 0.0;
    for (int j = -1; j <= 1; j++) {
        for (int i = -1; i <= 1; i++) {
            vec2 c = cell + vec2(i, j);
            vec2 seed = (c + vec2(hash(c), hash(c + 31.0))) * 3.2;
            float d = length(q - seed);
            if (d < first) {
                second = first;
                first = d;
                pick = hash(c + 77.0);
            } else {
                second = min(second, d);
            }
        }
    }
    float solid = smoothstep(14.0, 17.0, r + 3.0 * noise(q * 0.3));
    float floe = step(0.62, pick) * smoothstep(6.0, 8.0, r) *
                 smoothstep(0.15, 0.35, second - first);
    float cover = max(floe, solid);

    float snow = smoothstep(0.35, 0.75, fbm(q * 0.7) + 0.25 * solid);
    shade = mix(vec3(0.50, 0.65, 0.72), vec3(0.93, 0.95, 0.98), snow);
    shade *= 0.93 + 0.1 * noise(q * 7.0);
    return cover;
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

mat3 turned(vec3 a)
{
    vec3 c = cos(a), s = sin(a);
    return mat3(c.x, 0, -s.x, 0, 1, 0, s.x, 0, c.x) *
           mat3(1, 0, 0, 0, c.y, s.y, 0, -s.y, c.y) *
           mat3(c.z, s.z, 0, -s.z, c.z, 0, 0, 0, 1);
}

/* Plates broken off the ice: where the ray first meets one, or -1, and its
 * colour there. Each is thin, with a ragged seven-sided outline. */
float plates(vec3 ro, vec3 rd, out vec3 colour)
{
    float best = -1.0;
    for (int k = 0; k < 7; k++) {
        float size = ice[k].w;
        vec3 away = ro - ice[k].xyz;
        float along = dot(away, rd);
        if (size <= 0.01 || dot(away, away) - along * along > 3.5 * size * size)
            continue;

        mat3 m = turned(ice_turn[k].xyz);
        vec3 o = away * m, d = rd * m;              /* into its own frame */
        float enter = -1e9, leave = 1e9;
        vec3 face = vec3(0.0);
        for (int f = 0; f < 9; f++) {
            vec3 n;
            float reach;
            if (f < 2) {                             /* top and bottom */
                n = vec3(0.0, f == 0 ? 1.0 : -1.0, 0.0);
                reach = 0.02 / size;        /* 0.04 inches thick */
            } else {
                float a = (float(f - 2) + 0.8 * hash(vec2(k, f))) * 6.2832 / 7.0;
                n = vec3(cos(a), 0.0, sin(a));
                reach = 0.5 + 0.65 * hash(vec2(f + 20, k));
            }
            float facing = dot(n, d), gap = reach * size - dot(n, o);
            if (abs(facing) < 1e-5) {
                if (gap < 0.0)
                    leave = -1e9;
                continue;
            }
            float t = gap / facing;
            if (facing < 0.0 && t > enter) {
                enter = t;
                face = n;
            } else if (facing > 0.0) {
                leave = min(leave, t);
            }
        }
        if (enter < 0.0 || enter > leave || (best >= 0.0 && enter > best))
            continue;

        best = enter;
        vec3 n = m * face, q = o + d * enter;
        float snow = smoothstep(0.40, 0.72, fbm(q.xz * 2.2 + float(k) * 7.0));
        colour = mix(vec3(0.50, 0.66, 0.73), vec3(0.93, 0.95, 0.98), snow);
        colour *= 0.8 + 0.2 * max(dot(n, normalize(vec3(-0.3, -1.0, 0.5))), 0.0);
        colour = mix(colour, sky(reflect(rd, n)),
                     0.5 * pow(1.0 - abs(dot(n, rd)), 4.0));
    }
    return best;
}

/* Dead leaves: where the ray first meets one, or -1, and its colour there. */
float leaves(vec3 ro, vec3 rd, out vec3 colour)
{
    float best = -1.0;
    for (int k = 0; k < 5; k++) {
        float size = leaf[k].w;
        vec3 away = ro - leaf[k].xyz;
        float along = dot(away, rd);
        if (size <= 0.01 || dot(away, away) - along * along > size * size)
            continue;

        mat3 m = turned(leaf_turn[k].xyz);
        vec3 o = away * m, d = rd * m;
        if (abs(d.y) < 1e-4)
            continue;
        float t = -o.y / d.y;
        vec2 q = (o + d * t).xz / size;
        float u = q.x / 0.7, v = abs(q.y);           /* -1 to 1 along it */
        float wide = 0.42 * max(1.0 - u * u, 0.0) * (1.0 - 0.25 * u) *
                     (1.0 + 0.12 * abs(fract(u * 5.0) - 0.5));
        bool stem = u < -0.9 && u > -1.3 && v < 0.025;
        if (t < 0.0 || (v > wide && !stem) || (best >= 0.0 && t > best))
            continue;

        best = t;
        float kind = hash(vec2(k, 91));
        colour = kind < 0.35 ? vec3(0.62, 0.25, 0.08)        /* rust */
               : kind < 0.7  ? vec3(0.72, 0.52, 0.10)        /* ochre */
               :               vec3(0.40, 0.24, 0.10);       /* brown */
        colour *= 0.8 + 0.45 * noise(q * 9.0 + float(k));
        float vein = min(v, abs(fract((u - v * 1.6) * 3.5) - 0.5) * 0.12);
        if (vein < 0.014 || stem)
            colour *= 0.55;
    }
    return best;
}

/* The nearer of ice and leaf along the ray; `solid` is how much it hides. */
float adrift(vec3 ro, vec3 rd, out vec3 colour, out float solid)
{
    vec3 frozen, dead;
    float a = plates(ro, rd, frozen), b = leaves(ro, rd, dead);
    bool leafy = b >= 0.0 && (a < 0.0 || b < a);
    colour = leafy ? dead : frozen;
    solid = leafy ? 1.0 : 0.72;                  /* thin ice shows through */
    return leafy ? b : a;
}

/* Follow a ray through the water: to the bed, the pipe, or back into air. */
vec3 underwater(vec3 ro, vec3 rd, float sight)
{
    float t = 0.12, through = 1.0;
    vec3 col = vec3(0.0);
    const vec3 murk = vec3(0.24, 0.20, 0.11);
    vec3 floating;
    float solid;
    float hit = adrift(ro, rd, floating, solid);

    for (int k = 0; k < 140 && t < 45.0; k++) {
        vec3 p = ro + rd * t;
        float air = water(p), shell = pipe_shell(p), ground = floor_y(p.x) - p.y;
        float clear = exp(-t / sight);

        if (hit >= 0.0 && t >= hit)
            return col + through * mix(murk, floating, exp(-hit / sight));

        if (air < 0.01) {
            /* The wall of the air core shines like quicksilver. */
            vec3 n = water_normal(p);
            float glance = 1.0 - abs(dot(n, rd));
            vec3 silver = mix(vec3(0.07, 0.08, 0.05), sky(reflect(rd, n)),
                              0.15 + 0.85 * glance * glance);
            silver += 0.65 * smoothstep(0.5, 0.95, glance);
            /* Seen from below, the sky shows through the surface overhead. */
            vec3 leaving = refract(rd, n, 1.33);
            if (p.y < 0.5 && leaving != vec3(0.0))
                silver = sky(leaving);
            vec3 shade;
            if (p.y < 0.5) {                     /* ice overhead */
                float cover = sheet(p.xz, shade);
                silver = mix(silver, shade * 0.6, cover);
            }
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

        t += clamp(min(min(min(air * 0.6, shell), ground * 0.7),
                       hit > t ? hit - t : 1.5), 0.02, 1.5);
    }
    return col + through * murk;
}

void main()
{
    vec2 at = v_uv * 2.0 - 1.0;
    vec3 ro = eye.xyz;
    vec3 rd = normalize(forward.xyz + at.x * right.xyz - at.y * up.xyz);
    if (water(ro) > 0.0) {                       /* looking from under water */
        o_color = vec4(underwater(ro, rd, 120.0), 1.0);
        return;
    }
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
        o_color = vec4(underwater(p, rd, 45.0), 1.0);
        return;
    }

    vec3 n = water_normal(p);
    float facing = clamp(dot(-rd, n), 0.0, 1.0);
    float mirror = 0.06 + 0.94 * pow(1.0 - facing, 4.0);
    vec3 below = underwater(p, refract(rd, n, 0.75), 45.0);
    vec3 above = sky(reflect(rd, n));
    vec3 col = mix(below, above, clamp(mirror + 0.12, 0.0, 0.85));
    col += vec3(pow(max(dot(reflect(rd, n), normalize(vec3(-0.3, -1.0, 0.5))), 0.0), 120.0));

    vec3 shade;
    if (p.y < 0.5) {
        float cover = sheet(p.xz, shade);
        col = mix(col, shade, 0.95 * cover);
    }

    vec3 floating;
    float solid;
    float hit = adrift(ro, rd, floating, solid);
    if (hit >= 0.0 && hit < length(p - ro) + 0.15)    /* above the water */
        col = mix(col, floating, solid);

    o_color = vec4(clamp(col, 0.0, 1.0), 1.0);
}

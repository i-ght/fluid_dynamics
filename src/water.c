#include "water.h"

#include <math.h>

static inline float clampf(const float v, const float lo, const float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

/* Bilinear sample, clamped to the grid. */
static inline float sample(const float *const g, const int w, const int h,
                           const float x, const float y)
{
    const float cx = clampf(x, 0.0f, w - 1), cy = clampf(y, 0.0f, h - 1);
    const int x0 = (int)cx < w - 2 ? (int)cx : w - 2;
    const int y0 = (int)cy < h - 2 ? (int)cy : h - 2;
    const float tx = cx - x0, ty = cy - y0;
    const float *const a = g + y0 * w + x0;
    const float top = a[0] + tx * (a[1] - a[0]);
    const float bot = a[w] + tx * (a[w + 1] - a[w]);

    return top + ty * (bot - top);
}

int water_init(struct water *const s, struct arena *const arena,
               const struct fluid2d *const flow, const int scale)
{
    *s = (struct water){ .w = flow->w * scale, .h = flow->h * scale,
                         .scale = scale };
    if (scale < 1)
        return -1;

    const size_t mark = arena->used;
    const size_t n = (size_t)s->w * (size_t)s->h;
    s->height    = arena_alloc(arena, n, sizeof *s->height);
    s->prev      = arena_alloc(arena, n, sizeof *s->prev);
    s->next      = arena_alloc(arena, n, sizeof *s->next);
    s->surface   = arena_alloc(arena, n, sizeof *s->surface);
    s->prev_next = arena_alloc(arena, n, sizeof *s->prev_next);
    s->vel       = arena_alloc(arena, n, sizeof *s->vel);
    s->eye       = arena_alloc(arena, n, sizeof *s->eye);
    s->foam      = arena_alloc(arena, n, sizeof *s->foam);
    s->dye       = arena_alloc(arena, n, sizeof *s->dye);
    s->gx        = arena_alloc(arena, n, sizeof *s->gx);
    s->gy        = arena_alloc(arena, n, sizeof *s->gy);
    s->lap       = arena_alloc(arena, n, sizeof *s->lap);

    if (!s->height || !s->prev || !s->next || !s->surface || !s->prev_next ||
        !s->vel || !s->eye || !s->foam || !s->dye || !s->gx || !s->gy ||
        !s->lap) {
        arena->used = mark;
        *s = (struct water){ 0 };
        return -1;
    }
    return 0;
}

void water_add_whirlpool(struct water *const s,
                         const struct water_whirlpool pool)
{
    if (s->npools < WATER_MAX_WHIRLPOOLS && pool.radius > 0.0f)
        s->pools[s->npools++] = pool;
}

/* Sink the surface into each funnel, and mark its dark eye and foam streaks. */
static void shape_whirlpools(struct water *const s)
{
    /* Only some rows cross a whirlpool, so hand rows out as threads free up. */
    #pragma omp parallel for schedule(dynamic, 4)
    for (int j = 0; j < s->h; j++) {
        for (int i = 0; i < s->w; i++) {
            const int k = j * s->w + i;
            float eye = 0.0f, foam = 0.0f;

            for (int n = 0; n < s->npools; n++) {
                const struct water_whirlpool p = s->pools[n];
                const float dx = (float)i / s->scale - p.x;
                const float dy = (float)j / s->scale - p.y;
                const float q = sqrtf(dx * dx + dy * dy) / p.radius;
                if (q >= 1.0f)
                    continue;

                const float fade = (1 - q * q) * (1 - q * q);
                if (p.smooth) {
                    /* Dark disc with a bright rim, as the sun casts it. */
                    const float rim = 1.0f - fabsf(q - 0.52f) / 0.10f;
                    s->surface[k] -= p.strength * 16.0f * fade;
                    eye += p.strength * clampf((0.46f - q) / 0.10f, 0.0f, 1.0f);
                    foam += p.strength * clampf(rim, 0.0f, 1.0f);
                    continue;
                }
                const float side = p.spin < 0 ? -1.0f : 1.0f;
                const float arm = sinf(3.0f * (atan2f(dy, dx) - p.spin * s->time) +
                                       side * 7.0f * logf(q + 0.04f));
                const float funnel = 0.16f / (q + 0.16f);
                const float crest = fmaxf(arm, 0.0f);

                s->surface[k] += fade * (-60.0f * funnel * funnel + 3.0f * arm);
                eye += clampf(1.0f - q / 0.22f, 0.0f, 1.0f);
                foam += fade * crest * crest * crest * clampf(q * 8 - 0.8f, 0, 1);
            }
            s->eye[k] = fminf(eye, 1.0f);
            s->foam[k] = fminf(foam, 1.0f);
        }
    }
}

/* Paint a soft tube along a curve from one whirlpool to the other. */
static void paint_link(struct water *const s)
{
    for (int k = 0; k < s->w * s->h; k++)
        s->dye[k] = 0.0f;
    if (!s->link || s->npools < 2)
        return;

    const struct water_whirlpool a = s->pools[0], b = s->pools[1];
    const int r = 5 * s->scale;

    for (int n = 0; n <= 120; n++) {
        const float t = n / 120.0f, u = 1.0f - t;
        const float x = s->scale * (u * u * a.x + 2 * u * t * s->bend.x + t * t * b.x);
        const float y = s->scale * (u * u * a.y + 2 * u * t * s->bend.y + t * t * b.y);
        const float amount = 0.5f * (u * a.strength + t * b.strength);

        for (int j = (int)y - r; j <= (int)y + r; j++) {
            for (int i = (int)x - r; i <= (int)x + r; i++) {
                if (i < 0 || j < 0 || i >= s->w || j >= s->h)
                    continue;
                const float q = 1.0f - ((i - x) * (i - x) + (j - y) * (j - y)) / (r * r);
                const float v = amount * q;
                if (q > 0.0f && v > s->dye[j * s->w + i])
                    s->dye[j * s->w + i] = v;
            }
        }
    }
}

void water_drop(struct water *const s, const float x, const float y,
                const float radius, const float amount)
{
    const float cx = x * s->scale, cy = y * s->scale, r = radius * s->scale;
    if (!(r > 0.0f))
        return;

    for (int j = (int)fmaxf(cy - r, 0); j <= (int)fminf(cy + r, s->h - 1); j++) {
        for (int i = (int)fmaxf(cx - r, 0); i <= (int)fminf(cx + r, s->w - 1); i++) {
            const float q = 1.0f - ((i - cx) * (i - cx) + (j - cy) * (j - cy)) / (r * r);
            if (q > 0.0f)
                s->height[j * s->w + i] += amount * q * q;
        }
    }
}

/* Move both time levels along the flow, so that a ripple keeps its motion.
 * Each cell pulls from upstream. */
static void carry(struct water *const s, const struct fluid2d *const flow,
                  const float dt)
{
    #pragma omp parallel for
    for (int j = 0; j < s->h; j++) {
        for (int i = 0; i < s->w; i++) {
            const int k = j * s->w + i;
            const struct vec2 v = fluid2d_velocity_at(flow, (float)i / s->scale,
                                                            (float)j / s->scale);
            const float x = i - v.x * dt * s->scale;
            const float y = j - v.y * dt * s->scale;

            s->vel[k] = v;
            s->next[k] = sample(s->height, s->w, s->h, x, y);
            s->prev_next[k] = sample(s->prev, s->w, s->h, x, y);
        }
    }

    float *t = s->height; s->height = s->next; s->next = t;
    t = s->prev; s->prev = s->prev_next; s->prev_next = t;
}

/* One step of the wave equation; the result becomes s->height. */
static void spread(struct water *const s)
{
    const int w = s->w, h = s->h;

    #pragma omp parallel for
    for (int j = 0; j < h; j++) {
        const float *const row = s->height + j * w;
        const float *const up = j > 0 ? row - w : row;
        const float *const down = j < h - 1 ? row + w : row;

        for (int i = 0; i < w; i++) {
            const float l = row[i > 0 ? i - 1 : i], r = row[i < w - 1 ? i + 1 : i];
            const float lap = l + r + up[i] + down[i] - 4.0f * row[i];
            const float speed = row[i] - s->prev[j * w + i];

            /* The rim soaks up ripples, so none pile against the walls. */
            const int ex = i < w - 1 - i ? i : w - 1 - i;
            const int ey = j < h - 1 - j ? j : h - 1 - j;
            const int e = ex < ey ? ex : ey;
            const float rim = e < 16 ? 0.90f + 0.10f * e / 16 : 1.0f;

            s->next[j * w + i] = rim * (row[i] + 0.994f * speed + 0.3f * lap);
        }
    }

    float *const old = s->prev;
    s->prev = s->height;
    s->height = s->next;
    s->next = old;
}

/* Work out slope and curvature once per cell, rather than for every pixel. */
static void differentiate(struct water *const s)
{
    const int w = s->w, h = s->h;

    #pragma omp parallel for
    for (int j = 0; j < h; j++) {
        const float *const row = s->surface + j * w;
        const float *const up = j > 0 ? row - w : row;
        const float *const down = j < h - 1 ? row + w : row;

        for (int i = 0; i < w; i++) {
            const float l = row[i > 0 ? i - 1 : i], r = row[i < w - 1 ? i + 1 : i];
            const int k = j * w + i;

            s->gx[k] = 0.5f * (r - l);
            s->gy[k] = 0.5f * (down[i] - up[i]);
            s->lap[k] = l + r + up[i] + down[i] - 4.0f * row[i];
        }
    }
}

void water_step(struct water *const s, const struct fluid2d *const flow,
                const float dt)
{
    carry(s, flow, dt);
    spread(s);
    spread(s);

    /* Spinning water stands lower: dimple the surface where the flow curls. */
    const int w = s->w, h = s->h;
    const float per_cell = 0.5f * s->scale;   /* central difference */

    #pragma omp parallel for
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            const int k = j * w + i;
            const float curl = per_cell *
                (s->vel[i < w - 1 ? k + 1 : k].y - s->vel[i > 0 ? k - 1 : k].y -
                 s->vel[j < h - 1 ? k + w : k].x + s->vel[j > 0 ? k - w : k].x);
            const float c2 = curl * curl;

            /* No dimples by the walls, where the flow shears sharply. */
            const int ex = i < w - 1 - i ? i : w - 1 - i;
            const int ey = j < h - 1 - j ? j : h - 1 - j;
            const int e = ex < ey ? ex : ey;
            const float inland = e < 40 ? e / 40.0f : 1.0f;

            s->surface[k] = s->height[k] - (s->calm ? 0.0f : 1.0f) *
                            inland * 12.0f * c2 / (c2 + 20.0f);
        }
    }

    s->time += dt;
    shape_whirlpools(s);
    paint_link(s);
    differentiate(s);
}

/* The pool floor: square tiles with pale grout. (x, y) are in pixels. */
static inline void floor_colour(const float x, const float y, float out[const 3])
{
    const float size = 80.0f;
    const float u = x / size, v = y / size;
    const float fu = u - floorf(u), fv = v - floorf(v);
    const float edge = fminf(fminf(fu, 1 - fu), fminf(fv, 1 - fv)) * size;
    const float grout = clampf(2.5f - edge, 0.0f, 1.0f);
    const unsigned hash = (unsigned)((int)floorf(u) * 73856093) ^
                          (unsigned)((int)floorf(v) * 19349663);
    const float shade = 0.92f + 0.16f * ((hash >> 7) % 16) / 15.0f;

    out[0] = 0.10f * shade + grout * (0.55f - 0.10f * shade);
    out[1] = 0.52f * shade + grout * (0.78f - 0.52f * shade);
    out[2] = 0.66f * shade + grout * (0.82f - 0.66f * shade);
}

void water_pack(const struct water *const s, float *const rgba, const int pitch)
{
    #pragma omp parallel for
    for (int j = 0; j < s->h; j++) {
        float *const left = (float *)((char *)rgba + (size_t)j * pitch);
        float *const right = left + 4 * s->w;

        for (int i = 0; i < s->w; i++) {
            const int k = j * s->w + i;

            left[4 * i + 0] = s->gx[k];
            left[4 * i + 1] = s->gy[k];
            left[4 * i + 2] = s->lap[k];
            left[4 * i + 3] = s->eye[k];
            right[4 * i + 0] = s->foam[k];
            right[4 * i + 1] = s->dye[k];
            right[4 * i + 2] = 0.0f;
            right[4 * i + 3] = 0.0f;
        }
    }
}

/* Bilinear blend of the four cells starting at `a`. */
static inline float blend(const float *const a, const int w,
                          const float tx, const float ty)
{
    const float top = a[0] + tx * (a[1] - a[0]);
    const float bot = a[w] + tx * (a[w + 1] - a[w]);

    return top + ty * (bot - top);
}

void water_render(const struct water *const s, uint8_t *const rgba,
                  const int pitch, const int out_w, const int out_h)
{
    const float sx = (float)s->w / out_w, sy = (float)s->h / out_h;

    #pragma omp parallel for
    for (int j = 0; j < out_h; j++) {
        uint8_t *const row = rgba + (size_t)j * pitch;
        const float y = (j + 0.5f) * sy - 0.5f;
        const float cy = clampf(y, 0.0f, s->h - 1);
        const int y0 = (int)cy < s->h - 2 ? (int)cy : s->h - 2;
        const float ty = cy - y0;

        for (int i = 0; i < out_w; i++) {
            const float x = (i + 0.5f) * sx - 0.5f;
            /* Every field is read at the same four cells and weights. */
            const float cx = clampf(x, 0.0f, s->w - 1);
            const int x0 = (int)cx < s->w - 2 ? (int)cx : s->w - 2;
            const float tx = cx - x0;
            const int n = y0 * s->w + x0;
            const float gx = blend(s->gx + n, s->w, tx, ty);
            const float gy = blend(s->gy + n, s->w, tx, ty);

            /* Refraction: a sloping surface shifts the view of the floor. */
            float col[3];
            floor_colour(i + 22.0f * gx, j + 22.0f * gy, col);

            /* Caustics: crests focus light, troughs spread it. */
            const float lap = blend(s->lap + n, s->w, tx, ty);
            const float focus = clampf(-lap * 1.4f, -0.25f, 1.0f);
            const float light = 1.0f + 0.6f * focus + 0.5f * focus * fabsf(focus);

            /* Glint: the sun mirrored towards the eye, above. */
            const float inv = 1.0f / sqrtf(gx * gx + gy * gy + 1.0f);
            const float facing = clampf((0.32f * gx + 0.40f * gy + 0.86f) * inv,
                                        0.0f, 1.0f);
            float glint = facing * facing;
            for (int k = 0; k < 5; k++)
                glint *= glint;                 /* facing ^ 64 */

            /* Steeper water reflects more of the pale sky. */
            const float sky = clampf(0.04f + 1.2f * (1.0f - inv), 0.0f, 0.6f);
            const float tint[3] = { 0.70f, 0.85f, 0.98f };

            /* Looking down a whirlpool's throat, the floor is lost in the
             * dark; its streaks are white water. */
            const float eye = blend(s->eye + n, s->w, tx, ty);
            const float dark = eye * eye * (3.0f - 2.0f * eye);
            const float foam = 0.75f * blend(s->foam + n, s->w, tx, ty);
            const float tube = 0.7f * blend(s->dye + n, s->w, tx, ty);
            const float deep[3] = { 0.00f, 0.05f, 0.11f };

            for (int k = 0; k < 3; k++) {
                float v = col[k] * light * (1 - sky) + tint[k] * sky +
                          0.9f * glint;
                v += tube * ((k == 0 ? 0.45f : k == 1 ? 0.10f : 0.50f) - v);
                v += foam * (0.95f - v);
                v += dark * (deep[k] - v);
                row[4 * i + k] = (uint8_t)(255.0f * clampf(v, 0.0f, 1.0f));
            }
            row[4 * i + 3] = 255;
        }
    }
}

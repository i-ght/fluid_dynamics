#include "fluid2d.h"

#include <math.h>
#include <string.h>
#ifdef __SSE__
#include <xmmintrin.h>
#endif

/* Grids smaller than this are not worth waking other threads for. */
enum { PARALLEL_CELLS = 8192 };

int fluid2d_init(struct fluid2d *const f, struct arena *const arena,
                 const int w, const int h, const int dye_scale)
{
    *f = (struct fluid2d){ .w = w, .h = h, .dye_scale = dye_scale,
                           .dye_w = w * dye_scale, .dye_h = h * dye_scale };
    if (w < 2 || h < 2 || dye_scale < 1)
        return -1;

    const size_t mark = arena->used;
    const size_t n = (size_t)w * (size_t)h;
    const size_t dn = (size_t)f->dye_w * (size_t)f->dye_h;
    f->vel     = arena_alloc(arena, n, sizeof *f->vel);
    f->vel_tmp = arena_alloc(arena, n, sizeof *f->vel_tmp);
    f->dye     = arena_alloc(arena, dn, sizeof *f->dye);
    f->dye_tmp = arena_alloc(arena, dn, sizeof *f->dye_tmp);

    if (!f->vel || !f->vel_tmp || !f->dye || !f->dye_tmp)
        goto full;

    for (int cw = w, ch = h; f->levels < FLUID2D_MAX_LEVELS && cw >= 8 && ch >= 8;) {
        cw = (cw + 1) / 2;
        ch = (ch + 1) / 2;

        struct fluid2d_level *const l = &f->coarse[f->levels++];
        const size_t cn = (size_t)cw * (size_t)ch;
        l->w = cw;
        l->h = ch;
        l->vel      = arena_alloc(arena, cn, sizeof *l->vel);
        l->vel_tmp  = arena_alloc(arena, cn, sizeof *l->vel_tmp);
        l->vel_orig = arena_alloc(arena, cn, sizeof *l->vel_orig);

        if (!l->vel || !l->vel_tmp || !l->vel_orig)
            goto full;
    }
    return 0;

full:
    arena->used = mark;
    *f = (struct fluid2d){ 0 };
    return -1;
}

/* Weight of a soft disc at offset (dx, dy): 1 at the centre, 0 at the rim. */
static inline float disc(const float dx, const float dy, const float radius)
{
    return fmaxf(1.0f - (dx * dx + dy * dy) / (radius * radius), 0.0f);
}

void fluid2d_splat(struct fluid2d *const f, const float x, const float y,
                   const float radius, const struct vec2 vel, const struct rgb dye)
{
    if (!(radius > 0.0f))
        return;

    const int x0 = (int)fmaxf(x - radius, 0.0f), x1 = (int)fminf(x + radius, f->w - 1);
    const int y0 = (int)fmaxf(y - radius, 0.0f), y1 = (int)fminf(y + radius, f->h - 1);

    for (int j = y0; j <= y1; j++) {
        for (int i = x0; i <= x1; i++) {
            const float a = disc(i - x, j - y, radius);
            struct vec2 *const v = &f->vel[j * f->w + i];
            v->x += a * (vel.x - v->x);
            v->y += a * (vel.y - v->y);
        }
    }

    /* The same disc in dye cells. Dye cell i sits at (i + 0.5) / s - 0.5. */
    const int s = f->dye_scale;
    const float cx = (x + 0.5f) * s - 0.5f, cy = (y + 0.5f) * s - 0.5f;
    const float r = radius * s;
    const int u0 = (int)fmaxf(cx - r, 0.0f), u1 = (int)fminf(cx + r, f->dye_w - 1);
    const int v0 = (int)fmaxf(cy - r, 0.0f), v1 = (int)fminf(cy + r, f->dye_h - 1);

    for (int j = v0; j <= v1; j++) {
        for (int i = u0; i <= u1; i++) {
            const float a = disc(i - cx, j - cy, r);
            struct rgb *const d = &f->dye[j * f->dye_w + i];
            d->r = fminf(d->r + a * dye.r, 1.0f);
            d->g = fminf(d->g + a * dye.g, 1.0f);
            d->b = fminf(d->b + a * dye.b, 1.0f);
        }
    }
}

struct vec2 fluid2d_velocity_at(const struct fluid2d *const f,
                                      const float x, const float y)
{
    const float cx = fminf(fmaxf(x, 0.0f), f->w - 1);
    const float cy = fminf(fmaxf(y, 0.0f), f->h - 1);
    const int x0 = (int)cx < f->w - 2 ? (int)cx : f->w - 2;
    const int y0 = (int)cy < f->h - 2 ? (int)cy : f->h - 2;
    const float tx = cx - x0, ty = cy - y0;

    const struct vec2 *const a = &f->vel[y0 * f->w + x0];
    const struct vec2 *const b = a + f->w;
    const float topx = a[0].x + tx * (a[1].x - a[0].x);
    const float topy = a[0].y + tx * (a[1].y - a[0].y);
    const float botx = b[0].x + tx * (b[1].x - b[0].x);
    const float boty = b[0].y + tx * (b[1].y - b[0].y);

    return (struct vec2){ topx + ty * (botx - topx), topy + ty * (boty - topy) };
}

/* Semi-Lagrangian advection: each cell pulls from upstream. */
static void advect_velocity(struct fluid2d *const f, const float dt)
{
    #pragma omp parallel for if (f->w * f->h >= PARALLEL_CELLS)
    for (int j = 0; j < f->h; j++) {
        for (int i = 0; i < f->w; i++) {
            const struct vec2 v = f->vel[j * f->w + i];
            f->vel_tmp[j * f->w + i] = fluid2d_velocity_at(f,
                i - (v.x + f->through.x) * dt, j - (v.y + f->through.y) * dt);
        }
    }

    struct vec2 *const t = f->vel; f->vel = f->vel_tmp; f->vel_tmp = t;
}

/* Catmull-Rom weights for the four samples around a fraction t. */
static inline void cubic_weights(const float t, float w[const 4])
{
    w[0] = t * (-0.5f + t * (1.0f - 0.5f * t));
    w[1] = 1.0f + t * t * (-2.5f + 1.5f * t);
    w[2] = t * (0.5f + t * (2.0f - 1.5f * t));
    w[3] = t * t * (-0.5f + 0.5f * t);
}

static inline int clampi(const int v, const int hi)
{
    return v < 0 ? 0 : v > hi ? hi : v;
}

/* Bicubic dye at (x, y). The result is limited to the range of the four
 * nearest cells, so sharp edges do not ring. */
static inline struct rgb dye_at_edge(const struct fluid2d *const f,
                                const float x, const float y)
{
    const float cx = fminf(fmaxf(x, 0.0f), f->dye_w - 1);
    const float cy = fminf(fmaxf(y, 0.0f), f->dye_h - 1);
    const int x0 = (int)cx, y0 = (int)cy;
    float wx[4], wy[4];
    cubic_weights(cx - x0, wx);
    cubic_weights(cy - y0, wy);

    float sum[3] = { 0 }, lo[3] = { 1, 1, 1 }, hi[3] = { 0 };

    for (int m = 0; m < 4; m++) {
        const int row = clampi(y0 + m - 1, f->dye_h - 1) * f->dye_w;

        for (int n = 0; n < 4; n++) {
            const struct rgb d = f->dye[row + clampi(x0 + n - 1, f->dye_w - 1)];
            const float c[3] = { d.r, d.g, d.b };
            const int inner = (m == 1 || m == 2) && (n == 1 || n == 2);

            for (int k = 0; k < 3; k++) {
                sum[k] += wy[m] * wx[n] * c[k];
                if (inner) {
                    lo[k] = c[k] < lo[k] ? c[k] : lo[k];
                    hi[k] = c[k] > hi[k] ? c[k] : hi[k];
                }
            }
        }
    }

    for (int k = 0; k < 3; k++)
        sum[k] = sum[k] < lo[k] ? lo[k] : sum[k] > hi[k] ? hi[k] : sum[k];

    return (struct rgb){ sum[0], sum[1], sum[2] };
}

/* dye_at_edge, but four floats at a time where all 16 cells are well inside
 * the grid, which is nearly everywhere. */
static inline struct rgb dye_at(const struct fluid2d *const f,
                                const float x, const float y)
{
#ifdef __SSE__
    if (x >= 1.0f && y >= 1.0f && x < f->dye_w - 3 && y < f->dye_h - 3) {
        const int x0 = (int)x, y0 = (int)y;
        float wx[4], wy[4];
        cubic_weights(x - x0, wx);
        cubic_weights(y - y0, wy);

        /* Each load takes one cell's r, g, b and a float we ignore. */
        const struct rgb *row = &f->dye[(y0 - 1) * f->dye_w + x0 - 1];
        __m128 sum = _mm_setzero_ps();
        __m128 lo = _mm_set1_ps(1.0f), hi = _mm_setzero_ps();

        for (int m = 0; m < 4; m++, row += f->dye_w) {
            const __m128 a = _mm_loadu_ps(&row[0].r), b = _mm_loadu_ps(&row[1].r);
            const __m128 c = _mm_loadu_ps(&row[2].r), d = _mm_loadu_ps(&row[3].r);
            const __m128 line = _mm_add_ps(
                _mm_add_ps(_mm_mul_ps(a, _mm_set1_ps(wx[0])),
                           _mm_mul_ps(b, _mm_set1_ps(wx[1]))),
                _mm_add_ps(_mm_mul_ps(c, _mm_set1_ps(wx[2])),
                           _mm_mul_ps(d, _mm_set1_ps(wx[3]))));

            sum = _mm_add_ps(sum, _mm_mul_ps(line, _mm_set1_ps(wy[m])));
            if (m == 1 || m == 2) {
                lo = _mm_min_ps(lo, _mm_min_ps(b, c));
                hi = _mm_max_ps(hi, _mm_max_ps(b, c));
            }
        }

        float out[4];
        _mm_storeu_ps(out, _mm_min_ps(_mm_max_ps(sum, lo), hi));
        return (struct rgb){ out[0], out[1], out[2] };
    }
#endif
    return dye_at_edge(f, x, y);
}

void fluid2d_advect_dye(struct fluid2d *const f, const float dt)
{
    const int s = f->dye_scale;

    #pragma omp parallel for if (f->dye_w * f->dye_h >= PARALLEL_CELLS)
    for (int j = 0; j < f->dye_h; j++) {
        for (int i = 0; i < f->dye_w; i++) {
            const struct vec2 v = fluid2d_velocity_at(f, (i + 0.5f) / s - 0.5f,
                                                 (j + 0.5f) / s - 0.5f);
            f->dye_tmp[j * f->dye_w + i] = dye_at(f, i - v.x * dt * s,
                                                     j - v.y * dt * s);
        }
    }

    struct rgb *const t = f->dye; f->dye = f->dye_tmp; f->dye_tmp = t;
}

static inline struct vec2 at(const struct vec2 *const vel, const int w,
                             const int h, const int i, const int j)
{
    if (i < 0 || j < 0 || i >= w || j >= h)
        return (struct vec2){ 0.0f, 0.0f };
    return vel[j * w + i];
}

/* Passes of the tutorial's 3x3 divergence-removal kernel. */
static void smooth(struct vec2 **const vel, struct vec2 **const tmp,
                   const int w, const int h, const int passes)
{
    for (int k = 0; k < passes; k++) {
        const struct vec2 *const src = *vel;
        struct vec2 *const dst = *tmp;

        #pragma omp parallel for if (w * h >= PARALLEL_CELLS)
        for (int j = 0; j < h; j++) {
            for (int i = 0; i < w; i++) {
                const struct vec2 c  = at(src, w, h, i, j);
                const struct vec2 l  = at(src, w, h, i - 1, j);
                const struct vec2 r  = at(src, w, h, i + 1, j);
                const struct vec2 d  = at(src, w, h, i, j - 1);
                const struct vec2 u  = at(src, w, h, i, j + 1);
                const struct vec2 dl = at(src, w, h, i - 1, j - 1);
                const struct vec2 ur = at(src, w, h, i + 1, j + 1);
                const struct vec2 ul = at(src, w, h, i - 1, j + 1);
                const struct vec2 dr = at(src, w, h, i + 1, j - 1);

                const float a = dl.x + dl.y + ur.x + ur.y;
                const float b = ul.x - ul.y + dr.x - dr.y;

                dst[j * w + i] = (struct vec2){
                    c.x + 0.125f * (a + b + 2.0f * (l.x + r.x - d.x - u.x) - 4.0f * c.x),
                    c.y + 0.125f * (a - b - 2.0f * (l.y + r.y - d.y - u.y) - 4.0f * c.y),
                };
            }
        }

        *tmp = *vel;
        *vel = dst;
    }
}

/* Average each 2x2 block; an odd last row or column is repeated. */
static void restrict_half(const struct vec2 *const src, const int w, const int h,
                          struct fluid2d_level *const c)
{
    for (int j = 0; j < c->h; j++) {
        const int j0 = 2 * j, j1 = j0 + 1 < h ? j0 + 1 : j0;

        for (int i = 0; i < c->w; i++) {
            const int i0 = 2 * i, i1 = i0 + 1 < w ? i0 + 1 : i0;
            const struct vec2 p = src[j0 * w + i0], q = src[j0 * w + i1];
            const struct vec2 r = src[j1 * w + i0], s = src[j1 * w + i1];

            c->vel[j * c->w + i] = (struct vec2){
                0.25f * (p.x + q.x + r.x + s.x),
                0.25f * (p.y + q.y + r.y + s.y),
            };
        }
    }
}

/* Add the coarse grid's change (vel - vel_orig) to dst, bilinearly. */
static void add_correction(struct vec2 *const dst, const int w, const int h,
                           const struct fluid2d_level *const c)
{
    #pragma omp parallel for if (w * h >= PARALLEL_CELLS)
    for (int j = 0; j < h; j++) {
        const float y = fminf(fmaxf(0.5f * j - 0.25f, 0.0f), c->h - 1);
        const int y0 = (int)y < c->h - 2 ? (int)y : c->h - 2;
        const float ty = y - y0;

        for (int i = 0; i < w; i++) {
            const float x = fminf(fmaxf(0.5f * i - 0.25f, 0.0f), c->w - 1);
            const int x0 = (int)x < c->w - 2 ? (int)x : c->w - 2;
            const float tx = x - x0;

            const int k = y0 * c->w + x0;
            const int at4[4] = { k, k + 1, k + c->w, k + c->w + 1 };
            const float weight[4] = {
                (1 - tx) * (1 - ty), tx * (1 - ty), (1 - tx) * ty, tx * ty,
            };

            struct vec2 *const out = &dst[j * w + i];
            for (int n = 0; n < 4; n++) {
                out->x += weight[n] * (c->vel[at4[n]].x - c->vel_orig[at4[n]].x);
                out->y += weight[n] * (c->vel[at4[n]].y - c->vel_orig[at4[n]].y);
            }
        }
    }
}

/* Multigrid V-cycle: smooth, fix the large-scale error on a half-size grid,
 * then smooth again. `depth` indexes the next coarser grid. */
static void remove_divergence(struct fluid2d *const f, struct vec2 **const vel,
                              struct vec2 **const tmp, const int w, const int h,
                              const int depth, const int passes)
{
    smooth(vel, tmp, w, h, passes);

    if (depth < f->levels) {
        struct fluid2d_level *const c = &f->coarse[depth];

        restrict_half(*vel, w, h, c);
        memcpy(c->vel_orig, c->vel, (size_t)c->w * (size_t)c->h * sizeof *c->vel);
        remove_divergence(f, &c->vel, &c->vel_tmp, c->w, c->h, depth + 1, passes);
        add_correction(*vel, w, h, c);
        smooth(vel, tmp, w, h, passes);
    }
}

float fluid2d_curl(const struct fluid2d *const f, const int i, const int j)
{
    if (i < 1 || j < 1 || i > f->w - 2 || j > f->h - 2)
        return 0.0f;

    const struct vec2 *const c = &f->vel[j * f->w + i];
    return 0.5f * (c[1].y - c[-1].y - c[f->w].x + c[-f->w].x);
}

void fluid2d_confine(struct fluid2d *const f, const float strength,
                     const float dt)
{
    const int w = f->w, h = f->h;

    /* vel_tmp is free between steps: keep the curl in its x. */
    #pragma omp parallel for if (w * h >= PARALLEL_CELLS)
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++)
            f->vel_tmp[j * w + i].x = fluid2d_curl(f, i, j);
    }

    #pragma omp parallel for if (w * h >= PARALLEL_CELLS)
    for (int j = 2; j < h - 2; j++) {
        for (int i = 2; i < w - 2; i++) {
            const struct vec2 *const c = &f->vel_tmp[j * w + i];
            /* Leave weak spin alone: boosting it only amplifies grid noise. */
            if (fabsf(c->x) < 4.0f)
                continue;

            const float gx = fabsf(c[1].x) - fabsf(c[-1].x);
            const float gy = fabsf(c[w].x) - fabsf(c[-w].x);
            const float k = strength * dt * c->x / (sqrtf(gx * gx + gy * gy) + 1e-5f);

            f->vel[j * w + i].x += k * gy;
            f->vel[j * w + i].y -= k * gx;
        }
    }
}

void fluid2d_step_velocity(struct fluid2d *const f, const float dt,
                           const int iterations)
{
    advect_velocity(f, dt);
    remove_divergence(f, &f->vel, &f->vel_tmp, f->w, f->h, 0, iterations);
}

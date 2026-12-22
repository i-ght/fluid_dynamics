#include "fluid2d.h"

#include <math.h>
#include <stdlib.h>

int fluid2d_init(struct fluid2d *const f, const int w, const int h)
{
    *f = (struct fluid2d){ .w = w, .h = h };
    if (w < 2 || h < 2)
        return -1;

    const size_t n = (size_t)w * (size_t)h;
    f->vel     = calloc(n, sizeof *f->vel);
    f->vel_tmp = calloc(n, sizeof *f->vel_tmp);
    f->dye     = calloc(n, sizeof *f->dye);
    f->dye_tmp = calloc(n, sizeof *f->dye_tmp);

    if (!f->vel || !f->vel_tmp || !f->dye || !f->dye_tmp) {
        fluid2d_free(f);
        return -1;
    }
    return 0;
}

void fluid2d_free(struct fluid2d *const f)
{
    free(f->vel);
    free(f->vel_tmp);
    free(f->dye);
    free(f->dye_tmp);
    *f = (struct fluid2d){ 0 };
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
            const float dx = i - x, dy = j - y;
            const float a = 1.0f - (dx * dx + dy * dy) / (radius * radius);
            if (a <= 0.0f)
                continue;

            struct vec2 *const v = &f->vel[j * f->w + i];
            v->x += a * (vel.x - v->x);
            v->y += a * (vel.y - v->y);

            struct rgb *const d = &f->dye[j * f->w + i];
            d->r = fminf(d->r + a * dye.r, 1.0f);
            d->g = fminf(d->g + a * dye.g, 1.0f);
            d->b = fminf(d->b + a * dye.b, 1.0f);
        }
    }
}

/* Semi-Lagrangian advection: each cell pulls from upstream, bilinearly.
 * src and dst hold `comps` interleaved floats per cell. */
static inline void advect(const struct fluid2d *const f,
                          const float *const src, float *const dst,
                          const int comps, const float dt)
{
    const int w = f->w, h = f->h;

    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            const struct vec2 v = f->vel[j * w + i];
            const float x = fminf(fmaxf(i - v.x * dt, 0.0f), w - 1);
            const float y = fminf(fmaxf(j - v.y * dt, 0.0f), h - 1);

            const int x0 = (int)x < w - 2 ? (int)x : w - 2;
            const int y0 = (int)y < h - 2 ? (int)y : h - 2;
            const float tx = x - x0, ty = y - y0;

            const float *const a = src + (size_t)(y0 * w + x0) * comps;
            const float *const b = a + (size_t)w * comps;
            float *const out = dst + (size_t)(j * w + i) * comps;

            for (int c = 0; c < comps; c++) {
                const float top = a[c] + tx * (a[c + comps] - a[c]);
                const float bot = b[c] + tx * (b[c + comps] - b[c]);
                out[c] = top + ty * (bot - top);
            }
        }
    }
}

static inline struct vec2 at(const struct fluid2d *const f,
                             const int i, const int j)
{
    if (i < 0 || j < 0 || i >= f->w || j >= f->h)
        return (struct vec2){ 0.0f, 0.0f };
    return f->vel[j * f->w + i];
}

/* One pass of the tutorial's 3x3 divergence-removal kernel. */
static void remove_divergence(struct fluid2d *const f)
{
    for (int j = 0; j < f->h; j++) {
        for (int i = 0; i < f->w; i++) {
            const struct vec2 c  = at(f, i, j);
            const struct vec2 l  = at(f, i - 1, j),     r  = at(f, i + 1, j);
            const struct vec2 d  = at(f, i, j - 1),     u  = at(f, i, j + 1);
            const struct vec2 dl = at(f, i - 1, j - 1), ur = at(f, i + 1, j + 1);
            const struct vec2 ul = at(f, i - 1, j + 1), dr = at(f, i + 1, j - 1);

            const float a = dl.x + dl.y + ur.x + ur.y;
            const float b = ul.x - ul.y + dr.x - dr.y;

            f->vel_tmp[j * f->w + i] = (struct vec2){
                c.x + 0.125f * (a + b + 2.0f * (l.x + r.x - d.x - u.x) - 4.0f * c.x),
                c.y + 0.125f * (a - b - 2.0f * (l.y + r.y - d.y - u.y) - 4.0f * c.y),
            };
        }
    }

    struct vec2 *const t = f->vel; f->vel = f->vel_tmp; f->vel_tmp = t;
}

void fluid2d_step(struct fluid2d *const f, const float dt, const int iterations)
{
    advect(f, &f->vel->x, &f->vel_tmp->x, 2, dt);
    struct vec2 *const v = f->vel; f->vel = f->vel_tmp; f->vel_tmp = v;

    for (int k = 0; k < iterations; k++)
        remove_divergence(f);

    advect(f, &f->dye->r, &f->dye_tmp->r, 3, dt);
    struct rgb *const d = f->dye; f->dye = f->dye_tmp; f->dye_tmp = d;
}

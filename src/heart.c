#include "heart.h"

enum { SPOKES = 96, RINGS = 44, ALONG = 200, AROUND = 240 };

static const float speed = 150.0f;    /* of both waves, cells per second */
static const float seen = 300.0f;     /* radius of the sea that is drawn */

void heart_defaults(struct heart *const h)
{
    h->press = 1;
    h->twist = 1;
    h->bpm = 60;
}

void heart_reset(struct heart *const h)
{
    const float press = h->press, twist = h->twist, bpm = h->bpm;
    SDL_zerop(h);
    h->press = press;
    h->twist = twist;
    h->bpm = bpm;
}

/* One squeeze, `length` seconds long, starting `from` seconds into a beat. */
static float squeeze(const float since, const float from, const float length)
{
    const float t = (since - from) / length;
    return t > 0 && t < 1 ? SDL_sinf(SDL_PI_F * t) : 0;
}

void heart_step(struct heart *const h, const float dt)
{
    const int parts = (int)SDL_ceilf(dt * speed / 0.4f);
    const float step = dt / (parts > 0 ? parts : 1);

    for (int part = 0; part < parts; part++) {
        h->since += step;
        if (h->since >= 60.0f / h->bpm)
            h->since = 0;
        /* Lub, then a lighter dub. */
        const float beat = squeeze(h->since, 0, 0.16f) +
                           0.55f * squeeze(h->since, 0.26f, 0.13f);

        float lift[HEART_CELLS], spin[HEART_CELLS];
        /* Each beat, by the strength of its forces, folds the sea further;
         * let go, it falls flat again. */
        const float force = 0.5f * (h->press + SDL_fabsf(h->twist));
        h->fold = SDL_clamp(h->fold + step * (h->folding ? 0.8f * force * beat
                                                         : -0.35f), 0.0f, 1.0f);

        for (int i = 0; i < HEART_CELLS; i++) {
            const float r = i + 0.5f;
            const int in = i ? i - 1 : 0;
            const int out = i < HEART_CELLS - 1 ? i + 1 : i;
            /* The way-round wave vanishes at the middle. */
            const float inner = i ? h->round[in] : -h->round[0];

            lift[i] = speed * speed * (h->height[out] - 2 * h->height[i] +
                      h->height[in] + (h->height[out] - h->height[in]) / (2 * r))
                      - 3.0f * h->height[i]
                      - 6500.0f * h->press * beat * SDL_expf(-r * r / 700.0f);
            spin[i] = speed * speed * (h->round[out] - 2 * h->round[i] + inner +
                      (h->round[out] - inner) / (2 * r) - h->round[i] / (r * r))
                      - 3.0f * h->round[i]
                      + 6000.0f * h->twist * beat * (r / 30.0f) * SDL_expf(-r * r / 900.0f);
        }
        for (int i = 0; i < HEART_CELLS; i++) {
            /* Die away, and soak up at the far edge so nothing comes back. */
            const float far = SDL_max(i - (HEART_CELLS - 80), 0) / 80.0f;
            const float drag = 1.0f - (0.9f + 14.0f * far * far) * step;
            h->rise[i] = (h->rise[i] + lift[i] * step) * drag;
            h->turn[i] = (h->turn[i] + spin[i] * step) * drag;
            h->height[i] += h->rise[i] * step;
            h->round[i] += h->turn[i] * step;
        }
    }
}

static float along(const float *const field, const float r)
{
    const float x = SDL_clamp(r - 0.5f, 0.0f, HEART_CELLS - 1.001f);
    const int i = (int)x;
    return field[i] + (x - i) * (field[i + 1] - field[i]);
}

/* `fold` is the eased shape, `twist` the setting. */
struct view { float cx, cy, focal, sin, cos, yaw, distance, fold, twist; };

static SDL_FPoint project(const struct view *const v, const float x,
                          const float y, const float z)
{
    const float up = y * v->cos + z * v->sin;
    const float depth = v->distance + z * v->cos - y * v->sin;

    return (SDL_FPoint){ v->cx + v->focal * x / depth,
                         v->cy - v->focal * up / depth };
}

/* The outline of a heart, turned about its upright axis: `s` goes from the
 * point at the bottom (0), round the shoulder, to the notch at the top (1). */
static void outline(const float s, float *const out, float *const y)
{
    const float t = SDL_PI_F * (1 - s), a = SDL_sinf(t);
    *out = 11.0f * 16.0f * a * SDL_sqrtf(SDL_fabsf(a));   /* plumper than a^3 */
    *y = 11.0f * (13 * SDL_cosf(t) - 5 * SDL_cosf(2 * t) - 2 * SDL_cosf(3 * t) -
                  SDL_cosf(4 * t) + 2.5f);
}

/* The point of the sea that rests at radius r, angle a, as seen. */
static SDL_FPoint place(const struct heart *const h, const struct view *const v,
                        const float r, const float a)
{
    const float s = r / seen;
    /* The twist too is drawn larger than life. Folding winds the whole sea. */
    const float twisted = v->yaw + a +
                          along(h->round, r) * (4.0f + r / 18.0f) / (r + 10.0f) +
                          v->fold * 1.6f * SDL_PI_F * v->twist * s;
    const float c = SDL_cosf(twisted), n = SDL_sinf(twisted);
    /* Heights are drawn larger than life, more so far out, where the wave
     * has spread thin. */
    const float wave = along(h->height, r) * (1.0f + r / 70.0f);

    float out, y;
    outline(s, &out, &y);
    out *= 1 + wave / 220.0f;                   /* the heart squeezes too */
    y += 22.0f * n * SDL_sinf(SDL_PI_F * s);    /* rings lie aslant */

    const float flat = r + (out - r) * v->fold;
    return project(v, flat * c, wave * (1 - v->fold) + y * v->fold, flat * n);
}

/* The braid down the middle of the heart, from the notch to the point. */
static void braid(const struct view *const v, SDL_Renderer *const ren)
{
    SDL_FPoint line[ALONG];
    float unused, top, bottom;
    outline(1, &unused, &top);
    outline(0, &unused, &bottom);

    SDL_SetRenderDrawColor(ren, 120, 220, 255, (Uint8)(150 * v->fold * v->fold));
    for (int k = 0; k < 6; k++) {
        for (int n = 0; n < ALONG; n++) {
            const float u = (float)n / (ALONG - 1);
            const float wide = 34.0f * SDL_sqrtf(SDL_sinf(SDL_PI_F * u) + 1e-4f);
            const float a = v->yaw + 2 * SDL_PI_F * k / 6 +
                            5.0f * u * (k & 1 ? 1 : -1);
            line[n] = project(v, wide * SDL_cosf(a), top + (bottom - top) * u,
                              wide * SDL_sinf(a));
        }
        SDL_RenderLines(ren, line, ALONG);
    }
}

void heart_draw(const struct heart *const h, SDL_Renderer *const ren,
                const float width, const float height, const float yaw,
                const float pitch, const float distance)
{
    const struct view v = {
        width / 2, height * (0.48f + 0.02f * SDL_sinf(pitch)),
        /* Narrower from above, where the whole disc shows. */
        height * (1.6f - 0.45f * SDL_powf(SDL_sinf(pitch), 6)),
        SDL_sinf(pitch), SDL_cosf(pitch), yaw, 760.0f * distance,
        h->fold * h->fold * (3 - 2 * h->fold), h->twist,
    };
    SDL_FPoint line[AROUND + 1];

    SDL_SetRenderDrawColor(ren, 6, 9, 16, 255);
    SDL_RenderClear(ren);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_ADD);

    for (int k = 1; k <= RINGS; k++) {
        const float r = seen * k / RINGS;
        /* The crest of the passing beat lights up. */
        const float stir = SDL_fabsf(along(h->height, r)) * SDL_sqrtf(r);
        SDL_SetRenderDrawColor(ren, 0, 230, 235,
                               (Uint8)SDL_min(45.0f + 3.0f * stir, 255.0f));
        for (int n = 0; n <= AROUND; n++)
            line[n] = place(h, &v, r, 2 * SDL_PI_F * n / AROUND);
        SDL_RenderLines(ren, line, AROUND + 1);
    }
    /* Threads out from the middle, leaning both ways so that they cross into a
     * weave; four straight ones are red, to show the twist. */
    for (int k = 0; k < SPOKES + 4; k++) {
        const bool red = k >= SPOKES;
        const float a = 2 * SDL_PI_F * (red ? (k - SPOKES) / 4.0f
                                            : (float)k / SPOKES);
        for (int n = 0; n < ALONG; n++) {
            const float r = 2.0f + (seen - 2.0f) * n / (ALONG - 1);
            line[n] = place(h, &v, r, a + (red ? 0 : (k & 1 ? r : -r) * 0.004f));
        }
        if (red)
            SDL_SetRenderDrawColor(ren, 255, 45, 70, 255);
        else
            SDL_SetRenderDrawColor(ren, 0, 230, 235, 80);
        SDL_RenderLines(ren, line, ALONG);
        if (red) {                          /* twice, a pixel apart, to bolden */
            for (int n = 0; n < ALONG; n++)
                line[n].y += 1;
            SDL_RenderLines(ren, line, ALONG);
        }
    }
    if (v.fold > 0)
        braid(&v, ren);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

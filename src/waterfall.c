/* A waterfall: a river over a lip, onto a ledge of boulders, into a pool.
 * Time runs fast, a day a minute. By night it freezes: the river dwindles,
 * icicles grow into columns, the rock frosts and the pool skins over. By day it
 * thaws, dripping and dropping ice. The freezing follows the clock, not any
 * working-out of heat.
 *
 * Each drop falls under gravity, slides over the rock, and where it strikes
 * hard it may bounce off as spray. In the pool it turns to foam and drifts
 * away. The mist and the pool's ripples are drawn for looks, and drops do not
 * push on each other. The pool is at height nought; z comes toward you.
 *
 * Drag to look round, wheel to zoom, Q/A more or less water, left/right an hour
 * back or on, up/down speed, space pause, Esc quits. */

#include <SDL3/SDL.h>

#include "sims.h"

enum { WIDTH = 1280, HEIGHT = 900, DROPS = 34000, MIST = 450, ICICLES = 120,
       SHARDS = 160, JOINTS = 7, STARS = 220, COLS = 130, ROWS = 160,
       QUADS = DROPS * 2 };

static const float gravity = 7.0f;
static const float day_seconds = 60;
static const float left = -4.5f, right = 4.5f, far_z = -3.0f, near_z = 5.0f;

enum kind { GONE, FALLING, FOAM };
struct drop { enum kind kind; float x, y, z, vx, vy, vz, age; };
struct puff { float x, y, z, age, life; };
struct view { float yaw, pitch, zoom; };
struct icicle { float x, y, z, longest, wide, from; };
struct shard { bool live; float x, y, z, vx, vy, vz, size; };
struct light { float day, dusk; SDL_FColor ambient, top, low; };
struct fall {
    struct icicle icicles[ICICLES];
    struct shard shards[SHARDS];
    float hour, ice;                 /* 0 to 24; 0 open water, 1 frozen */
    bool thawing;
    int next_shard;
    struct drop drops[DROPS];
    struct puff mist[MIST];
    int next, next_puff;
    float owed, time, flow;
    Uint64 random;
};

static float chance(struct fall *const f)
{
    return SDL_randf_r(&f->random);
}

static float smooth(const float from, const float to, const float x)
{
    const float t = SDL_clamp((x - from) / (to - from), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

static float boulder(const float x, const float z, const float at_x,
                     const float at_z, const float r, const float tall)
{
    const float sq = ((x - at_x) * (x - at_x) + (z - at_z) * (z - at_z)) / (r * r);
    return sq < 1 ? tall * SDL_sqrtf(1 - sq) : 0;
}

static float crag(const float x, const float z)
{
    return 0.05f * SDL_sinf(5.3f * x + 1.7f * z) +
           0.04f * SDL_sinf(9.0f * x - 6.0f * z) +
           0.03f * SDL_sinf(12.0f * z + 3.0f * x);
}

/* The rock's height, as the water meets it: smooth, or drops would snag. */
static float ground(const float x, const float z)
{
    const float lip = 0.12f * SDL_sinf(2.3f * x);       /* not a straight edge */
    float h = 3.0f - 1.45f * smooth(0.0f, 0.15f, z - lip) -
              1.95f * smooth(1.0f, 1.2f, z + lip);

    h += boulder(x, z, -0.45f, 0.75f, 0.34f, 0.32f) +
         boulder(x, z, 0.55f, 0.6f, 0.25f, 0.25f) +
         boulder(x, z, 0.1f, -0.9f, 0.22f, 0.2f) +
         boulder(x, z, -1.0f, 2.0f, 0.4f, 0.65f) +
         boulder(x, z, 1.25f, 2.5f, 0.5f, 0.75f);

    /* Banks either side of the river, falling away to the shore. */
    const float bank = smooth(1.2f, 2.2f, SDL_fabsf(x));
    return h + bank * (0.55f - 0.35f * smooth(1.4f, 3.5f, z));
}

/* And as it is drawn. */
static float rough(const float x, const float z)
{
    const float h = ground(x, z);
    return h + crag(x, z) * (h < 0 ? 1 : 0.5f + 1.5f * smooth(1.1f, 2.0f, SDL_fabsf(x)));
}

/* How high the sun stands: 1 at noon, -1 at midnight. */
static float sun_height(const float hour)
{
    return SDL_sinf(2 * SDL_PI_F * (hour - 6) / 24);
}

static float icicle_length(const struct icicle *const c, const float ice)
{
    return c->longest * smooth(c->from, c->from + 0.55f, ice);
}

/* The pool freezes from the shore in toward where the water lands. */
static bool frozen(const float x, const float z, const float ice)
{
    const float from = SDL_sqrtf(0.6f * x * x + (z - 1.55f) * (z - 1.55f));
    return from > 4.6f - 4.0f * ice + 2 * crag(x, z);
}

static void drop_shard(struct fall *const f, const float x, const float y,
                       const float z, const float size)
{
    f->shards[f->next_shard] = (struct shard){
        true, x, y, z, 0.3f * (chance(f) - 0.5f), 0, 0.2f + 0.3f * chance(f),
        size };
    f->next_shard = (f->next_shard + 1) % SHARDS;
}

static void add_drop(struct fall *const f, const struct drop d)
{
    f->drops[f->next] = d;
    f->next = (f->next + 1) % DROPS;
}

/* The clock, the ice, and what the ice lets fall. */
static void weather(struct fall *const f, const float dt)
{
    f->hour = SDL_fmodf(f->hour + dt * 24 / day_seconds + 24, 24);
    const bool warm = sun_height(f->hour) > 0.15f;
    const float before = f->ice;
    f->ice = SDL_clamp(f->ice + dt * (warm ? -1.0f / 17 : 1.0f / 22), 0.0f, 1.0f);
    f->thawing = f->ice < before;

    if (f->thawing)
        for (int i = 0; i < ICICLES; i++) {
            const struct icicle *const c = &f->icicles[i];
            const float len = icicle_length(c, f->ice);
            if (len < 0.05f)
                continue;
            if (chance(f) < 0.9f * dt)
                add_drop(f, (struct drop){ FALLING, c->x, c->y - len, c->z,
                                           0, -0.3f, 0.05f, 0 });
            if (chance(f) < 0.05f * dt)
                drop_shard(f, c->x, c->y - len * chance(f), c->z + 0.05f,
                           c->wide * (0.6f + chance(f)));
        }

    for (int i = 0; i < SHARDS; i++) {
        struct shard *const d = &f->shards[i];
        if (!d->live)
            continue;
        d->vy -= gravity * dt;
        d->x += d->vx * dt;
        d->y += d->vy * dt;
        d->z += d->vz * dt;
        const float h = SDL_max(ground(d->x, d->z), 0.0f);
        if (d->y < h) {
            d->live = false;
            for (int k = 0; k < 40; k++)
                add_drop(f, (struct drop){ FALLING, d->x, h + 0.03f, d->z,
                    1.6f * (chance(f) - 0.5f), 0.4f + 1.4f * chance(f),
                    1.6f * (chance(f) - 0.5f), 0 });
        }
    }
}

static void puff_at(struct fall *const f, const float x, const float y,
                    const float z)
{
    struct puff *const p = &f->mist[f->next_puff];
    f->next_puff = (f->next_puff + 1) % MIST;
    *p = (struct puff){ x, y, z, 0, 1.2f + 1.6f * chance(f) };
}

static void step(struct fall *const f, const float dt)
{
    f->time += dt;
    weather(f, dt);

    /* The river, thicker in some strands than others. */
    /* Freezing, it dwindles to a trickle. */
    const float running = f->flow * (1 - 0.93f * smooth(0.05f, 0.85f, f->ice));
    for (f->owed += 4600 * running * dt; f->owed >= 1; f->owed--) {
        float x;
        do
            x = 2.2f * chance(f) - 1.1f;
        while (chance(f) > 0.6f + 0.4f * SDL_sinf(11 * x + 0.7f * f->time));
        f->drops[f->next] = (struct drop){
            FALLING, x, ground(x, -2.6f) + 0.12f * chance(f), -2.6f,
            0, 0, 1.2f + 0.3f * chance(f), 0 };
        f->next = (f->next + 1) % DROPS;
    }

    for (int i = 0; i < DROPS; i++) {
        struct drop *const d = &f->drops[i];
        switch (d->kind) {
        case GONE:
            break;
        case FALLING: {
            d->vy -= gravity * dt;
            d->x += d->vx * dt;
            d->y += d->vy * dt;
            d->z += d->vz * dt;

            if (d->y <= 0 && ground(d->x, d->z) < 0) {
                /* Into the pool, or onto its ice. */
                if (frozen(d->x, d->z, f->ice)) {
                    d->kind = GONE;
                    break;
                }
                const float hit = -d->vy;
                if (hit > 2 && chance(f) < 0.3f) {
                    d->y = 0.01f;
                    d->vy = hit * (0.12f + 0.3f * chance(f));
                    d->vx += 1.6f * (chance(f) - 0.5f);
                    d->vz += 1.4f * (chance(f) - 0.35f);
                    if (chance(f) < 0.04f)
                        puff_at(f, d->x, 0.05f, d->z);
                } else {
                    d->kind = FOAM;
                    d->y = 0;
                    d->age = 0;
                    d->vx = 1.4f * (chance(f) - 0.5f);
                    d->vz = 0.3f + 0.8f * chance(f);
                }
                break;
            }

            const float h = ground(d->x, d->z);
            if (d->y < h) {
                const float e = 0.03f;
                const float sx = SDL_clamp((ground(d->x + e, d->z) - h) / e, -2.0f, 2.0f);
                const float sz = SDL_clamp((ground(d->x, d->z + e) - h) / e, -2.0f, 2.0f);
                const float len = SDL_sqrtf(sx * sx + 1 + sz * sz);
                const float nx = -sx / len, ny = 1 / len, nz = -sz / len;
                const float into = d->vx * nx + d->vy * ny + d->vz * nz;

                d->y = h;
                if (into < 0) {
                    /* A hard landing may throw it off again. */
                    const float bounce = into < -2 && chance(f) < 0.25f
                                         ? 1.2f + 0.4f * chance(f) : 1;
                    d->vx -= bounce * into * nx;
                    d->vy -= bounce * into * ny;
                    d->vz -= bounce * into * nz;
                    if (bounce > 1) {
                        d->vx += chance(f) - 0.5f;
                        if (chance(f) < 0.02f)
                            puff_at(f, d->x, h + 0.05f, d->z);
                    }
                }
                /* The river's own push, downstream. */
                d->vz += (1.3f - d->vz) * SDL_min(2 * dt, 1.0f);
                d->vx -= d->vx * SDL_min(dt, 1.0f);
            }
            if (d->z > near_z || SDL_fabsf(d->x) > right)
                d->kind = GONE;
            break;
        }
        case FOAM:
            d->age += dt;
            if (frozen(d->x, d->z, f->ice)) {      /* caught in the ice */
                d->kind = GONE;
                break;
            }
            d->x += d->vx * dt;
            d->z += d->vz * dt;
            d->vx *= 1 - 0.8f * dt;
            d->vz += (0.55f - d->vz) * dt;
            if (ground(d->x, d->z) > 0) {          /* round the rocks */
                d->x -= 2 * d->vx * dt;
                d->z -= d->vz * dt;
                d->vx = -d->vx + (d->x > 0 ? 0.2f : -0.2f);
            }
            if (d->age > 3.5f || d->z > near_z)
                d->kind = GONE;
            break;
        }
    }

    for (int i = 0; i < MIST; i++) {
        struct puff *const p = &f->mist[i];
        p->age += dt;
        p->y += 0.3f * dt;
        p->z += 0.12f * dt;
    }
}

static SDL_FPoint project(const struct view *const view, const float x,
                          const float y, const float z, float *const depth)
{
    const float c = SDL_cosf(view->yaw), s = SDL_sinf(view->yaw);
    const float zz = z - 0.8f, yy = y - 1.4f;
    const float across = x * c - zz * s, toward = x * s + zz * c;
    const float up = yy * SDL_cosf(view->pitch) - toward * SDL_sinf(view->pitch);
    const float close = toward * SDL_cosf(view->pitch) + yy * SDL_sinf(view->pitch);
    const float away = SDL_max(9 - close, 1.0f);
    const float k = view->zoom * 1500 / away;

    if (depth)
        *depth = away;
    return (SDL_FPoint){ WIDTH / 2 + k * across, HEIGHT / 2 - k * up };
}

static SDL_FColor mix(const SDL_FColor a, const SDL_FColor b, const float t)
{
    return (SDL_FColor){ a.r + t * (b.r - a.r), a.g + t * (b.g - a.g),
                         a.b + t * (b.b - a.b), a.a + t * (b.a - a.a) };
}

/* A colour as the hour's light shows it. */
static SDL_FColor lit_by(const struct light *const l, const SDL_FColor c)
{
    return (SDL_FColor){ SDL_min(c.r * l->ambient.r, 1.0f),
                         SDL_min(c.g * l->ambient.g, 1.0f),
                         SDL_min(c.b * l->ambient.b, 1.0f), c.a };
}

static struct light light_at(const float hour)
{
    const float h = sun_height(hour);
    struct light l;
    l.day = smooth(-0.2f, 0.4f, h);
    l.dusk = SDL_max(1 - SDL_fabsf(h) / 0.35f, 0.0f);
    l.ambient = mix((SDL_FColor){ 0.5f, 0.65f, 1.0f, 1 },
                    (SDL_FColor){ 1.55f, 1.45f, 1.3f, 1 }, l.day);
    l.ambient = mix(l.ambient, (SDL_FColor){ 1.5f, 0.95f, 0.75f, 1 }, 0.6f * l.dusk);
    l.top = mix((SDL_FColor){ 0.01f, 0.02f, 0.07f, 1 },
                (SDL_FColor){ 0.25f, 0.5f, 0.85f, 1 }, l.day);
    l.low = mix((SDL_FColor){ 0.04f, 0.08f, 0.17f, 1 },
                (SDL_FColor){ 0.7f, 0.83f, 0.95f, 1 }, l.day);
    l.low = mix(l.low, (SDL_FColor){ 0.95f, 0.5f, 0.3f, 1 }, 0.8f * l.dusk);
    return l;
}

static void blot(SDL_Renderer *const ren, SDL_Texture *const soft,
                 const float x, const float y, const float r,
                 const SDL_FColor c)
{
    static const int corner[6] = { 0, 1, 2, 0, 2, 3 };
    const SDL_Vertex v[4] = {
        { .position = { x - r, y - r }, .color = c, .tex_coord = { 0, 0 } },
        { .position = { x + r, y - r }, .color = c, .tex_coord = { 1, 0 } },
        { .position = { x + r, y + r }, .color = c, .tex_coord = { 1, 1 } },
        { .position = { x - r, y + r }, .color = c, .tex_coord = { 0, 1 } } };
    SDL_RenderGeometry(ren, soft, v, 4, corner, 6);
}

/* Sky, stars, sun and moon. */
static void draw_sky(SDL_Renderer *const ren, SDL_Texture *const soft,
                     const struct fall *const f, const struct light *const l)
{
    static const int corner[6] = { 0, 1, 2, 0, 2, 3 };
    const SDL_Vertex v[4] = {
        { .position = { 0, 0 }, .color = l->top },
        { .position = { WIDTH, 0 }, .color = l->top },
        { .position = { WIDTH, 0.4f * HEIGHT }, .color = l->low },
        { .position = { 0, 0.4f * HEIGHT }, .color = l->low } };
    SDL_SetRenderDrawColorFloat(ren, l->low.r, l->low.g, l->low.b, 1);
    SDL_RenderClear(ren);
    SDL_RenderGeometry(ren, NULL, v, 4, corner, 6);

    Uint64 random = 7;
    for (int i = 0; i < STARS; i++) {
        const float x = WIDTH * SDL_randf_r(&random);
        const float y = 0.3f * HEIGHT * SDL_randf_r(&random);
        const float twinkle = 0.6f + 0.4f * SDL_sinf(3 * f->time + i);
        blot(ren, soft, x, y, 1.5f + 1.5f * SDL_randf_r(&random),
             (SDL_FColor){ 1, 1, 1, twinkle * (1 - l->day) });
    }

    /* Each crosses the sky in its half of the day. */
    for (int moon = 0; moon < 2; moon++) {
        const float t = SDL_fmodf(f->hour - 6 - 12 * moon + 24, 24) / 12;
        if (t > 1)
            continue;
        const float x = WIDTH * (0.08f + 0.84f * t);
        const float y = HEIGHT * (0.2f - 0.15f * SDL_sinf(SDL_PI_F * t));
        const SDL_FColor c = moon ? (SDL_FColor){ 0.85f, 0.9f, 1, 1 }
                                  : (SDL_FColor){ 1, 0.9f, 0.6f, 1 };
        blot(ren, soft, x, y, moon ? 70 : 130, (SDL_FColor){ c.r, c.g, c.b, 0.3f });
        for (int k = 0; k < 3; k++)
            blot(ren, soft, x, y, moon ? 22 : 34, c);
    }
}

/* The rock and the pool, drawn far to near. */
static void draw_land(SDL_Renderer *const ren, const struct view *const view,
                      const struct fall *const f, const struct light *const l)
{
    static SDL_Vertex grid[ROWS + 1][COLS + 1], verts[ROWS * COLS * 6];
    static float depth[ROWS + 1][COLS + 1], height[ROWS + 1][COLS + 1];
    static float slope_x[ROWS + 1][COLS + 1], slope_z[ROWS + 1][COLS + 1];
    static int head[2048], link[ROWS * COLS];
    static bool made = false;

    if (!made) {                                 /* the rock never moves */
        for (int j = 0; j <= ROWS; j++)
            for (int i = 0; i <= COLS; i++) {
                const float x = left + (right - left) * i / COLS;
                const float z = far_z + (near_z - far_z) * j / ROWS;
                const float h = rough(x, z), e = 0.04f;
                height[j][i] = h;
                slope_x[j][i] = (rough(x + e, z) - h) / e;
                slope_z[j][i] = (rough(x, z + e) - h) / e;
            }
        made = true;
    }

    for (int j = 0; j <= ROWS; j++)
        for (int i = 0; i <= COLS; i++) {
            const float x = left + (right - left) * i / COLS;
            const float z = far_z + (near_z - far_z) * j / ROWS;
            const float h = height[j][i], sx = slope_x[j][i], sz = slope_z[j][i];
            const float len = SDL_sqrtf(sx * sx + 1 + sz * sz);
            const float shade = 0.3f + 0.7f *
                SDL_clamp((0.8f - 0.3f * sx - 0.25f * sz) / len, 0.0f, 1.0f);
            /* Strata and blotches. */
            const float grain = 1 + 0.22f * SDL_sinf(23 * h + 3 * crag(x, z) * 20) +
                                0.18f * SDL_sinf(31 * x + 13 * z) *
                                SDL_sinf(29 * z - 17 * x);
            const float moss = h > 0.15f && sx * sx + sz * sz < 0.8f &&
                               SDL_fabsf(x) > 1.25f ? 1 : 0;
            SDL_FColor c = { shade * grain * (0.2f - 0.1f * moss),
                             shade * grain * (0.17f + 0.07f * moss),
                             shade * grain * (0.17f - 0.08f * moss), 1 };
            float y = h;

            if (h >= 0) {
                /* Frost settles on what faces up first. */
                const float frost = f->ice * SDL_clamp(1.3f / len + 0.15f, 0.0f, 0.85f);
                c = mix(c, (SDL_FColor){ 0.5f * shade + 0.15f, 0.56f * shade + 0.18f,
                                         0.66f * shade + 0.22f, 1 }, frost);
                c = lit_by(l, c);
            } else if (frozen(x, z, f->ice)) {
                y = 0.012f;
                const float crack = SDL_fabsf(SDL_sinf(4 * x + 3 * SDL_sinf(2 * z)) *
                                              SDL_sinf(5 * z + 2 * SDL_sinf(3 * x)));
                const float pale = crack < 0.06f ? 0.75f : 0.45f + 0.3f * crag(x, z) * 8;
                c = lit_by(l, (SDL_FColor){ 0.8f * pale, 0.9f * pale, pale, 1 });
            } else {
                /* Open water mirrors the sky, more so across the ripples. */
                const float from = SDL_sqrtf(0.6f * x * x + (z - 1.55f) * (z - 1.55f));
                const float wave = SDL_sinf(13 * from - 7 * f->time) *
                                   SDL_expf(-0.9f * from) +
                                   /* and a little chop from all quarters. */
                                   0.09f * (SDL_sinf(7.3f * x + 3.1f * z + 2.3f * f->time) +
                                            SDL_sinf(-2.2f * x + 8.7f * z - 1.7f * f->time +
                                                     1.5f * SDL_sinf(1.9f * x)) +
                                            SDL_sinf(5.1f * x - 6.4f * z + 2.9f * f->time +
                                                     1.5f * SDL_sinf(2.7f * z)));
                y = 0.03f * wave;
                const SDL_FColor deep = lit_by(l, (SDL_FColor){ 0.015f, 0.07f, 0.09f, 1 });
                const float mirror = SDL_clamp(0.22f + 0.6f * wave, 0.05f, 0.75f);
                c = mix(deep, mix(l->low, l->top, 0.4f), mirror);
            }
            grid[j][i] = (SDL_Vertex){
                .position = project(view, x, y, z, &depth[j][i]), .color = c };
        }

    SDL_memset(head, -1, sizeof head);
    for (int q = 0; q < ROWS * COLS; q++) {
        const int j = q / COLS, i = q % COLS;
        const float d = 0.25f * (depth[j][i] + depth[j][i + 1] +
                                 depth[j + 1][i] + depth[j + 1][i + 1]);
        const int b = (int)SDL_clamp(d * 100, 0.0f, 2047.0f);
        link[q] = head[b];
        head[b] = q;
    }

    int n = 0;
    for (int b = 2047; b >= 0; b--)
        for (int q = head[b]; q >= 0; q = link[q]) {
            const int j = q / COLS, i = q % COLS;
            verts[n++] = grid[j][i];
            verts[n++] = grid[j][i + 1];
            verts[n++] = grid[j + 1][i + 1];
            verts[n++] = grid[j][i];
            verts[n++] = grid[j + 1][i + 1];
            verts[n++] = grid[j + 1][i];
        }
    SDL_RenderGeometry(ren, NULL, verts, n, NULL, 0);
}

/* Icicles: knobbly, tapering, clear at the edges and bright down one side. */
static void draw_ice(SDL_Renderer *const ren, const struct view *const view,
                     const struct fall *const f, const struct light *const l)
{
    for (int i = 0; i < ICICLES; i++) {
        const struct icicle *const c = &f->icicles[i];
        const float len = icicle_length(c, f->ice);
        if (len < 0.02f)
            continue;
        const float thick = c->wide * (0.4f + 0.6f * f->ice);

        SDL_Vertex v[JOINTS * 3];
        for (int k = 0; k < JOINTS; k++) {
            const float t = (float)k / (JOINTS - 1);
            float depth;
            const SDL_FPoint at = project(view, c->x, c->y - len * t, c->z, &depth);
            const float knob = 1 + 0.3f * SDL_sinf(17 * t + i);
            const float half = view->zoom * 1500 * thick * knob *
                               (1 - 0.92f * t) / depth;
            const SDL_FColor edge = lit_by(l, (SDL_FColor){ 0.35f, 0.55f, 0.75f, 0.55f });
            const SDL_FColor core = lit_by(l, (SDL_FColor){ 0.72f, 0.85f, 0.95f, 0.85f });
            v[3 * k] = (SDL_Vertex){ .position = { at.x - half, at.y }, .color = edge };
            v[3 * k + 1] = (SDL_Vertex){ .position = { at.x - 0.3f * half, at.y }, .color = core };
            v[3 * k + 2] = (SDL_Vertex){ .position = { at.x + half, at.y }, .color = edge };
        }
        int indices[(JOINTS - 1) * 12], n = 0;
        for (int k = 0; k < JOINTS - 1; k++)
            for (int side = 0; side < 2; side++) {
                const int a = 3 * k + side;
                const int quad[6] = { a, a + 1, a + 4, a, a + 4, a + 3 };
                for (int m = 0; m < 6; m++)
                    indices[n++] = quad[m];
            }
        SDL_RenderGeometry(ren, NULL, v, JOINTS * 3, indices, n);
    }

    for (int i = 0; i < SHARDS; i++) {
        const struct shard *const d = &f->shards[i];
        if (!d->live)
            continue;
        float depth;
        const SDL_FPoint at = project(view, d->x, d->y, d->z, &depth);
        const float r = view->zoom * 1700 * d->size / depth;
        const float turn = 5 * d->y + i;
        const SDL_FColor c = lit_by(l, (SDL_FColor){ 0.7f, 0.85f, 0.95f, 0.85f });
        SDL_Vertex v[3];
        for (int k = 0; k < 3; k++) {
            const float a = turn + 2.1f * k;
            v[k] = (SDL_Vertex){ .position = { at.x + r * SDL_cosf(a) * (k ? 1 : 2),
                                               at.y + r * SDL_sinf(a) * (k ? 1 : 2) },
                                 .color = c };
        }
        SDL_RenderGeometry(ren, NULL, v, 3, NULL, 0);
    }
}

/* A soft blot stretched from tail to head. */
static void smear(SDL_Vertex *const v, const SDL_FPoint tail,
                  const SDL_FPoint head, const float wide, const SDL_FColor c)
{
    const float dx = head.x - tail.x, dy = head.y - tail.y;
    const float len = SDL_sqrtf(dx * dx + dy * dy);
    const float ux = len > 1e-3f ? dx / len : 1, uy = len > 1e-3f ? dy / len : 0;
    const float ex = ux * wide / 2, ey = uy * wide / 2;
    const float nx = -uy * wide / 2, ny = ux * wide / 2;

    v[0] = (SDL_Vertex){ { head.x + ex + nx, head.y + ey + ny }, c, { 1, 0 } };
    v[1] = (SDL_Vertex){ { head.x + ex - nx, head.y + ey - ny }, c, { 1, 1 } };
    v[2] = (SDL_Vertex){ { tail.x - ex - nx, tail.y - ey - ny }, c, { 0, 1 } };
    v[3] = (SDL_Vertex){ { tail.x - ex + nx, tail.y - ey + ny }, c, { 0, 0 } };
}

static void draw(SDL_Renderer *const ren, SDL_Texture *const soft,
                 const struct view *const view, const struct fall *const f)
{
    static SDL_Vertex verts[QUADS * 4];
    static int indices[QUADS * 6];
    static const int corner[6] = { 0, 1, 2, 0, 2, 3 };
    const struct light l = light_at(f->hour);

    for (int q = 0; q < QUADS; q++)
        for (int k = 0; k < 6; k++)
            indices[6 * q + k] = 4 * q + corner[k];

    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    draw_sky(ren, soft, f, &l);
    draw_land(ren, view, f, &l);

    /* First the water's reflection in the open pool, then the water. */
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1)
            draw_ice(ren, view, f, &l);
        int n = 0;
        for (int i = 0; i < DROPS; i++) {
            const struct drop *const d = &f->drops[i];
            if (d->kind == GONE)
                continue;
            if (pass == 0 && (d->kind == FOAM || i % 2 || d->z < 1.1f ||
                              ground(d->x, d->z) >= 0 ||
                              frozen(d->x, d->z, f->ice)))
                continue;
            const float flip = pass ? 1 : -0.8f;
            float depth;
            const SDL_FPoint head = project(view, d->x, flip * d->y, d->z, &depth);
            SDL_FPoint tail = head;
            SDL_FColor c;
            float wide = 46 / depth;

            if (d->kind == FOAM) {
                tail.x -= wide * 0.7f;
                wide *= 0.8f;
                c = (SDL_FColor){ 0.8f, 0.9f, 0.95f,
                                  0.45f * SDL_max(1 - d->age / 3.5f, 0.0f) };
            } else {
                tail = project(view, d->x - 0.065f * d->vx,
                               flip * (d->y - 0.065f * d->vy),
                               d->z - 0.065f * d->vz, NULL);
                /* Clear and green-blue where it slides, white once broken. */
                const float speed = SDL_sqrtf(d->vx * d->vx + d->vy * d->vy +
                                              d->vz * d->vz);
                const float white = smooth(1.5f, 5.0f, speed);
                c = mix((SDL_FColor){ 0.18f, 0.45f, 0.55f, 0.4f },
                        (SDL_FColor){ 0.88f, 0.94f, 0.98f, 0.42f }, white);
                if (i % 9 == 0) {              /* glints */
                    wide *= 0.45f;
                    c = (SDL_FColor){ 1, 1, 1, 0.8f };
                }
                if (pass == 0)
                    c.a *= 0.35f;
            }
            smear(&verts[n], tail, head, wide, lit_by(&l, c));
            n += 4;
        }
        SDL_RenderGeometry(ren, soft, verts, n, indices, n / 4 * 6);
    }

    int n = 0;
    const SDL_FColor vapour = mix((SDL_FColor){ 0.8f, 0.86f, 0.92f, 1 }, l.low, 0.3f);
    for (int i = 0; i < MIST; i++) {
        const struct puff *const p = &f->mist[i];
        if (p->age >= p->life)
            continue;
        float depth;
        const SDL_FPoint at = project(view, p->x, p->y, p->z, &depth);
        const float t = p->age / p->life;
        const float r = view->zoom * (250 + 500 * t) / depth;
        const SDL_FColor c = { vapour.r, vapour.g, vapour.b,
                               (0.07f + 0.06f * l.day) * SDL_sinf(SDL_PI_F * t) };
        for (int k = 0; k < 4; k++) {
            const float u = k == 1 || k == 2, v = k >= 2;
            verts[n++] = (SDL_Vertex){
                .position = { at.x + r * (2 * u - 1), at.y + r * (2 * v - 1) },
                .color = c, .tex_coord = { u, v } };
        }
    }
    SDL_RenderGeometry(ren, soft, verts, n, indices, n / 4 * 6);

    SDL_SetRenderDrawColor(ren, 235, 240, 250, 255);
    SDL_SetRenderScale(ren, 2, 2);
    SDL_RenderDebugTextFormat(ren, 8, 8, "%02d:00  %s", (int)f->hour,
                              f->thawing ? "thawing" : f->ice >= 1 ? "frozen" :
                              f->ice > 0 ? "freezing" : "flowing");
    SDL_SetRenderScale(ren, 1, 1);
}

/* A round, soft-edged blot, for the mist. */
static SDL_Texture *soft_blot(SDL_Renderer *const ren)
{
    static Uint8 pixels[64 * 64 * 4];
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            const float r = SDL_sqrtf((x - 31.5f) * (x - 31.5f) +
                                      (y - 31.5f) * (y - 31.5f)) / 32;
            Uint8 *const at = &pixels[4 * (64 * y + x)];
            at[0] = at[1] = at[2] = 255;
            at[3] = (Uint8)(255 * (1 - smooth(0, 1, r)));
        }
    SDL_Texture *const t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32,
                                             SDL_TEXTUREACCESS_STATIC, 64, 64);
    if (t) {
        SDL_UpdateTexture(t, NULL, pixels, 64 * 4);
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    }
    return t;
}

static void start(struct fall *const f)
{
    f->flow = 1;
    f->random = 1;
    f->hour = 14;                                  /* an afternoon */

    /* Along the lip and the ledge's edge; thickest where the falls run. */
    for (int i = 0; i < ICICLES; i++) {
        const bool lower = i >= ICICLES * 3 / 5;
        const float x = 2.3f * chance(f) - 1.15f;
        const float lip = 0.12f * SDL_sinf(2.3f * x);
        const float z = lower ? 1.17f - lip : 0.14f + lip;
        const float big = chance(f) < 0.18f ? 1 : 0;
        f->icicles[i] = (struct icicle){
            x, lower ? 1.56f : 2.98f, z + 0.05f * chance(f),
            (lower ? 1.5f : 1.42f) * (big ? 1 : 0.12f + 0.5f * chance(f) * chance(f)),
            big ? 0.07f + 0.05f * chance(f) : 0.018f + 0.025f * chance(f),
            big ? 0.3f * chance(f) : 0.45f * chance(f) };
    }
    for (int i = 0; i < MIST; i++)
        f->mist[i].life = 0;
    for (int n = 0; n < 10 * 60; n++)        /* so it is already running */
        step(f, 1.0f / 60);
}

int waterfall_run(void)
{
    static struct fall fall;
    struct view view = { 0.25f, 0.25f, 1.0f };
    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;
    SDL_Texture *soft = NULL;

    if (!SDL_Init(SDL_INIT_VIDEO) ||
        !SDL_CreateWindowAndRenderer("waterfall", WIDTH, HEIGHT,
                                     SDL_WINDOW_RESIZABLE, &win, &ren) ||
        !SDL_SetRenderLogicalPresentation(ren, WIDTH, HEIGHT,
                                          SDL_LOGICAL_PRESENTATION_LETTERBOX) ||
        !(soft = soft_blot(ren))) {
        SDL_Log("SDL: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(ren, 1);
    start(&fall);

    float speed = 1;
    Uint64 last = SDL_GetTicksNS();
    bool running = true, paused = false;

    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            switch (e.type) {
            case SDL_EVENT_QUIT:
                running = false;
                break;
            case SDL_EVENT_KEY_DOWN:
                switch (e.key.key) {
                case SDLK_ESCAPE: running = false;  break;
                case SDLK_SPACE:  paused = !paused; break;
                case SDLK_Q: fall.flow = SDL_min(fall.flow + 0.2f, 1.6f); break;
                case SDLK_A: fall.flow = SDL_max(fall.flow - 0.2f, 0.0f); break;
                case SDLK_LEFT:
                    fall.hour = SDL_fmodf(fall.hour + 23, 24);
                    break;
                case SDLK_RIGHT:
                    fall.hour = SDL_fmodf(fall.hour + 1, 24);
                    break;
                case SDLK_UP:     speed = SDL_min(speed * 1.25f, 3.0f);  break;
                case SDLK_DOWN:   speed = SDL_max(speed / 1.25f, 0.25f); break;
                }
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                view.zoom = SDL_clamp(view.zoom + 0.08f * e.wheel.y, 0.6f, 2.2f);
                break;
            case SDL_EVENT_MOUSE_MOTION:
                if (e.motion.state & SDL_BUTTON_LMASK) {
                    view.yaw = SDL_clamp(view.yaw + 0.004f * e.motion.xrel,
                                         -0.8f, 0.8f);
                    view.pitch = SDL_clamp(view.pitch + 0.004f * e.motion.yrel,
                                           0.05f, 0.9f);
                }
                break;
            }
        }

        const Uint64 now = SDL_GetTicksNS();
        const float dt = paused ? 0 : speed * SDL_min((now - last) / 1e9f, 0.033f);
        last = now;
        step(&fall, dt);

        draw(ren, soft, &view, &fall);
        SDL_RenderPresent(ren);
    }

    SDL_DestroyTexture(soft);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}

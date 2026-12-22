/* Water poured into a funnel that then turns inside out and throws it, after
 * saha_crown_stack_inv_anim.gif.
 *
 * The funnel is a stack of rings. Each keeps its size while its height swings
 * through zero, so the funnel flattens and comes out the other way up. It holds
 * still while a spout pours into it, snaps inside out, waits, and goes back.
 *
 * The water is particles that keep their spacing (double density relaxation,
 * Clavet and others, 2005), so it pools, sloshes and splashes. It falls under
 * gravity and cannot cross the wall. The narrow end is closed, so that the
 * funnel can fill.
 *
 * Drag to orbit, wheel to zoom, up/down speed, space pause, Esc quits. */

#include <SDL3/SDL.h>

#include "sims.h"

enum { WIDTH = 1200, HEIGHT = 900, DROPS = 5500, NEAR = 48, RINGS = 24,
       AROUND = 96, ACROSS = 60 };

static const float hole = 0.27f;         /* radius at the narrow end */
static const float rim = 1.0f;
static const float rise = 0.47f;         /* half the funnel's height */
static const float gravity = 5.0f;
static const float reach = 0.1f;         /* how far drops feel each other */
static const float rest = 2.6f;          /* the crowding they settle at */
static const float stiff = 0.05f, close_up = 0.09f;   /* per step, in reaches */
static const float skin = 0.02f;         /* a drop's distance from the wall */
static const float tick = 1.0f / 200.0f;

/* Seconds spent upright, snapping over, upside down, and coming back. */
static const float filling = 3.2f, snap = 0.36f, waiting = 1.9f, back = 1.3f;
static const float pour = 1600;          /* drops a second */

struct drop { bool live; float x, y, z, vx, vy, vz; };
struct view { float yaw, pitch, zoom; };
struct pool {
    struct drop drops[DROPS];
    float time, owed;
    int next;
    Uint64 random;
    /* Neighbours are found through a grid of cells one reach wide. */
    int head[ACROSS * ACROSS * ACROSS], link[DROPS], cell[DROPS];
    float was[DROPS][3];
};

/* 1 upright, -1 inside out. */
static float stance(const float time)
{
    float t = SDL_fmodf(time, filling + snap + waiting + back);
    if (t < filling)
        return 1;
    t -= filling;
    if (t < snap)
        return SDL_cosf(SDL_PI_F * t / snap);
    t -= snap;
    if (t < waiting)
        return -1;
    return -SDL_cosf(SDL_PI_F * (t - waiting) / back);
}

/* The wall's height at a distance r from the axis. */
static float wall(const float r, const float c)
{
    return rise * c * (2 * (r - hole) / (rim - hole) - 1);
}

/* A spout over one side, aimed round the funnel so the water swirls. */
static void emit(struct pool *const p)
{
    struct drop *const d = &p->drops[p->next];
    p->next = (p->next + 1) % DROPS;
    const float a = 2 * SDL_PI_F * SDL_randf_r(&p->random);
    const float wide = 0.17f * SDL_sqrtf(SDL_randf_r(&p->random));

    *d = (struct drop){ true,
                        -0.5f + wide * SDL_cosf(a),
                        1.3f + 0.02f * SDL_randf_r(&p->random),
                        wide * SDL_sinf(a),
                        0, -1.6f, 0.7f };
}

/* Which cell of the grid; drops outside it are lost. */
static int cell_of(const float x, const float y, const float z)
{
    const int i = (int)SDL_floorf(x / reach) + ACROSS / 2;
    const int j = (int)SDL_floorf(y / reach) + ACROSS / 3;
    const int k = (int)SDL_floorf(z / reach) + ACROSS / 2;
    if (i < 1 || j < 1 || k < 1 || i > ACROSS - 2 || j > ACROSS - 2 ||
        k > ACROSS - 2)
        return -1;
    return i + ACROSS * (j + ACROSS * k);
}

/* Push crowded drops apart, and draw lone ones gently together. */
static void relax(struct pool *const p)
{
    for (int i = 0; i < DROPS; i++) {
        struct drop *const d = &p->drops[i];
        if (!d->live)
            continue;

        int other[NEAR];
        float q[NEAR], n = 0, n_near = 0;
        int found = 0;
        for (int dz = -1; dz <= 1; dz++)
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    const int c = p->cell[i] + dx + ACROSS * (dy + ACROSS * dz);
                    for (int j = p->head[c]; j >= 0 && found < NEAR; j = p->link[j]) {
                        const struct drop *const e = &p->drops[j];
                        const float ax = e->x - d->x, ay = e->y - d->y;
                        const float az = e->z - d->z;
                        const float sq = ax * ax + ay * ay + az * az;
                        if (j == i || sq >= reach * reach || sq < 1e-12f)
                            continue;
                        const float closeness = 1 - SDL_sqrtf(sq) / reach;
                        other[found] = j;
                        q[found++] = closeness;
                        n += closeness * closeness;
                        n_near += closeness * closeness * closeness;
                    }
                }

        const float push = stiff * SDL_max(n - rest, -0.6f);
        const float push_near = close_up * n_near;
        for (int k = 0; k < found; k++) {
            struct drop *const e = &p->drops[other[k]];
            const float ax = e->x - d->x, ay = e->y - d->y, az = e->z - d->z;
            const float len = (1 - q[k]) * reach;
            /* Capped, so drops that land on each other do not explode. */
            const float by = SDL_clamp(0.5f * reach * q[k] *
                                       (push + push_near * q[k]),
                                       -0.004f, 0.006f) / len;
            e->x += ax * by; e->y += ay * by; e->z += az * by;
            d->x -= ax * by; d->y -= ay * by; d->z -= az * by;
        }
    }
}

static void step(struct pool *const p)
{
    const float before = stance(p->time);
    p->time += tick;
    const float c = stance(p->time);

    if (c == 1)
        for (p->owed += pour * tick; p->owed >= 1; p->owed--)
            emit(p);

    SDL_memset(p->head, -1, sizeof p->head);
    for (int i = 0; i < DROPS; i++) {
        struct drop *const d = &p->drops[i];
        if (!d->live)
            continue;
        p->was[i][0] = d->x;
        p->was[i][1] = d->y;
        p->was[i][2] = d->z;
        d->vy -= gravity * tick;
        d->x += d->vx * tick;
        d->y += d->vy * tick;
        d->z += d->vz * tick;

        p->cell[i] = cell_of(d->x, d->y, d->z);
        if (p->cell[i] < 0) {
            d->live = false;
            continue;
        }
        p->link[i] = p->head[p->cell[i]];
        p->head[p->cell[i]] = i;
    }

    relax(p);

    for (int i = 0; i < DROPS; i++) {
        struct drop *const d = &p->drops[i];
        if (!d->live)
            continue;
        const float r = SDL_sqrtf(d->x * d->x + d->z * d->z);
        if (r <= rim) {
            const float r0 = SDL_sqrtf(p->was[i][0] * p->was[i][0] +
                                       p->was[i][2] * p->was[i][2]);
            /* Which face it was on; the narrow end is a flat floor. */
            const float face =
                p->was[i][1] >= wall(SDL_max(r0, hole), before) ? 1 : -1;
            const float at = wall(SDL_max(r, hole), c) + face * skin;
            if (face * (d->y - at) < 0) {
                /* Out along the wall's normal. */
                const float slope = r < hole ? 0 : 2 * rise * c / (rim - hole);
                const float depth = (at - d->y) / (1 + slope * slope);
                const float out = r > 1e-4f ? slope / r : 0;
                d->x -= depth * out * d->x;
                d->z -= depth * out * d->z;
                d->y += depth;
            }
        }
        d->vx = (d->x - p->was[i][0]) / tick;
        d->vy = (d->y - p->was[i][1]) / tick;
        d->vz = (d->z - p->was[i][2]) / tick;
        /* A stray flung faster than anything the wall does is slowed. */
        const float fast = SDL_sqrtf(d->vx * d->vx + d->vy * d->vy +
                                     d->vz * d->vz);
        if (fast > 6) {
            d->vx *= 6 / fast; d->vy *= 6 / fast; d->vz *= 6 / fast;
        }
    }
}

static SDL_FPoint project(const struct view *const view, const float x,
                          const float y, const float z, float *const near)
{
    const float c = SDL_cosf(view->yaw), s = SDL_sinf(view->yaw);
    const float across = x * c - z * s, toward = x * s + z * c;
    const float up = y * SDL_cosf(view->pitch) - toward * SDL_sinf(view->pitch);
    const float close = toward * SDL_cosf(view->pitch) + y * SDL_sinf(view->pitch);
    const float k = view->zoom * 1500 / SDL_max(6 - close, 1.0f);

    if (near)
        *near = SDL_clamp(0.5f + close / 2.4f, 0.0f, 1.0f);
    return (SDL_FPoint){ WIDTH / 2 + k * across, HEIGHT * 0.68f - k * up };
}

static void stroke(SDL_Renderer *const ren, const SDL_FPoint a, const SDL_FPoint b,
                   const float wide, const SDL_FColor from, const SDL_FColor to)
{
    static const int corner[6] = { 0, 1, 2, 0, 2, 3 };
    const float dx = b.x - a.x, dy = b.y - a.y;
    const float len = SDL_max(SDL_sqrtf(dx * dx + dy * dy), 1e-3f);
    const float nx = -dy / len * wide / 2, ny = dx / len * wide / 2;
    const SDL_Vertex v[4] = {
        { .position = { a.x + nx, a.y + ny }, .color = from },
        { .position = { a.x - nx, a.y - ny }, .color = from },
        { .position = { b.x - nx, b.y - ny }, .color = to },
        { .position = { b.x + nx, b.y + ny }, .color = to } };

    SDL_RenderGeometry(ren, NULL, v, 4, corner, 6);
}

static void draw(SDL_Renderer *const ren, const struct view *const view,
                 const struct pool *const p)
{
    static const SDL_FColor colours[7] = {
        { 1, 0.95f, 0.2f, 1 }, { 0.15f, 0.25f, 1, 1 }, { 0.2f, 1, 0.3f, 1 },
        { 1, 0.25f, 1, 1 },    { 0.2f, 1, 1, 1 },      { 1, 0.2f, 0.2f, 1 },
        { 1, 1, 1, 1 } };
    const float c = stance(p->time);

    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_ADD);

    for (int k = 0; k <= RINGS + 1; k++) {
        const bool base = k > RINGS;            /* the picture's red circle */
        const float r = base ? 0.98f : hole + (rim - hole) * (RINGS - k) / RINGS;
        const float y = base ? -0.55f : wall(r, c);
        const SDL_FColor col = base ? colours[5] : colours[k % 7];

        float near;
        SDL_FPoint last = project(view, r, y, 0, NULL);
        for (int n = 1; n <= AROUND; n++) {
            const float a = 2 * SDL_PI_F * n / AROUND;
            const SDL_FPoint q = project(view, r * SDL_cosf(a), y,
                                         r * SDL_sinf(a), &near);
            const SDL_FColor lit = { col.r, col.g, col.b, 0.2f + 0.45f * near };
            if (!base || n % 2)
                stroke(ren, last, q, 1.6f, lit, lit);
            last = q;
        }
    }

    for (int i = 0; i < DROPS; i++) {
        const struct drop *const d = &p->drops[i];
        if (!d->live)
            continue;
        float near;
        const SDL_FPoint head = project(view, d->x, d->y, d->z, &near);
        SDL_FPoint tail = project(view, d->x - 0.03f * d->vx,
                                  d->y - 0.03f * d->vy,
                                  d->z - 0.03f * d->vz, NULL);
        if (SDL_fabsf(head.x - tail.x) + SDL_fabsf(head.y - tail.y) < 5)
            tail = (SDL_FPoint){ head.x - 5, head.y };
        const SDL_FColor colour = { 0.3f, 0.65f, 1, 0.25f + 0.4f * near };
        stroke(ren, tail, head, 5.0f, (SDL_FColor){ 0.05f, 0.3f, 1, 0.15f },
               colour);
    }
}

int cone_run(void)
{
    struct view view = { 0, 0.22f, 1.0f };
    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;

    if (!SDL_Init(SDL_INIT_VIDEO) ||
        !SDL_CreateWindowAndRenderer("funnel launch", WIDTH, HEIGHT,
                                     SDL_WINDOW_RESIZABLE, &win, &ren) ||
        !SDL_SetRenderLogicalPresentation(ren, WIDTH, HEIGHT,
                                          SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
        SDL_Log("SDL: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(ren, 1);
    static struct pool pool = { .random = 1 };
    float speed = 1, owed = 0;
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
                case SDLK_UP:     speed = SDL_min(speed * 1.25f, 4.0f);  break;
                case SDLK_DOWN:   speed = SDL_max(speed / 1.25f, 0.25f); break;
                }
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                view.zoom = SDL_clamp(view.zoom + 0.08f * e.wheel.y, 0.5f, 2.5f);
                break;
            case SDL_EVENT_MOUSE_MOTION:
                if (e.motion.state & SDL_BUTTON_LMASK) {
                    view.yaw += 0.005f * e.motion.xrel;
                    view.pitch = SDL_clamp(view.pitch + 0.005f * e.motion.yrel,
                                           -1.5f, 1.5f);
                }
                break;
            }
        }

        const Uint64 now = SDL_GetTicksNS();
        const float dt = paused ? 0 : speed * SDL_min((now - last) / 1e9f, 0.05f);
        last = now;
        /* Never more than a few steps a frame: run slow rather than stall. */
        for (owed = SDL_min(owed + dt, 8 * tick); owed >= tick; owed -= tick)
            step(&pool);

        draw(ren, &view, &pool);
        SDL_RenderPresent(ren);
    }

    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}

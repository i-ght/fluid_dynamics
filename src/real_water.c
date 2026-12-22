/* The heartbeat again, behaving like water.
 *
 * Every second something presses on a still pool and twists it. The press makes
 * ripples. The twist gives the water spin, which does not spring back: it adds
 * up, beat on beat, until friction drains it as fast as the beats feed it. The
 * spin dishes the surface as g dh/dr = v^2 / r. Once the dip passes a chosen
 * depth, a funnel of air opens down the middle.
 *
 * Simplified: the pool is the same all round, the ripples are a plain damped
 * wave, friction is far stronger than clean water's, and where the funnel opens
 * is a setting, not something worked out. Units are metres and seconds.
 *
 * Q/A press, W/S twist, [ and ] the funnel's threshold, space pause, R still
 * water, drag to orbit, wheel to zoom, Esc quits. */

#include <SDL3/SDL.h>

#include "sims.h"

enum { CELLS = 200, RINGS = 40, AROUND = 180, TRACERS = 1400, WIDTH = 1280, HEIGHT = 720 };

static const float radius = 0.5f;            /* of the pool */
static const float depth = 0.30f;            /* of water */
static const float gravity = 9.81f;
static const float eddy = 2.0e-4f;           /* stirred water's viscosity */
static const float spin_life = 14.0f;        /* seconds, against the bed */
static const float wave_speed = 1.1f;

struct pool {
    float v[CELLS];                  /* speed the way round */
    float ripple[CELLS], rise[CELLS];
    float dish[CELLS];               /* the surface the spin makes */
    float since;                     /* seconds into the beat */
    float funnel;                    /* 0 closed, 1 reaching the bottom */
    bool open;
    float press, twist, threshold;   /* settings; threshold is a depth */
};

struct tracer { float r, angle; };

struct view { float yaw, pitch, distance; };

static float squeeze(const float since, const float from, const float length)
{
    const float t = (since - from) / length;
    return t > 0 && t < 1 ? SDL_sinf(SDL_PI_F * t) : 0;
}

static float at_radius(const float *const field, const float r)
{
    const float x = SDL_clamp(r / radius * CELLS - 0.5f, 0.0f, CELLS - 1.001f);
    const int i = (int)x;
    return field[i] + (x - i) * (field[i + 1] - field[i]);
}

static void step_pool(struct pool *const p, const float dt)
{
    const float dr = radius / CELLS;

    p->since += dt;
    if (p->since >= 1.0f)
        p->since -= 1.0f;
    const float beat = squeeze(p->since, 0, 0.16f) +
                       0.55f * squeeze(p->since, 0.26f, 0.13f);

    float spin[CELLS], lift[CELLS];
    for (int i = 0; i < CELLS; i++) {
        const float r = (i + 0.5f) * dr;
        const int in = i ? i - 1 : 0;
        const bool rim = i == CELLS - 1;

        /* The wall holds the water still; the speed vanishes at the middle. */
        const float before = i ? p->v[in] : -p->v[0];
        const float after = rim ? -p->v[i] : p->v[i + 1];
        const float push = 2.8f * p->twist * beat * (r / 0.06f) *
                           SDL_expf(-r * r / (0.06f * 0.06f));
        spin[i] = eddy * ((after - 2 * p->v[i] + before) / (dr * dr) +
                          (after - before) / (2 * dr * r) - p->v[i] / (r * r)) -
                  p->v[i] / spin_life + push;

        const float h = p->ripple[i], out = rim ? h : p->ripple[i + 1];
        lift[i] = wave_speed * wave_speed *
                  ((out - 2 * h + p->ripple[in]) / (dr * dr) +
                   (out - p->ripple[in]) / (2 * dr * r)) -
                  1.6f * p->rise[i] -
                  /* Less its average, 0.01: no water is made or lost. */
                  9.0f * p->press * beat *
                  (SDL_expf(-r * r / (0.05f * 0.05f)) - 0.01f);
    }
    for (int i = 0; i < CELLS; i++) {
        p->v[i] += spin[i] * dt;
        p->rise[i] += lift[i] * dt;
        p->ripple[i] += p->rise[i] * dt;
    }

    /* The water's weight balances its turning: add up g dh = v^2 / r dr from
     * the wall inwards, then set the level so no water is made or lost. */
    float h = 0, sum = 0, area = 0;
    for (int i = CELLS - 1; i >= 0; i--) {
        const float r = (i + 0.5f) * dr;
        h -= p->v[i] * p->v[i] / (gravity * r) * dr;
        p->dish[i] = h;
        sum += h * r;
        area += r;
    }
    for (int i = 0; i < CELLS; i++)
        p->dish[i] -= sum / area;

    /* It opens past the threshold, and closes again only well below it. */
    const float dip = p->dish[CELLS - 1] - p->dish[0];
    if (dip > p->threshold)
        p->open = true;
    else if (dip < 0.7f * p->threshold)
        p->open = false;
    p->funnel = SDL_clamp(p->funnel + dt * (p->open ? 0.7f : -1.2f), 0.0f, 1.0f);
}

static SDL_FPoint project(const struct view *const view, const float x,
                          const float y, const float z)
{
    const float c = SDL_cosf(view->yaw), s = SDL_sinf(view->yaw);
    const float across = x * c - z * s, away = x * s + z * c;
    const float up = y * SDL_cosf(view->pitch) + away * SDL_sinf(view->pitch);
    const float far = view->distance + away * SDL_cosf(view->pitch) -
                      y * SDL_sinf(view->pitch);
    const float focal = 1.7f * HEIGHT;

    return (SDL_FPoint){ WIDTH / 2 + focal * across / far,
                         HEIGHT * 0.42f - focal * up / far };
}

static float surface(const struct pool *const p, const float r)
{
    return at_radius(p->dish, r) + at_radius(p->ripple, r);
}

static void ring(SDL_Renderer *const ren, const struct view *const view,
                 const float r, const float y)
{
    SDL_FPoint line[AROUND + 1];
    for (int n = 0; n <= AROUND; n++) {
        const float a = 2 * SDL_PI_F * n / AROUND;
        line[n] = project(view, r * SDL_cosf(a), y, r * SDL_sinf(a));
    }
    SDL_RenderLines(ren, line, AROUND + 1);
}

static void draw_pool(SDL_Renderer *const ren, const struct pool *const p,
                      const struct tracer *const tracers,
                      const struct view *const view)
{
    SDL_SetRenderDrawColor(ren, 6, 9, 16, 255);
    SDL_RenderClear(ren);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_ADD);

    SDL_SetRenderDrawColor(ren, 60, 90, 120, 90);          /* the pool */
    ring(ren, view, radius, -depth);
    for (int n = 0; n < 24; n++) {
        const float a = 2 * SDL_PI_F * n / 24;
        const float x = radius * SDL_cosf(a), z = radius * SDL_sinf(a);
        const SDL_FPoint top = project(view, x, surface(p, radius), z);
        const SDL_FPoint foot = project(view, x, -depth, z);
        SDL_RenderLine(ren, top.x, top.y, foot.x, foot.y);
    }

    SDL_SetRenderDrawColor(ren, 0, 200, 215, 80);
    for (int k = 1; k <= RINGS; k++) {
        const float r = radius * k / RINGS;
        ring(ren, view, r, surface(p, r));
    }

    /* Flecks riding on the water, each trailing where it has just been. */
    for (int k = 0; k < TRACERS; k++) {
        const float r = tracers[k].r, turn = at_radius(p->v, r) / r;
        const float tail = SDL_clamp(turn * 0.12f, -1.2f, 1.2f);
        const float y = surface(p, r);
        SDL_FPoint line[6];

        for (int n = 0; n < 6; n++) {
            const float a = tracers[k].angle - tail * n / 5;
            line[n] = project(view, r * SDL_cosf(a), y, r * SDL_sinf(a));
        }
        if (k % 14 == 0)
            SDL_SetRenderDrawColor(ren, 255, 60, 80, 255);
        else
            SDL_SetRenderDrawColor(ren, 190, 250, 255, 150);
        SDL_RenderLines(ren, line, 6);
        SDL_RenderPoint(ren, line[0].x, line[0].y);
    }

    /* The funnel of air, from the bottom of the dip downwards. */
    if (p->funnel > 0) {
        const float top = surface(p, 0.004f);
        const float reach = (top + depth) * p->funnel;
        SDL_SetRenderDrawColor(ren, 210, 245, 255, 150);
        for (int k = 0; k <= 26; k++) {
            const float u = k / 26.0f;
            const float wide = 0.006f + 0.014f * SDL_expf(-u * 6) * p->funnel;
            ring(ren, view, wide * (1 - 0.5f * u), top - reach * u);
        }
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);

    float fastest = 0;
    for (int i = 0; i < CELLS; i++)
        fastest = SDL_max(fastest, SDL_fabsf(p->v[i]));
    const float dip = p->dish[CELLS - 1] - p->dish[0];

    SDL_SetRenderDrawColor(ren, 190, 215, 225, 255);
    SDL_SetRenderScale(ren, 2, 2);
    SDL_RenderDebugTextFormat(ren, 8, 8, "spin %.2f m/s   dip %.1f cm   funnel at %.0f cm: %s",
                              fastest, dip * 100, p->threshold * 100,
                              p->open ? "OPEN" : "closed");
    SDL_RenderDebugTextFormat(ren, 8, HEIGHT / 2 - 16,
                              "Q/A press %.2f   W/S twist %.2f   [ ] threshold   R still",
                              p->press, p->twist);
    SDL_SetRenderScale(ren, 1, 1);
}

static void still(struct pool *const p)
{
    const float press = p->press, twist = p->twist, threshold = p->threshold;
    *p = (struct pool){ .press = press, .twist = twist, .threshold = threshold };
}

int real_water_run(void)
{
    static struct pool pool = { .press = 1, .twist = 1, .threshold = 0.04f };
    static struct tracer tracers[TRACERS];
    struct view view = { 0, 0.55f, 2.2f };
    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;

    if (!SDL_Init(SDL_INIT_VIDEO) ||
        !SDL_CreateWindowAndRenderer("real water", WIDTH, HEIGHT,
                                     SDL_WINDOW_RESIZABLE, &win, &ren) ||
        !SDL_SetRenderLogicalPresentation(ren, WIDTH, HEIGHT,
                                          SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
        SDL_Log("SDL: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(ren, 1);

    Uint64 random = 1;
    for (int k = 0; k < TRACERS; k++) {
        /* Evenly over the surface, a few more near the middle. */
        tracers[k].r = 0.012f + (radius - 0.015f) *
                       SDL_powf(SDL_randf_r(&random), 0.7f);
        tracers[k].angle = 2 * SDL_PI_F * SDL_randf_r(&random);
    }

    const float tick = 1.0f / 960.0f;   /* short, for the waves' sake */
    float owed = 0;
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
                case SDLK_R:      still(&pool);     break;
                case SDLK_Q: pool.press = SDL_min(pool.press + 0.25f, 3);  break;
                case SDLK_A: pool.press = SDL_max(pool.press - 0.25f, 0);  break;
                case SDLK_W: pool.twist = SDL_min(pool.twist + 0.25f, 2);  break;
                case SDLK_S: pool.twist = SDL_max(pool.twist - 0.25f, -2); break;
                case SDLK_RIGHTBRACKET:
                    pool.threshold = SDL_min(pool.threshold + 0.01f, 0.2f);
                    break;
                case SDLK_LEFTBRACKET:
                    pool.threshold = SDL_max(pool.threshold - 0.01f, 0.01f);
                    break;
                }
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                view.distance = SDL_clamp(view.distance - 0.15f * e.wheel.y,
                                          1.2f, 4.0f);
                break;
            case SDL_EVENT_MOUSE_MOTION:
                if (e.motion.state & SDL_BUTTON_LMASK) {
                    view.yaw += 0.005f * e.motion.xrel;
                    view.pitch = SDL_clamp(view.pitch + 0.005f * e.motion.yrel,
                                           0.0f, 1.5f);
                }
                break;
            }
        }

        const Uint64 now = SDL_GetTicksNS();
        const float dt = paused ? 0 : SDL_min((now - last) / 1e9f, 0.05f);
        last = now;
        for (owed += dt; owed >= tick; owed -= tick)
            step_pool(&pool, tick);
        for (int k = 0; k < TRACERS; k++) {
            struct tracer *const t = &tracers[k];
            t->angle = SDL_fmodf(t->angle + at_radius(pool.v, t->r) / t->r * dt,
                                 2 * SDL_PI_F);
        }

        draw_pool(ren, &pool, tracers, &view);
        SDL_RenderPresent(ren);
    }

    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}

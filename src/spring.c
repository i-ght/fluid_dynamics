/* A spring on a pinched torus, after lissajous_heart_anim.gif.
 *
 * Water jets up out of the middle, rains back on the torus, runs down the
 * outside and returns underneath to the pinch, where it is thrown up again.
 * On the surface the same amount passes every circle, so it goes as 1 / rho,
 * rho being the distance from the axis; in the air it only falls. The ribbon is
 * the picture's closed curve, twice round the axis and once through the
 * middle, sliding along with the water.
 *
 * Drag to orbit, wheel to zoom, up/down speed, space pause, Esc quits. */

#include <SDL3/SDL.h>

#include "sims.h"

enum { WIDTH = 1280, HEIGHT = 900, DROPS = 12000, ALONG = 360, ACROSS = 5 };

static const float tau = 2 * SDL_PI_F;
static const float gravity = 6.0f;       /* the torus's tube has radius 1 */
static const float creep = 0.8f;         /* sets the speed over the surface */

struct point { float x, y, z; };         /* y upwards */
struct drop {
    bool flying;
    float u, v;                          /* on the torus: round, and through */
    struct point at, speed;              /* in the air */
};
struct view { float yaw, pitch, zoom; };

/* u goes round the axis; v goes round the tube, pi being the pinch. */
static struct point torus(const float u, const float v)
{
    const float rho = 1 + SDL_cosf(v);
    return (struct point){ rho * SDL_cosf(u), SDL_sinf(v), rho * SDL_sinf(u) };
}

/* How fast v falls: up out of the pinch, over the top and round. */
static float pace(const float v)
{
    return creep / (1.12f + SDL_cosf(v));
}

static void launch(struct drop *const d, Uint64 *const random)
{
    const float height = 1.5f + 0.7f * SDL_randf_r(random);
    const float up = SDL_sqrtf(2 * gravity * height);
    /* Aimed to come down somewhere on the crown. */
    const float reach = 0.25f + 1.2f * SDL_randf_r(random);
    const float out = reach / (1.7f * up / gravity);
    const float u = tau * SDL_randf_r(random);

    d->flying = true;
    d->at = (struct point){ 0, 0, 0 };
    d->speed = (struct point){ out * SDL_cosf(u), up, out * SDL_sinf(u) };
}

static void step(struct drop *const drops, const float dt, Uint64 *const random)
{
    for (int i = 0; i < DROPS; i++) {
        struct drop *const d = &drops[i];
        if (!d->flying) {
            d->v -= dt * pace(d->v);
            /* Coming underneath, it reaches the pinch. */
            if (d->v <= -SDL_PI_F)
                launch(d, random);
            continue;
        }
        d->speed.y -= gravity * dt;
        d->at.x += d->speed.x * dt;
        d->at.y += d->speed.y * dt;
        d->at.z += d->speed.z * dt;

        const float rho = SDL_sqrtf(d->at.x * d->at.x + d->at.z * d->at.z);
        const float in = SDL_clamp(rho - 1, -1.0f, 1.0f);
        if (d->speed.y < 0 && d->at.y <= SDL_sqrtf(1 - in * in)) {
            d->flying = false;
            d->u = SDL_atan2f(d->at.z, d->at.x);
            d->v = SDL_acosf(in);
        }
    }
}

static SDL_FPoint project(const struct view *const view, const struct point p,
                          float *const near)
{
    const float c = SDL_cosf(view->yaw), s = SDL_sinf(view->yaw);
    const float across = p.x * c + p.z * s, toward = p.z * c - p.x * s;
    const float up = p.y * SDL_cosf(view->pitch) - toward * SDL_sinf(view->pitch);
    const float close = toward * SDL_cosf(view->pitch) + p.y * SDL_sinf(view->pitch);
    const float k = view->zoom * 2200 / (10 - close);

    if (near)
        *near = SDL_clamp(0.5f + close / 4, 0.0f, 1.0f);
    return (SDL_FPoint){ WIDTH / 2 + k * across,
                         HEIGHT * 0.58f - k * up };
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

static void mesh_line(SDL_Renderer *const ren, const struct view *const view,
                      const float u, const float v, const float du,
                      const float dv, const int pieces)
{
    SDL_FPoint last = project(view, torus(u, v), NULL);
    for (int n = 1; n <= pieces; n++) {
        float near;
        const SDL_FPoint p = project(view, torus(u + du * n / pieces,
                                                 v + dv * n / pieces), &near);
        SDL_SetRenderDrawColorFloat(ren, 0.25f, 0.45f, 0.75f, 0.08f + 0.2f * near);
        SDL_RenderLine(ren, last.x, last.y, p.x, p.y);
        last = p;
    }
}

/* Blue one time through, green the next, as the picture's ribbon is. */
static void ribbon(SDL_Renderer *const ren, const struct view *const view,
                   const float phase, const float time)
{
    const float mix = 0.5f + 0.5f * SDL_sinf(0.35f * time);

    for (int band = 0; band < ACROSS; band++) {
        const float off = 0.2f * (band - (ACROSS - 1) / 2.0f) / (ACROSS - 1);
        const bool rim = band == 0 || band == ACROSS - 1;
        SDL_FPoint last = project(view, torus(off, phase), NULL);

        for (int n = 1; n <= ALONG; n++) {
            const float t = tau * n / ALONG;
            float near;
            const SDL_FPoint p = project(view, torus(2 * t + off, t + phase), &near);
            /* Glints running along it. */
            const float glint = SDL_powf(0.5f + 0.5f *
                SDL_sinf(24 * t + 7 * time + 1.7f * band), 6);
            const float light = (0.3f + 0.7f * near) * (rim ? 0.9f : 0.55f);
            const SDL_FColor c = { 0.6f * glint * light,
                                   (0.25f + 0.55f * mix + 0.3f * glint) * light,
                                   (1 - 0.55f * mix) * light, 1 };
            stroke(ren, last, p, rim ? 2.5f : 6.0f, c, c);
            last = p;
        }
    }
}

static void draw(SDL_Renderer *const ren, const struct view *const view,
                 const struct drop *const drops, const float phase,
                 const float time)
{
    SDL_SetRenderDrawColor(ren, 3, 6, 14, 255);
    SDL_RenderClear(ren);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_ADD);

    for (int k = 0; k < 36; k++)
        mesh_line(ren, view, tau * k / 36, 0, 0, tau, 48);
    for (int k = 0; k < 24; k++)
        mesh_line(ren, view, 0, tau * k / 24, tau, 0, 72);

    ribbon(ren, view, phase, time);

    for (int i = 0; i < DROPS; i++) {
        const struct drop *const d = &drops[i];
        const struct point p = d->flying ? d->at : torus(d->u, d->v);
        const struct point was = d->flying
            ? (struct point){ p.x - 0.035f * d->speed.x, p.y - 0.035f * d->speed.y,
                              p.z - 0.035f * d->speed.z }
            : torus(d->u, d->v + 0.07f * pace(d->v));
        float near;
        const SDL_FPoint head = project(view, p, &near);
        const float bright = (0.25f + 0.6f * near) * (d->flying ? 1 : 0.7f);
        stroke(ren, project(view, was, NULL), head, d->flying ? 2.6f : 2.0f,
               (SDL_FColor){ 0.1f, 0.4f, 1, 0 },
               (SDL_FColor){ 0.55f, 0.82f, 1, bright });
    }
}

int spring_run(void)
{
    static struct drop drops[DROPS];
    struct view view = { 0, 0.42f, 0.9f };
    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;

    if (!SDL_Init(SDL_INIT_VIDEO) ||
        !SDL_CreateWindowAndRenderer("spring", WIDTH, HEIGHT,
                                     SDL_WINDOW_RESIZABLE, &win, &ren) ||
        !SDL_SetRenderLogicalPresentation(ren, WIDTH, HEIGHT,
                                          SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
        SDL_Log("SDL: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(ren, 1);

    Uint64 random = 1;
    for (int i = 0; i < DROPS; i++)
        drops[i] = (struct drop){ .u = tau * SDL_randf_r(&random),
                                  .v = SDL_PI_F * (2 * SDL_randf_r(&random) - 1) };
    for (int n = 0; n < 30 * 60; n++)        /* let the spring get going */
        step(drops, 1.0f / 60, &random);

    float time = 0, speed = 1;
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
        time += dt;
        step(drops, dt, &random);

        draw(ren, &view, drops, -0.7f * time, time);
        SDL_RenderPresent(ren);
    }

    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}

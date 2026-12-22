/* Water running through the Hopf fibration.
 *
 * The Hopf fibration fills space with circles, every one linked once with every
 * other. There is a flow that follows them and neither makes nor loses water:
 *
 *     v = -(2(xz - y), 2(yz + x), 1 - x^2 - y^2 + z^2) / (1 + r^2)^3
 *
 * with z upwards. The water pours down the middle, fast, and climbs back round
 * the outside, slowly. Here each drop is carried along its own circle at
 * exactly that speed. Gravity, drag and splashing play no part.
 *
 * A circle is named by eta (which torus) and phi (where on it); psi says how
 * far along it a point is. The ribbons are pieces of three nested tori.
 *
 * Drag to orbit, wheel to zoom, up/down speed, space pause, G glass on or off,
 * Esc quits. */

#include <SDL3/SDL.h>

#include "sims.h"

enum { WIDTH = 1280, HEIGHT = 900, TORI = 3, ROUND = 96, ALONG = 72,
       DROPS = 10500, CORE = 2500,
       QUADS = TORI * ROUND * ALONG + DROPS, BUCKETS = 4096 };

static const float tau = 2 * SDL_PI_F;
static const float etas[TORI] = { 0.36f, 0.64f, 0.92f };
static const float arc_from[TORI] = { 0.0f, 2.3f, 4.1f };   /* of phi */
static const float arc_span[TORI] = { 3.3f, 3.3f, 3.3f };
static const float core_eta = 1.40f;          /* the fall down the middle */
static const float flow_rate = 1.6f;
/* The fall runs on to where d = sin(eta) sin(psi) is one, far above and below.
 * Past this the drop is out of the picture, and starts again at the other end. */
static const float core_top = 0.82f;

struct point { float x, y, z; };              /* y upwards */
struct drop { float eta, phi, psi; };
struct view { float yaw, pitch, distance; };
struct seen { SDL_FPoint at; float depth; };
struct quad { SDL_Vertex v[4]; int next; };

static struct quad quads[QUADS];
static int heads[BUCKETS], used;

/* The point of the three-sphere, projected from its pole into space. */
static struct point fibre(const float eta, const float phi, const float psi)
{
    const float c = SDL_cosf(eta), s = SDL_sinf(eta);
    const float k = 1 / (1 - s * SDL_sinf(psi));
    return (struct point){ k * c * SDL_cosf(psi + phi), k * s * SDL_cosf(psi),
                           k * c * SDL_sinf(psi + phi) };
}

/* The flow above, as a rate of change of psi: 1 + r^2 is 2 / (1 - d). */
static float pace(const float eta, const float psi)
{
    const float near = 1 - SDL_sinf(eta) * SDL_sinf(psi);
    return -flow_rate * near * near * near;
}

/* Where the flow is slow the water is found more often, in just this ratio,
 * so starting it so keeps it evenly spread for good. */
static float start_psi(const float eta, const float top, Uint64 *const random)
{
    const float most = SDL_min(SDL_sinf(eta), top);
    for (;;) {
        const float psi = tau * SDL_randf_r(random);
        const float d = SDL_sinf(eta) * SDL_sinf(psi);
        const float ratio = (1 - most) / (1 - d);
        if (d <= most && SDL_randf_r(random) < ratio * ratio * ratio)
            return psi;
    }
}

static void fill(struct drop *const drops, Uint64 *const random)
{
    for (int i = 0; i < DROPS; i++) {
        struct drop *const d = &drops[i];
        if (i < CORE) {
            d->eta = core_eta + 0.08f * (SDL_randf_r(random) - 0.5f);
            d->phi = tau * SDL_randf_r(random);
            d->psi = start_psi(d->eta, core_top, random);
        } else {
            const int t = i % TORI;
            d->eta = etas[t] + 0.02f * (SDL_randf_r(random) - 0.5f);
            d->phi = arc_from[t] + arc_span[t] * SDL_randf_r(random);
            d->psi = start_psi(d->eta, 1, random);
        }
    }
}

static void carry(struct drop *const drops, const float dt)
{
    for (int i = 0; i < DROPS; i++) {
        /* Midpoint steps: the pace changes quickly near the middle. */
        struct drop *const d = &drops[i];
        const float half = d->psi + 0.5f * dt * pace(d->eta, d->psi);
        d->psi = SDL_fmodf(d->psi + dt * pace(d->eta, half), tau);
        if (d->psi < 0)
            d->psi += tau;
        if (i < CORE && SDL_sinf(d->eta) * SDL_sinf(d->psi) > core_top)
            d->psi = SDL_fmodf(3 * SDL_PI_F - d->psi, tau);   /* mirrored */
    }
}

static struct seen project(const struct view *const view, const struct point p)
{
    const float c = SDL_cosf(view->yaw), s = SDL_sinf(view->yaw);
    const float across = p.x * c - p.z * s, away = p.x * s + p.z * c;
    const float up = p.y * SDL_cosf(view->pitch) + away * SDL_sinf(view->pitch);
    const float far = view->distance + away * SDL_cosf(view->pitch) -
                      p.y * SDL_sinf(view->pitch);
    const float focal = 1.55f * HEIGHT / SDL_max(far, 0.3f);

    return (struct seen){ { WIDTH / 2 + focal * across,
                            HEIGHT / 2 - focal * up }, far };
}

static SDL_FColor hue(const float turn, const float light, const float alpha)
{
    const float a = tau * turn;
    return (SDL_FColor){ light * (0.55f + 0.45f * SDL_cosf(a)),
                         light * (0.55f + 0.45f * SDL_cosf(a - tau / 3)),
                         light * (0.55f + 0.45f * SDL_cosf(a + tau / 3)),
                         alpha };
}

static void keep(const struct quad *const q, const float depth)
{
    const int b = (int)SDL_clamp(depth * (BUCKETS / 24.0f), 0.0f, BUCKETS - 1.0f);
    quads[used] = *q;
    quads[used].next = heads[b];
    heads[b] = used++;
}

/* Glass ribbons, coloured by phi, the colours turning as in the picture. */
static void add_glass(const struct view *const view, const float time)
{
    for (int t = 0; t < TORI; t++) {
        static struct seen grid[ROUND + 1][ALONG + 1];
        static float shade[ROUND + 1][ALONG + 1];

        for (int i = 0; i <= ROUND; i++) {
            const float phi = arc_from[t] + arc_span[t] * i / ROUND;
            for (int j = 0; j <= ALONG; j++) {
                const float psi = tau * j / ALONG;
                const struct point p = fibre(etas[t], phi, psi);
                const struct point a = fibre(etas[t], phi + 0.01f, psi);
                const struct point b = fibre(etas[t], phi, psi + 0.01f);
                const struct point u = { a.x - p.x, a.y - p.y, a.z - p.z };
                const struct point w = { b.x - p.x, b.y - p.y, b.z - p.z };
                struct point n = { u.y * w.z - u.z * w.y, u.z * w.x - u.x * w.z,
                                   u.x * w.y - u.y * w.x };
                const float len = SDL_sqrtf(n.x * n.x + n.y * n.y + n.z * n.z);
                const float lit = SDL_fabsf(0.4f * n.x + 0.8f * n.y - 0.45f * n.z) /
                                  SDL_max(len, 1e-9f);
                grid[i][j] = project(view, p);
                shade[i][j] = 0.45f + 0.55f * lit;
            }
        }
        for (int i = 0; i < ROUND; i++) {
            /* A bright rim along each cut edge. */
            const float alpha = i == 0 || i == ROUND - 1 ? 0.95f : 0.45f;
            const float turn = (float)i / ROUND * arc_span[t] / tau +
                               arc_from[t] / tau + 0.11f * time;
            for (int j = 0; j < ALONG; j++) {
                struct quad q;
                float depth = 0;
                for (int k = 0; k < 4; k++) {
                    const int di = k == 1 || k == 2, dj = k >= 2;
                    const struct seen *const s = &grid[i + di][j + dj];
                    q.v[k] = (SDL_Vertex){
                        .position = s->at,
                        .color = hue(turn, shade[i + di][j + dj], alpha) };
                    depth += 0.25f * s->depth;
                }
                keep(&q, depth);
            }
        }
    }
}

/* Each drop is a streak over where it has just been: long where it is fast. */
static void add_water(const struct view *const view,
                      const struct drop *const drops, const float time)
{
    for (int i = 0; i < DROPS; i++) {
        const struct drop *const d = &drops[i];
        const float tail = SDL_clamp(-pace(d->eta, d->psi) * 0.16f, 0.025f, 0.45f);
        const struct point p = fibre(d->eta, d->phi, d->psi);
        if (p.x * p.x + p.y * p.y + p.z * p.z > 30)
            continue;
        const struct seen head = project(view, p);
        const struct seen last = project(view, fibre(d->eta, d->phi, d->psi + tail));
        const float dx = head.at.x - last.at.x, dy = head.at.y - last.at.y;
        const float len = SDL_max(SDL_sqrtf(dx * dx + dy * dy), 1e-3f);
        const float wide = SDL_min(16.0f / head.depth, 4.0f);
        const float nx = -dy / len * wide, ny = dx / len * wide;
        const SDL_FColor tint = hue(d->phi / tau + 0.11f * time, 1, 1);
        const SDL_FColor bright = { 0.6f + 0.4f * tint.r, 0.7f + 0.3f * tint.g,
                                    0.8f + 0.2f * tint.b, 0.95f };
        const SDL_FColor faint = { bright.r, bright.g, bright.b, 0 };
        const struct quad q = { .v = {
            { .position = { head.at.x + nx, head.at.y + ny }, .color = bright },
            { .position = { head.at.x - nx, head.at.y - ny }, .color = bright },
            { .position = { last.at.x, last.at.y }, .color = faint },
            { .position = { last.at.x, last.at.y }, .color = faint } } };
        keep(&q, head.depth - 0.03f);
    }
}

static void draw(SDL_Renderer *const ren, const struct view *const view,
                 const struct drop *const drops, const float time,
                 const bool glass)
{
    static SDL_Vertex verts[QUADS * 4];
    static int indices[QUADS * 6];

    used = 0;
    SDL_memset(heads, -1, sizeof heads);
    if (glass)
        add_glass(view, time);
    add_water(view, drops, time);

    /* Far to near, so that glass lies over what is behind it. */
    int n = 0;
    for (int b = BUCKETS - 1; b >= 0; b--)
        for (int i = heads[b]; i >= 0; i = quads[i].next, n++) {
            static const int corner[6] = { 0, 1, 2, 0, 2, 3 };
            SDL_memcpy(&verts[4 * n], quads[i].v, sizeof quads[i].v);
            for (int k = 0; k < 6; k++)
                indices[6 * n + k] = 4 * n + corner[k];
        }

    SDL_SetRenderDrawColor(ren, 5, 7, 13, 255);
    SDL_RenderClear(ren);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_RenderGeometry(ren, NULL, verts, 4 * n, indices, 6 * n);
}

int hopf_run(void)
{
    static struct drop drops[DROPS];
    struct view view = { 0.6f, 0.5f, 9.0f };
    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;

    if (!SDL_Init(SDL_INIT_VIDEO) ||
        !SDL_CreateWindowAndRenderer("hopf water", WIDTH, HEIGHT,
                                     SDL_WINDOW_RESIZABLE, &win, &ren) ||
        !SDL_SetRenderLogicalPresentation(ren, WIDTH, HEIGHT,
                                          SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
        SDL_Log("SDL: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(ren, 1);

    Uint64 random = 1;
    fill(drops, &random);

    float time = 0, speed = 1;
    Uint64 last = SDL_GetTicksNS();
    bool running = true, paused = false, glass = true;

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
                case SDLK_G:      glass = !glass;   break;
                case SDLK_UP:     speed = SDL_min(speed * 1.25f, 4.0f);  break;
                case SDLK_DOWN:   speed = SDL_max(speed / 1.25f, 0.25f); break;
                }
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                view.distance = SDL_clamp(view.distance - 0.5f * e.wheel.y,
                                          4.0f, 16.0f);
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
        carry(drops, dt);

        draw(ren, &view, drops, time, glass);
        SDL_RenderPresent(ren);
    }

    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}

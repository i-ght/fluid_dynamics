/* Water running round a Klein bottle.
 *
 * The bottle is a circle swept along a loop: down the fat body, turning in on
 * itself at the base, up the neck, out through the wall, and over the handle
 * into the body again. It comes back mirrored, which is why the bottle has
 * only one side.
 *
 * The same amount of water passes every circle each second, so it goes as
 * 1 / radius^2: slow in the body, rushing up the neck. The rings ride with the
 * water. Gravity, drag, and the neck getting in the body's way are ignored.
 *
 * Drag to orbit, wheel to zoom, up/down speed, space pause, Esc quits. */

#include <SDL3/SDL.h>

#include "sims.h"

enum { WIDTH = 900, HEIGHT = 1000, KEYS = 20, STEPS = 2000, DROPS = 7000,
       RINGS = 8, AROUND = 48, LINES = 8 };

static const float flux = 4.0e5f;          /* speed times radius squared */

/* Traced from klein_rings_green_anim.gif, in its pixels: the circle's middle,
 * its radius, and the way it leans, in degrees. */
static const struct key { float x, y, r, lean; } keys[KEYS] = {
    { 247, 192,  78, -10 }, { 237, 270,  92,  -3 }, { 235, 348, 112,   0 },
    { 228, 415, 121,   0 }, { 222, 462, 123,   0 }, { 222, 492, 100,   0 },
    { 222, 478,  72,   0 }, { 222, 436,  60,   0 }, { 218, 395,  38,  -5 },
    { 212, 355,  27, -18 }, { 202, 318,  25, -37 }, { 170, 285,  26, -42 },
    { 134, 250,  28, -33 }, {  96, 202,  32, -28 }, {  78, 157,  35,   0 },
    {  81, 114,  39,  25 }, { 108,  73,  41,  60 }, { 146,  55,  44,  95 },
    { 181,  72,  49, 122 }, { 220, 125,  62, 152 },
};

struct point { float x, y, z; };                 /* y upwards */
struct step { float x, y, r, lean, length; };    /* lean in radians */
struct drop { float s, angle, out; };
struct view { float yaw, pitch, zoom; };

static struct step loop[STEPS];

/* Past either end of the loop the circle is the same one, turned over. */
static struct key key_at(const int i)
{
    const int turns = (i + KEYS) / KEYS - 1;
    struct key k = keys[i - turns * KEYS];
    k.lean += 180.0f * turns;
    return k;
}

static float spline(const float a, const float b, const float c, const float d,
                    const float t)
{
    return b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - d +
                                        t * (3 * (b - c) + d - a)));
}

static void trace(void)
{
    for (int n = 0; n < STEPS; n++) {
        const float u = (float)n * KEYS / STEPS;
        const int i = (int)u;
        const float t = u - i;
        const struct key a = key_at(i - 1), b = key_at(i), c = key_at(i + 1),
                         d = key_at(i + 2);
        loop[n] = (struct step){
            .x = spline(a.x, b.x, c.x, d.x, t),
            .y = spline(a.y, b.y, c.y, d.y, t),
            .r = spline(a.r, b.r, c.r, d.r, t),
            .lean = SDL_PI_F / 180 * spline(a.lean, b.lean, c.lean, d.lean, t) };
    }
    for (int n = 0; n < STEPS; n++) {
        const struct step *const a = &loop[n], *const b = &loop[(n + 1) % STEPS];
        loop[n].length = SDL_max(SDL_sqrtf((b->x - a->x) * (b->x - a->x) +
                                           (b->y - a->y) * (b->y - a->y) +
                                           (b->r - a->r) * (b->r - a->r)), 0.02f);
    }
}

/* Where on the surface (out = 1), or inside it, s steps round the loop. */
static struct point place(const float s, const float angle, const float out)
{
    const int n = (int)s % STEPS, m = (n + 1) % STEPS;
    const float t = s - (int)s;
    /* Across the join the next circle is this one mirrored. */
    const float turned = m ? 0 : SDL_PI_F;
    const float lean = loop[n].lean + t * (loop[m].lean + turned - loop[n].lean);
    const float r = out * (loop[n].r + t * (loop[m].r - loop[n].r));
    const float x = loop[n].x + t * (loop[m].x - loop[n].x);
    const float y = loop[n].y + t * (loop[m].y - loop[n].y);
    const float side = r * SDL_cosf(angle);

    return (struct point){ x + side * SDL_cosf(lean) - 215,
                           283 - (y + side * SDL_sinf(lean)),
                           r * SDL_sinf(angle) };
}

/* Carries a place along the loop; crossing the join mirrors the angle. */
static void carry(float *const s, float *const angle, const float dt)
{
    float left = dt;

    while (left > 0) {
        const float h = SDL_min(left, 0.004f);
        const struct step *const here = &loop[(int)*s % STEPS];
        *s += h * flux / (here->r * here->r) / here->length;
        if (*s >= STEPS) {
            *s -= STEPS;
            *angle = SDL_PI_F - *angle;
        }
        left -= h;
    }
}

/* Water fills the bottle evenly: more of it where the circle is wide. */
static void fill(struct drop *const drops, float *const rings,
                 Uint64 *const random)
{
    float volume[STEPS], sum = 0;
    for (int n = 0; n < STEPS; n++)
        volume[n] = sum += loop[n].r * loop[n].r * loop[n].length;

    for (int i = 0; i < DROPS + RINGS; i++) {
        const float want = i < DROPS ? SDL_randf_r(random) * sum
                                     : (i - DROPS + 0.5f) * sum / RINGS;
        int n = 0;
        while (n < STEPS - 1 && volume[n] < want)
            n++;
        const float s = n + (i < DROPS ? SDL_randf_r(random) : 0);
        if (i < DROPS)
            drops[i] = (struct drop){ s, 2 * SDL_PI_F * SDL_randf_r(random),
                                      0.96f * SDL_sqrtf(SDL_randf_r(random)) };
        else
            rings[i - DROPS] = s;
    }
}

static SDL_FPoint project(const struct view *const view, const struct point p,
                          float *const near)
{
    const float c = SDL_cosf(view->yaw), s = SDL_sinf(view->yaw);
    const float across = p.x * c + p.z * s, toward = p.z * c - p.x * s;
    const float up = p.y * SDL_cosf(view->pitch) - toward * SDL_sinf(view->pitch);
    const float close = toward * SDL_cosf(view->pitch) + p.y * SDL_sinf(view->pitch);
    const float k = view->zoom * 1600 / (1100 - close);

    if (near)
        *near = SDL_clamp(0.5f + close / 260, 0.0f, 1.0f);
    return (SDL_FPoint){ WIDTH / 2 + k * across, HEIGHT / 2 - k * up };
}

/* A segment with thickness, brighter the nearer it is. */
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

static void ring(SDL_Renderer *const ren, const struct view *const view,
                 const float s, const float wide, const SDL_FColor colour)
{
    float near;
    SDL_FPoint last = project(view, place(s, 0, 1), NULL);
    for (int n = 1; n <= AROUND; n++) {
        const float a = 2 * SDL_PI_F * n / AROUND;
        const SDL_FPoint p = project(view, place(s, a, 1), &near);
        const SDL_FColor c = { colour.r, colour.g, colour.b,
                               colour.a * (0.2f + 0.8f * near) };
        /* Dashed round the back, as in the drawing. */
        if (near > 0.45f || n % 3)
            stroke(ren, last, p, wide, c, c);
        last = p;
    }
}

static void draw(SDL_Renderer *const ren, const struct view *const view,
                 const struct drop *const drops, const float *const rings)
{
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_ADD);

    const SDL_FColor white = { 0.85f, 0.9f, 0.95f, 0.85f };
    for (int line = 0; line < LINES; line++) {
        float angle = 2 * SDL_PI_F * line / LINES, near;
        SDL_FPoint last = project(view, place(0, angle, 1), NULL);
        for (int n = 4; n <= STEPS; n += 4) {
            const SDL_FPoint p = project(view, place(n % STEPS, n < STEPS ?
                                         angle : SDL_PI_F - angle, 1), &near);
            const SDL_FColor c = { white.r, white.g, white.b,
                                   white.a * (0.15f + 0.85f * near) };
            if (near > 0.45f || n / 16 % 2)
                stroke(ren, last, p, 2.0f, c, c);
            last = p;
        }
    }

    for (int i = 0; i < DROPS; i++) {
        float s = drops[i].s, angle = drops[i].angle, near;
        const SDL_FPoint head = project(view, place(s, angle, drops[i].out), &near);
        /* The streak runs on to where the drop will be shortly. */
        carry(&s, &angle, 0.07f);
        const SDL_FPoint next = project(view, place(s, angle, drops[i].out), NULL);
        const float bright = 0.45f + 0.55f * near;
        stroke(ren, head, next, 3.0f, (SDL_FColor){ 0.1f, 0.45f, 1, 0 },
               (SDL_FColor){ 0.45f, 0.75f, 1, bright });
    }

    for (int i = 0; i < RINGS; i++)
        ring(ren, view, rings[i], 3.5f, (SDL_FColor){ 0, 1, 1, 1 });
}

int klein_run(void)
{
    static struct drop drops[DROPS];
    static float rings[RINGS];
    struct view view = { 0, 0.22f, 1.15f };
    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;

    if (!SDL_Init(SDL_INIT_VIDEO) ||
        !SDL_CreateWindowAndRenderer("klein water", WIDTH, HEIGHT,
                                     SDL_WINDOW_RESIZABLE, &win, &ren) ||
        !SDL_SetRenderLogicalPresentation(ren, WIDTH, HEIGHT,
                                          SDL_LOGICAL_PRESENTATION_LETTERBOX)) {
        SDL_Log("SDL: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetRenderVSync(ren, 1);

    Uint64 random = 1;
    trace();
    fill(drops, rings, &random);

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
        for (int i = 0; i < DROPS; i++)
            carry(&drops[i].s, &drops[i].angle, dt);
        for (int i = 0; i < RINGS; i++) {
            float angle = 0;
            carry(&rings[i], &angle, dt);
        }

        draw(ren, &view, drops, rings);
        SDL_RenderPresent(ren);
    }

    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}

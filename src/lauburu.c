#include "lauburu.h"

/* A square box, so that the walls treat all four arms alike. */
enum { GRID_W = 192, GRID_H = 192, FINE = 4 };
enum { MAP = GRID_W * FINE, PICTURE = 720 };

static const float size = 24.0f;          /* a comma's radius, in cells */
static const float opening = 2.0f;        /* seconds: it starts to open */
static const float released = 6.0f;       /* the vortices take hold */
static const float circulation = 2400.0f; /* of each vortex, cells^2 per s */

static const struct rgb night = { 0.045f, 0.050f, 0.070f };
static const struct rgb pale = { 0.84f, 0.86f, 0.90f };     /* two arms */
static const struct rgb shade = { 0.10f, 0.12f, 0.17f };    /* the other two */
static const struct rgb rim = { 0.20f, 0.72f, 0.78f };

/* Is (x, y) in the comma of radius `r` that hangs above the origin with its
 * tail there? Half a disc, plus the head, less the hollow under the tail. */
static bool in_comma(const float x, const float y, const float r)
{
    const float h = r / 2;
    const bool half = x <= 0 && x * x + (y + r) * (y + r) <= r * r;
    const bool head = x * x + (y + 1.5f * r) * (y + 1.5f * r) <= h * h;
    const bool hollow = x * x + (y + h) * (y + h) < h * h;
    return (half && !hollow) || head;
}

/* The emblem at (x, y) from the middle, its arms moved `out` cells apart. */
static struct rgb emblem(const float x, const float y, const float out,
                         const bool filled)
{
    struct rgb colour = night;
    const float dot = size / 6, edge = 0.7f;

    for (int k = 0; k < 4; k++) {
        /* Turn the point back by k quarter turns, onto the top comma. */
        const float u = k == 0 ? x : k == 1 ? y : k == 2 ? -x : -y;
        const float v = k == 0 ? y : k == 1 ? -x : k == 2 ? -y : x;
        const bool light = !(k & 1);
        const float head = v + out + 1.5f * size;

        if (in_comma(u, v + out, size)) {
            colour = light ? pale : shade;
            if (!light && (!in_comma(u - edge, v + out, size) ||
                           !in_comma(u + edge, v + out, size) ||
                           !in_comma(u, v + out - edge, size) ||
                           !in_comma(u, v + out + edge, size)))
                colour = rim;
            if (u * u + head * head <= dot * dot)
                colour = light ? shade : pale;
        }
        /* The four grey commas that fill the opening. */
        if (filled && in_comma(u, v, size / 2)) {
            const float g = 0.22f + 0.17f * k;
            const float eye = v + 0.75f * size;
            colour = u * u + eye * eye <= dot * dot / 4
                     ? (struct rgb){ 0.9f - g, 0.92f - g, 0.98f - g }
                     : (struct rgb){ g, 1.03f * g, 1.15f * g };
        }
    }
    return colour;
}

/* Every bit of water is where it started. */
static void settle(struct lauburu *const l)
{
    for (int j = 0; j < MAP; j++) {
        for (int i = 0; i < MAP; i++) {
            l->from[j * MAP + i] = (struct vec2){ (i + 0.5f) / FINE,
                                                  (j + 0.5f) / FINE };
        }
    }
}

/* Bilinear `from` at (x, y) in cells, clamped to the map. */
static inline struct vec2 came_from(const struct vec2 *const map,
                                    const float x, const float y)
{
    const float px = SDL_clamp(x * FINE - 0.5f, 0.0f, MAP - 1.001f);
    const float py = SDL_clamp(y * FINE - 0.5f, 0.0f, MAP - 1.001f);
    const int i = (int)px, j = (int)py;
    const float tx = px - i, ty = py - j;
    const struct vec2 *const c = map + j * MAP + i;

    const struct vec2 a = { c[0].x + tx * (c[1].x - c[0].x),
                            c[0].y + tx * (c[1].y - c[0].y) };
    const struct vec2 b = { c[MAP].x + tx * (c[MAP + 1].x - c[MAP].x),
                            c[MAP].y + tx * (c[MAP + 1].y - c[MAP].y) };
    return (struct vec2){ a.x + ty * (b.x - a.x), a.y + ty * (b.y - a.y) };
}

static void carry(struct lauburu *const l, const float dt)
{
    #pragma omp parallel for
    for (int j = 0; j < MAP; j++) {
        for (int i = 0; i < MAP; i++) {
            const float x = (i + 0.5f) / FINE, y = (j + 0.5f) / FINE;
            const struct vec2 v =
                fluid2d_velocity_at(&l->flow, x - 0.5f, y - 0.5f);
            l->next[j * MAP + i] = came_from(l->from, x - v.x * dt,
                                             y - v.y * dt);
        }
    }
    struct vec2 *const t = l->from; l->from = l->next; l->next = t;
}

/* Four like vortices, one on each arm's dot, turning clockwise on screen. */
static void stir(struct fluid2d *const f)
{
    const float reach = size + 1.5f * size, core = 0.75f * size;

    for (int j = 0; j < f->h; j++) {
        for (int i = 0; i < f->w; i++) {
            struct vec2 v = { 0, 0 };
            for (int k = 0; k < 4; k++) {
                const float cx = 0.5f * (f->w - 1) + (k == 1 ? reach : k == 3 ? -reach : 0);
                const float cy = 0.5f * (f->h - 1) + (k == 2 ? reach : k == 0 ? -reach : 0);
                const float dx = i - cx, dy = j - cy;
                const float r2 = dx * dx + dy * dy + 1e-3f;
                const float turn = circulation / (2 * SDL_PI_F * r2) *
                                   (1 - SDL_expf(-r2 / (core * core)));
                v.x -= turn * dy;
                v.y += turn * dx;
            }
            f->vel[j * f->w + i] = v;
        }
    }
}

bool lauburu_init(struct lauburu *const l, SDL_Renderer *const ren)
{
    l->picture = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32,
                                   SDL_TEXTUREACCESS_STREAMING,
                                   PICTURE, PICTURE);
    return l->picture != NULL;
}

void lauburu_quit(struct lauburu *const l)
{
    SDL_DestroyTexture(l->picture);
    l->picture = NULL;
}

int lauburu_reset(struct lauburu *const l, struct arena *const arena)
{
    if (fluid2d_init(&l->flow, arena, GRID_W, GRID_H, 1) != 0 ||
        !(l->from = arena_alloc(arena, (size_t)MAP * MAP, sizeof *l->from)) ||
        !(l->next = arena_alloc(arena, (size_t)MAP * MAP, sizeof *l->next)))
        return -1;
    l->time = 0;
    settle(l);
    return 0;
}

void lauburu_step(struct lauburu *const l, const float dt)
{
    const float before = l->time;
    l->time += dt;

    if (l->time >= released) {
        if (before < released)
            stir(&l->flow);
        fluid2d_confine(&l->flow, 3.0f, dt);
        fluid2d_step_velocity(&l->flow, dt, 4);
        carry(l, dt);
    }
}

void lauburu_draw(struct lauburu *const l, SDL_Renderer *const ren)
{
    void *pixels;
    int pitch;
    if (!SDL_LockTexture(l->picture, NULL, &pixels, &pitch))
        return;

    const float t = SDL_clamp((l->time - opening) / 3.0f, 0.0f, 1.0f);
    const float out = size * t * t * (3 - 2 * t);
    const bool filled = l->time >= opening + 3.0f;
    const float cell = (float)GRID_W / PICTURE;

    #pragma omp parallel for
    for (int j = 0; j < PICTURE; j++) {
        Uint8 *const row = (Uint8 *)pixels + j * pitch;
        for (int i = 0; i < PICTURE; i++) {
            /* Four samples to a pixel, for smooth edges. */
            struct rgb sum = { 0, 0, 0 };
            for (int s = 0; s < 4; s++) {
                const struct vec2 p = came_from(l->from,
                    (i + 0.25f + 0.5f * (s & 1)) * cell,
                    (j + 0.25f + 0.5f * (s >> 1)) * cell);
                const struct rgb c = emblem(p.x - 0.5f * GRID_W,
                                            p.y - 0.5f * GRID_H, out, filled);
                sum.r += 0.25f * c.r;
                sum.g += 0.25f * c.g;
                sum.b += 0.25f * c.b;
            }
            row[4 * i + 0] = (Uint8)(sum.r * 255.0f);
            row[4 * i + 1] = (Uint8)(sum.g * 255.0f);
            row[4 * i + 2] = (Uint8)(sum.b * 255.0f);
            row[4 * i + 3] = 255;
        }
    }
    SDL_UnlockTexture(l->picture);

    /* Square, in the middle of the night. */
    int w, h;
    SDL_RendererLogicalPresentation mode;
    SDL_GetRenderLogicalPresentation(ren, &w, &h, &mode);
    if (!w || !h)
        SDL_GetCurrentRenderOutputSize(ren, &w, &h);
    SDL_SetRenderDrawColor(ren, (Uint8)(night.r * 255), (Uint8)(night.g * 255),
                           (Uint8)(night.b * 255), 255);
    SDL_RenderClear(ren);
    const float side = SDL_min(w, h);
    SDL_RenderTexture(ren, l->picture, NULL,
                      &(SDL_FRect){ (w - side) / 2, (h - side) / 2, side, side });
}

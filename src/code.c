/* SDL3 demo. R restarts, F hides the frame
 * rate, Esc quits. Up and down change the speed, space pauses.
 *   1  checker bands warped by two fixed vortices
 *   2  particles pushed through the same field
 *   3  live flow: two jets, plus mouse dragging
 *   4  a pool seen from above; drag to stir it
 *   5  a plate pushed through still water, shedding a vortex pair
 *   6  a whirlpool into a sloping pipe; drag to orbit, wheel to zoom, V looks
 *      from above, C hides the inside of the pipe, U views from under water, T
 *      takes a ride down it (needs a GPU)
 *   7  foam streaming between rocks
 *   8  a lauburu, taken up by four vortices
 *   9  a sea pressed and twisted once a second; drag to orbit, wheel to zoom,
 *      V looks from above; Q/A press harder or softer, W/S twist more or less,
 *      E/D beat faster or slower, X restores the forces, H folds it
 *      into a heart
 * 1 and 2 follow the "Visualization" animations in the tutorial. */
#define _POSIX_C_SOURCE 200809L   /* setenv, execv */
#include <stdlib.h>
#include <unistd.h>

#include <SDL3/SDL.h>

#include "dye_gpu.h"
#include "fluid2d.h"
#include "foam.h"
#include "heart.h"
#include "lauburu.h"
#include "sims.h"
#include "water.h"
#include "water_gpu.h"
#include "whirlpool.h"

enum { W = 320, H = 180, DYE = 4, ITERATIONS = 4 };

enum scene { SCENE_CHECKER, SCENE_PARTICLES, SCENE_JETS, SCENE_POOL, SCENE_PLATE,
             SCENE_WHIRLPOOL, SCENE_FOAM,
             SCENE_LAUBURU, SCENE_HEART };

/* The plate scene has its own grid: a height of 192 halves cleanly for the
 * multigrid, which keeps the two vortices mirror images. It is squeezed very
 * slightly to fit the window. */
enum { PH = 192, STROKE_START = 30, STROKE_FRAMES = 36, CYCLE = 660 };

/* Particles are inserted a line at a time into a ring of lines. */
enum { LINE_DOTS = 110, LINES = 70, LINE_FRAMES = 7, BAND_FRAMES = 216 };

struct particles {
    struct vec2 pos[LINES][LINE_DOTS];
    int count;             /* lines inserted so far */
};

static const struct rgb paper = { 0.90f, 0.90f, 0.90f };

/* Two vortices, turning so that the flow between them goes up. The speed is
 * nearly constant near each centre, so the centre turns fastest and winds
 * whatever passes through it into a spiral. */
static void twin_vortices(struct fluid2d *const f)
{
    const float core = 0.03f * H, reach = 0.60f * H;
    const float speed = 60.0f, half = 0.48f * H;

    for (int j = 0; j < f->h; j++) {
        for (int i = 0; i < f->w; i++) {
            struct vec2 v = { 0, 0 };

            for (int side = -1; side <= 1; side += 2) {
                const float dx = i - (0.5f * (W - 1) + side * half);
                const float dy = j - 0.5f * (H - 1);
                const float r2 = dx * dx + dy * dy;
                const float turn = side * speed / (SDL_sqrtf(r2) + core) *
                                   SDL_expf(-r2 / (reach * reach));
                v.x -= turn * dy;
                v.y += turn * dx;
            }
            f->vel[j * f->w + i] = v;
        }
    }
}

/* Fade the old image, and now and then stamp a fresh checker band. */
static void checker(struct fluid2d *const f, struct dye_gpu *const gpu,
                    const int frame)
{
    /* The GPU's half floats would lose so small a step, so it fades in fewer,
     * larger ones: eight ticks' worth at once. */
    if (gpu && frame % 8 == 0)
        dye_gpu_fade(gpu, paper, 1.0f - SDL_powf(1.0f - 0.0022f, 8));

    #pragma omp parallel for if (!gpu)
    for (int k = 0; k < (gpu ? 0 : f->dye_w * f->dye_h); k++) {
        struct rgb *const d = &f->dye[k];
        d->r += 0.0022f * (paper.r - d->r);
        d->g += 0.0022f * (paper.g - d->g);
        d->b += 0.0022f * (paper.b - d->b);
    }
    if (frame % BAND_FRAMES != 0)
        return;

    const int square = f->dye_h / 18;
    const int x0 = f->dye_w / 10, x1 = f->dye_w - x0;
    const int y0 = f->dye_h * 42 / 100, y1 = y0 + 4 * square;

    for (int j = y0; j < y1; j += square) {
        for (int i = x0; i < x1; i += square) {
            const bool odd = ((i - x0) / square + (j - y0) / square) & 1;
            const struct rgb colour = odd
                ? (struct rgb){ 0.20f, 0.50f, 0.80f }
                : (struct rgb){ 0.00f, 0.02f, 0.30f };
            const int i1 = SDL_min(i + square, x1), j1 = SDL_min(j + square, y1);

            if (gpu) {
                dye_gpu_fill(gpu, (SDL_FRect){ i, j, i1 - i, j1 - j }, colour);
                continue;
            }
            for (int v = j; v < j1; v++) {
                for (int u = i; u < i1; u++)
                    f->dye[v * f->dye_w + u] = colour;
            }
        }
    }
}

static void move_particles(struct particles *const p,
                           const struct fluid2d *const f, const float dt)
{
    const int used = p->count < LINES ? p->count : LINES;

    for (int l = 0; l < used; l++) {
        for (int n = 0; n < LINE_DOTS; n++) {
            struct vec2 *const q = &p->pos[l][n];

            /* Midpoint step, so that orbits do not drift outwards. */
            const struct vec2 a = fluid2d_velocity_at(f, q->x, q->y);
            const struct vec2 b = fluid2d_velocity_at(f, q->x + 0.5f * dt * a.x,
                                                         q->y + 0.5f * dt * a.y);
            q->x += dt * b.x;
            q->y += dt * b.y;
        }
    }
}

static void add_line(struct particles *const p, const int tick)
{
    if (tick % LINE_FRAMES != 0)
        return;

    struct vec2 *const line = p->pos[p->count++ % LINES];
    for (int n = 0; n < LINE_DOTS; n++) {
        float x = (n + 0.5f) * W / LINE_DOTS;

        /* Keep out of the vortex cores, leaving a clear eye in each. */
        const float off = x - 0.5f * (W - 1);
        const float core = SDL_fabsf(off) - 0.48f * H;
        if (SDL_fabsf(core) < 0.08f * H)
            x += (off < 0 ? -1 : 1) * (core < 0 ? -1 : 1) *
                 (0.08f * H - SDL_fabsf(core));
        line[n] = (struct vec2){ x, H * 0.5f };
    }
}

static void draw_particles(SDL_Renderer *const ren,
                           const struct particles *const p)
{
    const int used = p->count < LINES ? p->count : LINES;

    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

    for (int age = used - 1; age >= 0; age--) {
        const int l = (p->count - 1 - age) % LINES;
        SDL_FRect dots[LINE_DOTS];

        for (int n = 0; n < LINE_DOTS; n++) {
            dots[n] = (SDL_FRect){ p->pos[l][n].x * DYE, p->pos[l][n].y * DYE,
                                   6, 6 };
        }
        SDL_SetRenderDrawColor(ren, 0, 50, 130,
                               (Uint8)(255 * (LINES - age) / LINES));
        SDL_RenderFillRects(ren, dots, LINE_DOTS);
    }
}

/* Two opposed, offset jets, which roll up into a pair of vortices. */
static void jets(struct fluid2d *const f, struct dye_gpu *const gpu)
{
    if (gpu) {
        dye_gpu_splat(gpu, 80, H * 0.38f, 7,
                      (struct rgb){ 0.25f, 0.08f, 0.01f });
        dye_gpu_splat(gpu, W - 1 - 80, H * 0.62f, 7,
                      (struct rgb){ 0.01f, 0.10f, 0.25f });
    }
    fluid2d_splat(f, 80, H * 0.38f, 7, (struct vec2){ 90, 0 },
                  (struct rgb){ 0.25f, 0.08f, 0.01f });
    fluid2d_splat(f, W - 1 - 80, H * 0.62f, 7, (struct vec2){ -90, 0 },
                  (struct rgb){ 0.01f, 0.10f, 0.25f });
}

/* Ease the flow back towards the twin vortices, so that stirring dies away, and
 * let the odd raindrop fall. */
static void pool(struct fluid2d *const f, struct fluid2d *const rest,
                 struct water *const w, const int frame)
{
    for (int k = 0; k < f->w * f->h; k++) {
        f->vel[k].x += 0.02f * (rest->vel[k].x - f->vel[k].x);
        f->vel[k].y += 0.02f * (rest->vel[k].y - f->vel[k].y);
    }
    if (frame % 2 == 0) {      /* fine drizzle, to keep the surface alive */
        water_drop(w, SDL_randf() * W, SDL_randf() * H, 2.0f, -0.9f);
    }
    if (frame % 25 == 0) {     /* and now and then a fat drop */
        water_drop(w, SDL_randf() * W, SDL_randf() * H, 4.0f, -5.0f);
    }
}

/* Show a whirlpool over each of the two vortices. */
static void add_whirlpools(struct water *const w)
{
    for (int side = -1; side <= 1; side += 2) {
        water_add_whirlpool(w, (struct water_whirlpool){
            .x = 0.5f * (W - 1) + side * 0.48f * H, .y = 0.5f * (H - 1),
            .radius = 0.40f * H, .spin = side * 2.5f,
        });
    }
}

struct plate {
    struct fluid2d flow;
    struct water water;
    int frame;
};

/* All the grids live in static memory, one arena per lifetime. */
#define MIB (1024u * 1024u)
static unsigned char scene_memory[40 * MIB];   /* rebuilt on each scene change */
static unsigned char plate_memory[16 * MIB];   /* rebuilt on each plate push */
static unsigned char rest_memory[4 * MIB];     /* built once */

static struct arena scene_arena = { scene_memory, sizeof scene_memory, 0 };
static struct arena plate_arena = { plate_memory, sizeof plate_memory, 0 };
static struct arena rest_arena  = { rest_memory,  sizeof rest_memory,  0 };

static float plate_x(const int frame)
{
    return 50.0f + 1.3f * (frame - STROKE_START);
}

/* Move a dimple to the strongest spin of its own sign near where it was. */
static void follow(const struct fluid2d *const f,
                   struct water_whirlpool *const p, const float sign,
                   const float fade)
{
    const int cx = (int)p->x, cy = (int)p->y;
    float best = 0.0f;

    for (int j = cy - 8; j <= cy + 8; j++) {
        for (int i = cx - 8; i <= cx + 8; i++) {
            const float c = sign * fluid2d_curl(f, i, j);
            if (c > best) {
                best = c;
                p->x = i;
                p->y = j;
            }
        }
    }
    p->strength = fade * SDL_clamp(best / 6.0f, 0.0f, 1.0f);
}

/* One frame of the plate scene. Returns 0 on success. */
static int plate_step(struct plate *const p, const float dt)
{
    if (p->frame == CYCLE || !p->flow.vel) {
        plate_arena.used = 0;
        if (fluid2d_init(&p->flow, &plate_arena, W, PH, 1) != 0 ||
            water_init(&p->water, &plate_arena, &p->flow, 2) != 0)
            return -1;
        p->water.calm = true;
        p->frame = 0;
    }

    const int t = p->frame - STROKE_START;
    struct water *const w = &p->water;

    if (t >= 0 && t < STROKE_FRAMES) {
        const int x = (int)plate_x(p->frame);
        for (int y = PH / 2 - 22; y < PH / 2 + 22; y++) {
            for (int i = x - 2; i <= x + 2; i++)
                p->flow.vel[y * W + i] = (struct vec2){ 130, 0 };
            if ((y + t) % 6 == 0)
                water_drop(w, x + 4, y, 3, 0.5f);
        }
    }
    fluid2d_confine(&p->flow, 4.0f, dt);
    fluid2d_step_velocity(&p->flow, dt, ITERATIONS);

    /* The dimples appear at the plate's ends as it is drawn out. */
    if (t == STROKE_FRAMES / 2) {
        for (int n = 0; n < 2; n++) {
            water_add_whirlpool(w, (struct water_whirlpool){
                .x = plate_x(p->frame), .y = PH / 2 + (n ? 22 : -22),
                .radius = 17, .smooth = true,
            });
        }
        w->link = true;
    }
    if (w->npools == 2) {
        const float fade = SDL_clamp((CYCLE - p->frame) / 90.0f, 0.0f, 1.0f);

        follow(&p->flow, &w->pools[0], -1.0f, fade);
        follow(&p->flow, &w->pools[1], 1.0f, fade);
        /* The tube trails behind the direction of travel. */
        w->bend = (struct vec2){
            0.5f * (w->pools[0].x + w->pools[1].x) - 45.0f,
            0.5f * (w->pools[0].y + w->pools[1].y),
        };
    }
    water_step(w, &p->flow, dt);
    p->frame++;
    return 0;
}

/* Frame rate, and the time spent working per frame, averaged over half a
 * second. A 60 fps frame has 16.7 ms to spend. */
struct meter {
    Uint64 since, busy;
    int frames;
    float fps, ms;
};

static void draw_meter(SDL_Renderer *const ren, struct meter *const m,
                       const Uint64 busy, const bool visible)
{
    const Uint64 now = SDL_GetTicksNS();
    m->busy += busy;
    m->frames++;

    if (now - m->since >= SDL_NS_PER_SECOND / 2) {
        m->fps = m->frames * (float)SDL_NS_PER_SECOND / (now - m->since);
        m->ms = m->busy / 1e6f / m->frames;
        m->since = now;
        m->busy = 0;
        m->frames = 0;
    }
    if (!visible)
        return;

    const SDL_FRect back = { 8, 8, 312, 28 };
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 170);
    SDL_RenderFillRect(ren, &back);

    SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
    SDL_SetRenderScale(ren, 2, 2);   /* the built-in font is only 8 px */
    SDL_RenderDebugTextFormat(ren, 8, 7, "%3.0f fps  %5.1f ms", m->fps, m->ms);
    SDL_SetRenderScale(ren, 1, 1);
}

static void draw_water(SDL_Texture *const tex, const struct water *const w)
{
    void *pixels;
    int pitch;
    if (!SDL_LockTexture(tex, NULL, &pixels, &pitch))
        return;

    water_render(w, pixels, pitch, W * DYE, H * DYE);
    SDL_UnlockTexture(tex);
}

static void draw_plate(SDL_Renderer *const ren, const struct plate *const p)
{
    const int t = p->frame - 1 - STROKE_START;
    if (t < 0 || t >= STROKE_FRAMES)
        return;

    const float sy = (float)H / PH;
    const SDL_FRect r = { (plate_x(p->frame - 1) - 2) * DYE,
                          (PH / 2 - 22) * sy * DYE, 4 * DYE, 44 * sy * DYE };
    SDL_SetRenderDrawColor(ren, 235, 235, 240, 255);
    SDL_RenderFillRect(ren, &r);
}

/* The GPU's copy of a freshly started scene. */
static void reset_dye(struct dye_gpu *const gpu, const struct fluid2d *const f,
                      const enum scene scene)
{
    dye_gpu_clear(gpu, scene == SCENE_CHECKER ? paper
                                              : (struct rgb){ 0, 0, 0 });
    dye_gpu_set_velocity(gpu, f);
}

static unsigned char lauburu_memory[24 * MIB];
static struct arena lauburu_arena = { lauburu_memory, sizeof lauburu_memory, 0 };

static unsigned char foam_memory[8 * MIB];
static struct arena foam_arena = { foam_memory, sizeof foam_memory, 0 };

/* (Re)start a scene from a clean field. Returns 0 on success. */
static int restart(struct fluid2d *const f, struct water *const w,
                   struct particles *const p, const enum scene scene)
{
    scene_arena.used = 0;
    if (fluid2d_init(f, &scene_arena, W, H, DYE) != 0 ||
        water_init(w, &scene_arena, f, 2) != 0)
        return -1;
    add_whirlpools(w);
    p->count = 0;

    if (scene != SCENE_JETS)
        twin_vortices(f);      /* also the pool's starting flow */
    if (scene == SCENE_CHECKER) {
        for (int k = 0; k < f->dye_w * f->dye_h; k++)
            f->dye[k] = paper;
    }
    return 0;
}

static void draw(SDL_Texture *const tex, const struct fluid2d *const f)
{
    void *pixels;
    int pitch;
    if (!SDL_LockTexture(tex, NULL, &pixels, &pitch))
        return;

    #pragma omp parallel for
    for (int j = 0; j < f->dye_h; j++) {
        Uint8 *const row = (Uint8 *)pixels + j * pitch;
        for (int i = 0; i < f->dye_w; i++) {
            const struct rgb d = f->dye[j * f->dye_w + i];
            row[4 * i + 0] = (Uint8)(d.r * 255.0f);
            row[4 * i + 1] = (Uint8)(d.g * 255.0f);
            row[4 * i + 2] = (Uint8)(d.b * 255.0f);
            row[4 * i + 3] = 255;
        }
    }
    SDL_UnlockTexture(tex);
}

/* By default OpenMP's idle threads spin, which stalls frames for 100 ms or more
 * when other programs want the CPU. Make them sleep, and use half the logical
 * cores. OpenMP reads these only at startup, hence the restart. Variables that
 * are already set are left alone. */
static void tame_openmp(char **const argv)
{
    if (getenv("OMP_WAIT_POLICY"))
        return;

    const int half = SDL_GetNumLogicalCPUCores() / 2;
    char threads[16];
    SDL_snprintf(threads, sizeof threads, "%d", half > 1 ? half : 1);

    setenv("OMP_WAIT_POLICY", "passive", 0);
    setenv("OMP_NUM_THREADS", threads, 0);
    /* Exec the real path, so the process keeps its name. */
    char path[4096];
    const ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
    if (n > 0) {
        path[n] = '\0';
        execv(path, argv);
    }
    /* If that failed, carry on with the defaults. */
}

int demo_run(char **const argv)
{
    tame_openmp(argv);

    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;
    SDL_Texture *tex = NULL;
    struct fluid2d f = { 0 };
    static struct particles particles;
    struct fluid2d rest = { 0 };     /* the pool's undisturbed flow */
    struct water water = { 0 };
    struct water_gpu gpu = { 0 };    /* unused if there is no GPU renderer */
    struct dye_gpu dye = { 0 };
    struct water_fields pool_fields = { 0 }, plate_fields = { 0 };
    static struct plate plate;
    static struct foam foam;
    static struct lauburu lauburu;
    static struct heart heart;
    heart_defaults(&heart);
    struct whirlpool whirl = { 0 };
    struct camera camera = { -0.5f, 0.75f, 140.0f };
    struct camera heart_eye = { 0, 0.55f, 140.0f };
    enum scene scene = SCENE_CHECKER;
    int tick = 0;                 /* counts 60 Hz simulation ticks */
    struct meter meter = { 0 };
    bool show_meter = true;
    bool top_down = false;        /* the whirlpool seen from straight above */
    bool see_through = true;      /* the whirlpool's pipe */
    float ride_since = -1;        /* when the whirlpool ride began; < 0 is off */
    float speed = 1;              /* of time: a quarter to four times */
    float clock = 0;              /* seconds of that time */
    bool paused = false;
    int status = 1;

    if (!SDL_Init(SDL_INIT_VIDEO) ||
        !(win = SDL_CreateWindow("fluid", W * DYE, H * DYE,
                                 SDL_WINDOW_RESIZABLE)) ||
        /* The GPU renderer can run the water shader; any other will do. */
        (!(ren = SDL_CreateGPURenderer(NULL, win)) &&
         !(ren = SDL_CreateRenderer(win, NULL))) ||
        !SDL_SetRenderLogicalPresentation(ren, W * DYE, H * DYE,
                                          SDL_LOGICAL_PRESENTATION_LETTERBOX) ||
        !(tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32,
                                  SDL_TEXTUREACCESS_STREAMING,
                                  W * DYE, H * DYE))) {
        SDL_Log("SDL: %s", SDL_GetError());
        goto done;
    }
    if (restart(&f, &water, &particles, scene) != 0 ||
        fluid2d_init(&rest, &rest_arena, W, H, 1) != 0) {
        SDL_Log("arena too small for this grid size");
        goto done;
    }
    twin_vortices(&rest);
    SDL_SetRenderVSync(ren, 1);
    if (!foam_init(&foam, ren) || !lauburu_init(&lauburu, ren)) {
        SDL_Log("SDL: %s", SDL_GetError());
        status = 1;
        goto done;
    }

    const bool shader =
        dye_gpu_init(&dye, ren, W, H, DYE) &&
        water_gpu_init(&gpu, ren) &&
        water_fields_init(&pool_fields, &gpu, 2 * W, 2 * H) &&
        water_fields_init(&plate_fields, &gpu, 2 * W, 2 * PH);
    if (!shader)
        SDL_Log("no GPU shaders, using the CPU: %s", SDL_GetError());

    const bool can_whirl = shader && whirlpool_init(&whirl, ren);
    struct dye_gpu *const gdye = shader ? &dye : NULL;
    if (gdye)
        reset_dye(gdye, &f, scene);

    /* Draw at the display's rate, up to 144. */
    const SDL_DisplayMode *const mode =
        SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win));
    const float refresh = mode ? mode->refresh_rate : 0.0f;
    const float rate = SDL_clamp(refresh, 60.0f, 144.0f);
    const Uint64 frame_ns = (Uint64)(SDL_NS_PER_SECOND / rate);

    /* The velocity, ripples and timed effects advance in fixed ticks, so they
     * behave the same at any frame rate. Dye and particles move every frame. */
    const float tick_dt = 1.0f / 60.0f;
    float owed = tick_dt;         /* time not yet ticked */
    Uint64 last = SDL_GetTicksNS();
    bool running = true;
    status = 0;

    while (running) {
        const Uint64 start = SDL_GetTicksNS();
        /* After a stall, slow down rather than leap ahead. */
        const float dt = paused ? 0 : speed * SDL_min((start - last) / 1e9f, 0.05f);
        clock += dt;
        last = start;
        SDL_Event e;

        while (SDL_PollEvent(&e)) {
            SDL_ConvertEventToRenderCoordinates(ren, &e);

            switch (e.type) {
            case SDL_EVENT_QUIT:
                running = false;
                break;

            case SDL_EVENT_KEY_DOWN: {
                enum scene next = scene;

                switch (e.key.key) {
                case SDLK_ESCAPE: running = false;          break;
                case SDLK_F:      show_meter = !show_meter; break;
                case SDLK_Q: heart.press = SDL_min(heart.press + 0.25f, 3); break;
                case SDLK_A: heart.press = SDL_max(heart.press - 0.25f, 0); break;
                case SDLK_W: heart.twist = SDL_min(heart.twist + 0.25f, 3); break;
                case SDLK_S: heart.twist = SDL_max(heart.twist - 0.25f, -3); break;
                case SDLK_E: heart.bpm = SDL_min(heart.bpm + 10, 150);      break;
                case SDLK_D: heart.bpm = SDL_max(heart.bpm - 10, 20);       break;
                case SDLK_X: heart_defaults(&heart);                        break;
                case SDLK_H:
                    if (scene == SCENE_HEART) {
                        heart.folding = !heart.folding;
                        /* Side on to see the heart, down again on the sea. */
                        heart_eye.pitch = heart.folding ? 0.15f : 0.55f;
                        top_down = false;
                    }
                    break;
                case SDLK_V:      top_down = !top_down;     break;
                case SDLK_T:      ride_since = ride_since < 0 ? clock : -1; break;
                case SDLK_UP:     speed = SDL_min(2 * speed, 4.0f);   break;
                case SDLK_DOWN:   speed = SDL_max(speed / 2, 0.25f);  break;
                case SDLK_SPACE:  paused = !paused;                   break;
                case SDLK_U:                          /* side on, submerged */
                    camera = camera.pitch < 0.1f
                             ? (struct camera){ -0.5f, 0.75f, 140.0f }
                             : (struct camera){ 0.25f, -0.05f, 140.0f };
                    top_down = false;
                    break;
                case SDLK_C:      see_through = !see_through; break;
                case SDLK_1:      next = SCENE_CHECKER;     break;
                case SDLK_2:      next = SCENE_PARTICLES;   break;
                case SDLK_3:      next = SCENE_JETS;        break;
                case SDLK_4:      next = SCENE_POOL;        break;
                case SDLK_5:      next = SCENE_PLATE;       break;
                case SDLK_6:      next = SCENE_WHIRLPOOL;   break;
                case SDLK_7:      next = SCENE_FOAM;        break;
                case SDLK_8:      next = SCENE_LAUBURU;     break;
                case SDLK_9:      next = SCENE_HEART;       break;
                }

                if (next != scene || e.key.key == SDLK_R) {
                    scene = next;
                    tick = 0;
                    plate.frame = CYCLE;      /* start the stroke afresh */
                    if (restart(&f, &water, &particles, scene) != 0) {
                        status = 1;
                        goto done;
                    }
                    if (gdye)
                        reset_dye(gdye, &f, scene);
                    if (scene == SCENE_HEART)
                        heart_reset(&heart);
                    if (scene == SCENE_LAUBURU) {
                        lauburu_arena.used = 0;
                        if (lauburu_reset(&lauburu, &lauburu_arena) != 0) {
                            status = 1;
                            goto done;
                        }
                    }
                    if (scene == SCENE_FOAM) {
                        foam_arena.used = 0;
                        if (foam_reset(&foam, &foam_arena) != 0) {
                            status = 1;
                            goto done;
                        }
                    }
                }
                break;
            }

            case SDL_EVENT_MOUSE_WHEEL:
                {
                    struct camera *const eye =
                        scene == SCENE_HEART ? &heart_eye : &camera;
                    eye->distance = SDL_clamp(eye->distance - 8.0f * e.wheel.y,
                                              70.0f, 320.0f);
                }
                break;

            case SDL_EVENT_MOUSE_MOTION:
                if (scene == SCENE_HEART && !top_down &&
                    (e.motion.state & SDL_BUTTON_LMASK)) {
                    heart_eye.yaw += 0.005f * e.motion.xrel;
                    heart_eye.pitch = SDL_clamp(
                        heart_eye.pitch + 0.005f * e.motion.yrel,
                        0.08f, SDL_PI_F / 2);
                }
                if (scene == SCENE_WHIRLPOOL && !top_down && (e.motion.state & SDL_BUTTON_LMASK)) {
                    camera.yaw += 0.005f * e.motion.xrel;
                    camera.pitch = SDL_clamp(camera.pitch + 0.005f * e.motion.yrel,
                                             -0.25f, 1.5f);
                }
                if ((scene == SCENE_JETS || scene == SCENE_POOL) &&
                    (e.motion.state & SDL_BUTTON_LMASK)) {
                    const struct vec2 v = { e.motion.xrel * 30.0f / DYE,
                                            e.motion.yrel * 30.0f / DYE };
                    fluid2d_splat(&f, e.motion.x / DYE, e.motion.y / DYE, 8, v,
                                  (struct rgb){ 0.2f, 0.25f, 0.1f });
                    if (gdye && scene == SCENE_JETS) {
                        dye_gpu_splat(gdye, e.motion.x / DYE, e.motion.y / DYE,
                                      8, (struct rgb){ 0.2f, 0.25f, 0.1f });
                    }
                    if (scene == SCENE_POOL) {
                        water_drop(&water, e.motion.x / DYE, e.motion.y / DYE,
                                   5, -0.8f);
                    }
                }
                break;
            }
        }

        /* A little slack, so that a 60 Hz display ticks exactly once a frame. */
        owed += dt;
        bool ticked = false;

        for (; owed >= 0.9f * tick_dt; owed -= tick_dt, tick++) {
            ticked = true;
            switch (scene) {
            case SCENE_WHIRLPOOL:       /* drawn from the time alone */
                break;
            case SCENE_HEART:
                heart_step(&heart, tick_dt);
                break;
            case SCENE_LAUBURU:
                lauburu_step(&lauburu, tick_dt);
                break;
            case SCENE_FOAM:
                foam_step(&foam, tick_dt);
                break;
            case SCENE_CHECKER:
                checker(&f, gdye, tick);
                break;
            case SCENE_PARTICLES:
                add_line(&particles, tick);
                break;
            case SCENE_JETS:
                jets(&f, gdye);
                fluid2d_step_velocity(&f, tick_dt, ITERATIONS);
                break;
            case SCENE_POOL:
                pool(&f, &rest, &water, tick);
                fluid2d_step_velocity(&f, tick_dt, ITERATIONS);
                water_step(&water, &f, tick_dt);
                break;
            case SCENE_PLATE:
                if (plate_step(&plate, tick_dt) != 0) {
                    status = 1;
                    goto done;
                }
                break;
            }
        }

        if (scene == SCENE_CHECKER || scene == SCENE_JETS) {
            if (gdye) {
                if (ticked && scene == SCENE_JETS)
                    dye_gpu_set_velocity(gdye, &f);
                dye_gpu_advect(gdye, dt);
            } else {
                fluid2d_advect_dye(&f, dt);
            }
        } else if (scene == SCENE_PARTICLES)
            move_particles(&particles, &f, dt);

        SDL_SetRenderDrawColor(ren, 230, 230, 230, 255);
        SDL_RenderClear(ren);
        switch (scene) {
        case SCENE_WHIRLPOOL:
            if (!can_whirl) {
                SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
                SDL_RenderDebugText(ren, 16, 48, "The whirlpool needs a GPU.");
                break;
            }
            whirlpool_draw(&whirl,
                           top_down ? (struct camera){ 0, SDL_PI_F / 2, camera.distance }
                                    : camera,
                           (float)W / H, clock, see_through,
                           ride_since < 0 ? -1.0f : clock - ride_since);
            break;
        case SCENE_HEART:
            heart_draw(&heart, ren, W * DYE, H * DYE, heart_eye.yaw,
                       top_down ? SDL_PI_F / 2 : heart_eye.pitch,
                       heart_eye.distance / 140.0f);
            break;
        case SCENE_LAUBURU:
            lauburu_draw(&lauburu, ren);
            break;
        case SCENE_FOAM:
            foam_draw(&foam, ren, DYE);
            break;
        case SCENE_PARTICLES:
            draw_particles(ren, &particles);
            break;
        case SCENE_CHECKER:
        case SCENE_JETS:
            if (gdye) {
                dye_gpu_draw(gdye);
            } else {
                draw(tex, &f);
                SDL_RenderTexture(ren, tex, NULL, NULL);
            }
            break;
        case SCENE_POOL:
        case SCENE_PLATE: {
            const bool plated = scene == SCENE_PLATE;
            const struct water *const shown = plated ? &plate.water : &water;

            if (shader) {
                const struct water_fields *const fields =
                    plated ? &plate_fields : &pool_fields;
                if (ticked)
                    water_gpu_upload(&gpu, fields, shown);
                water_gpu_draw(&gpu, fields, W * DYE, H * DYE);
            } else {
                if (ticked)
                    draw_water(tex, shown);
                SDL_RenderTexture(ren, tex, NULL, NULL);
            }
            if (plated)
                draw_plate(ren, &plate);
            break;
        }
        }
        draw_meter(ren, &meter, SDL_GetTicksNS() - start, show_meter);
        if (scene == SCENE_HEART && show_meter) {
            SDL_SetRenderDrawColor(ren, 170, 200, 210, 255);
            SDL_SetRenderScale(ren, 2, 2);
            SDL_RenderDebugTextFormat(ren, 8, H * DYE / 2 - 16,
                "Q/A press %.2f   W/S twist %.2f   E/D %.0f bpm  X reset  H heart",
                heart.press, heart.twist, heart.bpm);
            SDL_SetRenderScale(ren, 1, 1);
        }
        if (paused || speed != 1) {
            SDL_SetRenderDrawColor(ren, 255, 140, 0, 255);
            SDL_SetRenderScale(ren, 2, 2);
            if (paused)
                SDL_RenderDebugText(ren, 8, 24, "paused");
            else
                SDL_RenderDebugTextFormat(ren, 8, 24, "speed %gx", speed);
            SDL_SetRenderScale(ren, 1, 1);
        }
        SDL_RenderPresent(ren);

        /* Cap the rate in case vsync is off or the display is faster. */
        const Uint64 spent = SDL_GetTicksNS() - start;
        if (spent < frame_ns)
            SDL_DelayNS(frame_ns - spent);
    }

done:
    water_fields_quit(&pool_fields, &gpu);
    water_fields_quit(&plate_fields, &gpu);
    water_gpu_quit(&gpu);
    dye_gpu_quit(&dye);
    foam_quit(&foam);
    lauburu_quit(&lauburu);
    whirlpool_quit(&whirl);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return status;
}

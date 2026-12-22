#include "foam.h"

enum { SCALE = 4, BED_W = FOAM_W * SCALE, BED_H = FOAM_H * SCALE, SPRITE = 64 };

/* Cells per second, up the screen: about a quarter of the width, as timed from
 * a video. */
static const float stream = 75.0f;

/* The rocks: ellipses, in grid cells. */
static const struct { float x, y, rx, ry; } rocks[] = {
    {   4,  22, 46, 62 },
    { 285,  42, 44, 58 },
};

/* How deep inside a rock a point is: under 1 is inside. */
static float rock_at(const float x, const float y, int *const which)
{
    float best = 1e9f;
    for (int n = 0; n < (int)SDL_arraysize(rocks); n++) {
        const float dx = (x - rocks[n].x) / rocks[n].rx;
        const float dy = (y - rocks[n].y) / rocks[n].ry;
        /* A lumpy outline. */
        const float lump = 0.07f * SDL_sinf(0.23f * x + 2 * n) *
                           SDL_sinf(0.19f * y) + 0.03f * SDL_sinf(0.7f * (x + y));
        const float r = SDL_sqrtf(dx * dx + dy * dy) + lump;
        if (r < best) {
            best = r;
            if (which)
                *which = n;
        }
    }
    return best;
}

static float random_unit(struct foam *const s)
{
    return SDL_randf_r(&s->random);
}

/* Smooth noise in 0..1. */
static float noise(const float x, const float y)
{
    const int i = (int)SDL_floorf(x), j = (int)SDL_floorf(y);
    float tx = x - i, ty = y - j, v[4];

    for (int n = 0; n < 4; n++) {
        Uint32 h = (Uint32)(i + (n & 1)) * 374761393u +
                   (Uint32)(j + (n >> 1)) * 668265263u;
        h = (h ^ (h >> 13)) * 1274126177u;
        v[n] = (h >> 24) / 255.0f;
    }
    tx *= tx * (3 - 2 * tx);
    ty *= ty * (3 - 2 * ty);
    const float a = v[0] + tx * (v[1] - v[0]), b = v[2] + tx * (v[3] - v[2]);
    return a + ty * (b - a);
}

static void paint_bed(Uint8 *const pixels)
{
    for (int y = 0; y < BED_H; y++) {
        for (int x = 0; x < BED_W; x++) {
            const float pebble = noise(x / 22.0f, y / 22.0f);
            const float grain = noise(x / 5.0f, y / 5.0f);
            float light = 0.55f + 0.6f * pebble + 0.3f * grain;
            float r = 74, g = 60, b = 44;                  /* bed, under water */

            int n = 0;
            const float in = rock_at((float)x / SCALE, (float)y / SCALE, &n);
            if (in < 1.0f) {
                light = 0.6f + 0.5f * noise(x / 60.0f, y / 60.0f) +
                        0.35f * grain + 0.35f * (1.0f - in);
                r = 100, g = 76, b = 56;
                if (noise(x / 9.0f + 40, y / 9.0f) > 0.78f)  /* wet glints */
                    light += 0.3f;
            } else if (in < 1.12f) {
                light *= 0.5f + 4.0f * (in - 1.0f);        /* shadow at the foot */
            }
            Uint8 *const p = pixels + 4 * ((size_t)y * BED_W + x);
            p[0] = (Uint8)SDL_min(r * light, 255.0f);
            p[1] = (Uint8)SDL_min(g * light, 255.0f);
            p[2] = (Uint8)SDL_min(b * light, 255.0f);
            p[3] = 255;
        }
    }
}

/* Three pictures side by side: a white bubble, a dark one, and the milky film
 * under them. */
static void paint_sprites(Uint8 *const pixels)
{
    for (int kind = 0; kind < 3; kind++) {
        for (int y = 0; y < SPRITE; y++) {
            for (int x = 0; x < SPRITE; x++) {
                const float u = (x + 0.5f) / SPRITE * 2 - 1;
                const float v = (y + 0.5f) / SPRITE * 2 - 1;
                const float r = SDL_sqrtf(u * u + v * v);
                float grey = 190, alpha;

                if (kind == 2) {
                    grey = 172;
                    alpha = SDL_clamp((1.0f - r) * 2.0f, 0.0f, 1.0f) * 0.8f;
                } else {
                    const float rim = SDL_clamp(1.0f - SDL_fabsf(r - 0.78f) / 0.2f,
                                                0.0f, 1.0f);
                    const float middle = kind ? 62 : 150;
                    grey = middle + rim * (225 - middle);
                    /* A window of sky, and a smaller one opposite. */
                    const float a = SDL_sqrtf((u + 0.35f) * (u + 0.35f) + (v + 0.35f) * (v + 0.35f));
                    const float b = SDL_sqrtf((u - 0.3f) * (u - 0.3f) + (v - 0.32f) * (v - 0.32f));
                    if (a < 0.2f)
                        grey = 250;
                    else if (b < 0.12f)
                        grey = SDL_max(grey, 200);
                    alpha = SDL_clamp((1.0f - r) * 10.0f, 0.0f, 1.0f);
                }
                Uint8 *const p = pixels + 4 * (y * 3 * SPRITE + kind * SPRITE + x);
                p[0] = (Uint8)grey;
                p[1] = (Uint8)grey;
                p[2] = (Uint8)SDL_min(grey + 5, 255.0f);
                p[3] = (Uint8)(alpha * 255);
            }
        }
    }
}

bool foam_init(struct foam *const s, SDL_Renderer *const ren)
{
    static Uint8 bed[BED_W * BED_H * 4], sprites[3 * SPRITE * SPRITE * 4];
    paint_bed(bed);
    paint_sprites(sprites);

    s->bed = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32,
                               SDL_TEXTUREACCESS_STATIC, BED_W, BED_H);
    s->sprites = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32,
                                   SDL_TEXTUREACCESS_STATIC, 3 * SPRITE, SPRITE);
    for (int n = 0; n < FOAM_BUBBLES; n++) {
        static const int corner[6] = { 0, 1, 2, 2, 1, 3 };
        for (int k = 0; k < 6; k++)
            s->index[6 * n + k] = 4 * n + corner[k];
    }
    return s->bed && s->sprites &&
           SDL_UpdateTexture(s->bed, NULL, bed, BED_W * 4) &&
           SDL_UpdateTexture(s->sprites, NULL, sprites, 3 * SPRITE * 4) &&
           SDL_SetTextureBlendMode(s->sprites, SDL_BLENDMODE_BLEND);
}

void foam_quit(struct foam *const s)
{
    SDL_DestroyTexture(s->bed);
    SDL_DestroyTexture(s->sprites);
    s->bed = s->sprites = NULL;
}

/* A new bubble at (x, y). Dark, large ones gather in a streak along the
 * stream, which wanders with time. */
static void spawn(struct foam *const s, struct foam_bubble *const b,
                  const float x, const float y)
{
    const float middle = 0.52f * FOAM_W + 30.0f * (noise(s->time * 0.4f, 3) - 0.5f);
    const float away = (x - middle) / 45.0f;
    const float streak = SDL_expf(-away * away);
    const float size = random_unit(s);

    b->pos = (struct vec2){ x, y };
    b->radius = 0.8f + 0.7f * random_unit(s) + 2.2f * size * size * size * size;
    b->kind = random_unit(s) < 0.05f + 0.55f * streak * noise(x / 14, s->time);
    if (b->kind)
        b->radius *= 1.15f;
}

/* The stream passes through the whole grid; the solver works out how it is
 * disturbed. Nothing moves inside the rocks, and the water arriving from below
 * sways a little. */
static void drive(struct foam *const s)
{
    struct fluid2d *const f = &s->flow;

    for (int j = 0; j < f->h; j++) {
        for (int i = 0; i < f->w; i++) {
            struct vec2 *const v = &f->vel[j * f->w + i];

            if (rock_at(i, j, NULL) < 1.0f) {
                *v = (struct vec2){ -f->through.x, -f->through.y };
            } else if (j >= f->h - 4) {
                *v = (struct vec2){
                    40.0f * (noise(i / 40.0f, s->time * 0.7f) - 0.5f),
                    40.0f * (noise(i / 55.0f, s->time * 0.5f + 9) - 0.5f),
                };
            }
        }
    }
}

int foam_reset(struct foam *const s, struct arena *const arena)
{
    if (fluid2d_init(&s->flow, arena, FOAM_W, FOAM_H, 1) != 0)
        return -1;
    s->flow.through = (struct vec2){ 0, -stream };
    s->random = 1;
    s->time = 0;
    for (int n = 0; n < 240; n++) {         /* get the stream going */
        drive(s);
        fluid2d_step_velocity(&s->flow, 1.0f / 60, 4);
    }
    for (int n = 0; n < FOAM_BUBBLES; n++) {
        float x, y;
        do {
            x = random_unit(s) * FOAM_W;
            y = random_unit(s) * (FOAM_H + 24);
        } while (rock_at(x, y, NULL) < 1.05f);
        spawn(s, &s->bubble[n], x, y);
    }
    return 0;
}

void foam_step(struct foam *const s, const float dt)
{
    s->time += dt;
    drive(s);
    fluid2d_confine(&s->flow, 4.0f, dt);
    fluid2d_step_velocity(&s->flow, dt, 4);

    for (int n = 0; n < FOAM_BUBBLES; n++) {
        struct foam_bubble *const b = &s->bubble[n];
        /* Below the screen the stream is taken as that of its last row. */
        const struct vec2 v = fluid2d_velocity_at(&s->flow, b->pos.x, b->pos.y);
        b->pos.x += (v.x + s->flow.through.x) * dt;
        b->pos.y += (v.y + s->flow.through.y) * dt;

        int k = 0;
        const float in = rock_at(b->pos.x, b->pos.y, &k);
        if (in < 1.03f) {                     /* slide off the rock */
            b->pos.x += (b->pos.x - rocks[k].x) * (1.03f - in);
            b->pos.y += (b->pos.y - rocks[k].y) * (1.03f - in);
        }
        /* Gone, stuck or burst: another arrives from below. */
        if (b->pos.y < -4 || b->pos.x < -4 || b->pos.x > FOAM_W + 4 ||
            random_unit(s) < 0.03f * dt) {
            float x;
            do
                x = random_unit(s) * FOAM_W;
            while (rock_at(x, FOAM_H, NULL) < 1.05f);
            spawn(s, b, x, FOAM_H + random_unit(s) * stream * 0.25f);
        }
    }
}

/* Every bubble as a square showing sprite `kind`, or its own if negative. */
static void draw_layer(struct foam *const s, SDL_Renderer *const ren,
                       const float scale, const int kind, const float grow)
{
    for (int n = 0; n < FOAM_BUBBLES; n++) {
        const struct foam_bubble *const b = &s->bubble[n];
        const int k = kind < 0 ? b->kind : kind;
        const float r = b->radius * grow * scale;

        for (int c = 0; c < 4; c++) {
            s->vertex[4 * n + c] = (SDL_Vertex){
                .position = { b->pos.x * scale + (c & 1 ? r : -r),
                              b->pos.y * scale + (c >> 1 ? r : -r) },
                .color = { 1, 1, 1, 1 },
                .tex_coord = { (k + (c & 1)) / 3.0f, c >> 1 },
            };
        }
    }
    SDL_RenderGeometry(ren, s->sprites, s->vertex, 4 * FOAM_BUBBLES,
                       s->index, 6 * FOAM_BUBBLES);
}

void foam_draw(struct foam *const s, SDL_Renderer *const ren, const float scale)
{
    SDL_RenderTexture(ren, s->bed, NULL, NULL);
    draw_layer(s, ren, scale, 2, 2.4f);
    draw_layer(s, ren, scale, -1, 1.0f);
}

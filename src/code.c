/* SDL3 demo: two jets of dye, plus mouse dragging. R resets, Esc quits. */
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "fluid2d.h"

enum { W = 320, H = 180, SCALE = 4, ITERATIONS = 30 };

static void jets(struct fluid2d *const f, const float t)
{
    const float sway = 25.0f * SDL_sinf(t * 1.3f);

    fluid2d_splat(f, 12, H * 0.45f, 7, (struct vec2){ 90,  sway },
                  (struct rgb){ 0.25f, 0.08f, 0.01f });
    fluid2d_splat(f, W - 13, H * 0.55f, 7, (struct vec2){ -90, -sway },
                  (struct rgb){ 0.01f, 0.10f, 0.25f });
}

static void draw(SDL_Texture *const tex, const struct fluid2d *const f)
{
    void *pixels;
    int pitch;
    if (!SDL_LockTexture(tex, NULL, &pixels, &pitch))
        return;

    for (int j = 0; j < f->h; j++) {
        Uint8 *const row = (Uint8 *)pixels + j * pitch;
        for (int i = 0; i < f->w; i++) {
            const struct rgb d = f->dye[j * f->w + i];
            row[4 * i + 0] = (Uint8)(d.r * 255.0f);
            row[4 * i + 1] = (Uint8)(d.g * 255.0f);
            row[4 * i + 2] = (Uint8)(d.b * 255.0f);
            row[4 * i + 3] = 255;
        }
    }
    SDL_UnlockTexture(tex);
}

int main(const int argc, char **const argv)
{
    (void)argc; (void)argv;

    SDL_Window *win = NULL;
    SDL_Renderer *ren = NULL;
    SDL_Texture *tex = NULL;
    struct fluid2d f = { 0 };
    int status = 1;

    if (!SDL_Init(SDL_INIT_VIDEO) ||
        !SDL_CreateWindowAndRenderer("fluid", W * SCALE, H * SCALE,
                                     SDL_WINDOW_RESIZABLE, &win, &ren) ||
        !SDL_SetRenderLogicalPresentation(ren, W, H,
                                          SDL_LOGICAL_PRESENTATION_LETTERBOX) ||
        !(tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32,
                                  SDL_TEXTUREACCESS_STREAMING, W, H))) {
        SDL_Log("SDL: %s", SDL_GetError());
        goto done;
    }
    if (fluid2d_init(&f, W, H) != 0) {
        SDL_Log("out of memory");
        goto done;
    }
    SDL_SetRenderVSync(ren, 1);

    const float dt = 1.0f / 60.0f;
    float t = 0.0f;
    bool running = true;
    status = 0;

    while (running) {
        const Uint64 start = SDL_GetTicksNS();
        SDL_Event e;

        while (SDL_PollEvent(&e)) {
            SDL_ConvertEventToRenderCoordinates(ren, &e);

            if (e.type == SDL_EVENT_QUIT) {
                running = false;
            } else if (e.type == SDL_EVENT_KEY_DOWN) {
                if (e.key.key == SDLK_ESCAPE)
                    running = false;
                if (e.key.key == SDLK_R) {
                    fluid2d_free(&f);
                    if (fluid2d_init(&f, W, H) != 0) {
                        status = 1;
                        goto done;
                    }
                }
            } else if (e.type == SDL_EVENT_MOUSE_MOTION &&
                       (e.motion.state & SDL_BUTTON_LMASK)) {
                const struct vec2 v = { e.motion.xrel * 30.0f, e.motion.yrel * 30.0f };
                fluid2d_splat(&f, e.motion.x, e.motion.y, 8, v,
                              (struct rgb){ 0.2f, 0.25f, 0.1f });
            }
        }

        jets(&f, t);
        fluid2d_step(&f, dt, ITERATIONS);
        t += dt;

        draw(tex, &f);
        SDL_RenderClear(ren);
        SDL_RenderTexture(ren, tex, NULL, NULL);
        SDL_RenderPresent(ren);

        /* Cap at 60 fps in case vsync is off or the display is faster. */
        const Uint64 spent = SDL_GetTicksNS() - start;
        if (spent < SDL_NS_PER_SECOND / 60)
            SDL_DelayNS(SDL_NS_PER_SECOND / 60 - spent);
    }

done:
    fluid2d_free(&f);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return status;
}

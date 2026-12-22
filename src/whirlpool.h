#ifndef WHIRLPOOL_H
#define WHIRLPOOL_H

/* A whirlpool over the mouth of a pipe running downhill, its air core drawn
 * into the pipe. This is modelled, not solved: the sizes and the rate of spin
 * were taken from a real one. Needs SDL's "gpu" renderer. */

#include <SDL3/SDL.h>

struct camera {
    float yaw, pitch;      /* radians; pitch is the angle looking down */
    float distance;        /* as the wheel sets it; 140 is the usual view */
};

struct whirlpool {
    SDL_Renderer *ren;
    SDL_GPUShader *shader;
    SDL_GPURenderState *state;
    SDL_Texture *quad;
};

bool whirlpool_init(struct whirlpool *const w, SDL_Renderer *const ren);
void whirlpool_quit(struct whirlpool *const w);

/* `time` in seconds. `see_through` shows the core inside the pipe. A `ride` of
 * zero or more seconds takes the view from someone being swallowed, in place of
 * `camera`; negative is no ride. */
void whirlpool_draw(const struct whirlpool *const w, const struct camera camera,
                    const float aspect, const float time, const bool see_through,
                    const float ride);

#endif

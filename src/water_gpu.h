#ifndef WATER_GPU_H
#define WATER_GPU_H

/* Shades a struct water on the GPU. Needs SDL's "gpu" renderer. */

#include <SDL3/SDL.h>

#include "water.h"

struct water_gpu {
    SDL_Renderer *ren;
    SDL_GPUShader *shader;
    SDL_GPUSampler *sampler;
    SDL_Texture *quad;         /* blank; drawing it runs the shader */
};

/* False, with SDL_GetError() set, if this renderer cannot do it. */
bool water_gpu_init(struct water_gpu *const g, SDL_Renderer *const ren);
void water_gpu_quit(struct water_gpu *const g);

/* One water grid's data on the GPU. */
struct water_fields {
    SDL_GPUTexture *data;
    SDL_GPUTransferBuffer *staging;
    SDL_GPURenderState *state; /* the shader, bound to `data` */
    int w, h;                  /* ripple cells */
};

/* Room for a water grid of w by h cells. False on failure. */
bool water_fields_init(struct water_fields *const f,
                       const struct water_gpu *const g,
                       const int w, const int h);
void water_fields_quit(struct water_fields *const f,
                       const struct water_gpu *const g);

/* Copy the current surface to the GPU. Call after water_step. The grid must be
 * the size given to water_fields_init. */
void water_gpu_upload(const struct water_gpu *const g,
                      const struct water_fields *const f,
                      const struct water *const s);

/* Draw over the whole target, laid out as an image of out_w by out_h. */
void water_gpu_draw(const struct water_gpu *const g, const struct water_fields *const f,
                    const int out_w, const int out_h);

#endif

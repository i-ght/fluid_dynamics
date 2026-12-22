#ifndef DYE_GPU_H
#define DYE_GPU_H

/* The dye of a struct fluid2d, kept and advected on the GPU. Needs SDL's "gpu"
 * renderer. The velocity still comes from the CPU solver. */

#include <SDL3/SDL.h>

#include "fluid2d.h"

struct dye_gpu {
    SDL_Renderer *ren;
    int w, h, scale;               /* flow cells; dye texels per cell */
    SDL_GPUShader *shader, *show_shader;
    SDL_GPUSampler *sampler;
    SDL_GPUTexture *velocity;
    SDL_GPUTransferBuffer *staging;
    SDL_GPURenderState *state, *show_state;
    SDL_Texture *now, *next;       /* the dye, and where the next goes */
    SDL_Texture *disc;             /* soft brush for splats */
    unsigned frame;                /* advection steps so far */
};

/* False, with SDL_GetError() set, if this renderer cannot do it. */
bool dye_gpu_init(struct dye_gpu *const d, SDL_Renderer *const ren,
                  const int w, const int h, const int scale);
void dye_gpu_quit(struct dye_gpu *const d);

void dye_gpu_clear(struct dye_gpu *const d, const struct rgb colour);

/* As the dye half of fluid2d_splat: (x, y) and radius in flow cells. */
void dye_gpu_splat(struct dye_gpu *const d, const float x, const float y,
                   const float radius, const struct rgb dye);

/* Move all the dye a fraction `amount` of the way towards `colour`. */
void dye_gpu_fade(struct dye_gpu *const d, const struct rgb colour,
                  const float amount);

/* Paint a solid rectangle, in dye texels. */
void dye_gpu_fill(struct dye_gpu *const d, const SDL_FRect area,
                  const struct rgb colour);

/* Call whenever the flow's velocity has changed. */
void dye_gpu_set_velocity(struct dye_gpu *const d,
                          const struct fluid2d *const f);

void dye_gpu_advect(struct dye_gpu *const d, const float dt);

/* Draw over the whole current target. */
void dye_gpu_draw(const struct dye_gpu *const d);   /* colours unchanged */

#endif

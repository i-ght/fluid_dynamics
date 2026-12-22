#ifndef LAUBURU_H
#define LAUBURU_H

/* A lauburu of four taiji commas, after tao_lauburu_expand_anim.gif. It opens,
 * and then each dot becomes a vortex in the 2D solver. What is carried is not
 * colour but where each bit of water came from, so the picture stays sharp. */

#include <SDL3/SDL.h>

#include "fluid2d.h"

struct lauburu {
    struct fluid2d flow;
    struct vec2 *from, *next;   /* where the water here started, in cells */
    SDL_Texture *picture;
    float time;
};

bool lauburu_init(struct lauburu *const l, SDL_Renderer *const ren);
void lauburu_quit(struct lauburu *const l);

/* Start afresh, taking the flow's grids from `arena`. 0 on success. */
int lauburu_reset(struct lauburu *const l, struct arena *const arena);

void lauburu_step(struct lauburu *const l, const float dt);
void lauburu_draw(struct lauburu *const l, SDL_Renderer *const ren);

#endif

#ifndef FOAM_HEADER_H
#define FOAM_HEADER_H

/* Foam streaming between two rocks, seen from above: bubbles carried by the 2D
 * solver. */

#include <SDL3/SDL.h>

#include "fluid2d.h"

enum { FOAM_W = 320, FOAM_H = 180, FOAM_BUBBLES = 18000 };

struct foam_bubble {
    struct vec2 pos;        /* in grid cells */
    float radius;           /* in grid cells */
    int kind;               /* 0: white, 1: dark and glassy */
};

struct foam {
    struct fluid2d flow;
    struct foam_bubble bubble[FOAM_BUBBLES];
    Uint64 random;
    float time;
    SDL_Texture *bed, *sprites;
    SDL_Vertex vertex[4 * FOAM_BUBBLES];
    int index[6 * FOAM_BUBBLES];
};

/* Paint the river bed and the bubble pictures. */
bool foam_init(struct foam *const s, SDL_Renderer *const ren);
void foam_quit(struct foam *const s);

/* Start afresh, taking the flow's grids from `arena`. 0 on success. */
int foam_reset(struct foam *const s, struct arena *const arena);

void foam_step(struct foam *const s, const float dt);

/* `scale` is pixels per grid cell. */
void foam_draw(struct foam *const s, SDL_Renderer *const ren, const float scale);

#endif

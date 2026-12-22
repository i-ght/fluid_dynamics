#ifndef WATER_H
#define WATER_H

/* Ripples on a shallow pool, carried along by a fluid2d flow and drawn from
 * above. The ripple grid is `scale` times finer than the flow grid. */

#include <stdbool.h>
#include <stdint.h>

#include "fluid2d.h"

enum { WATER_MAX_WHIRLPOOLS = 4 };

struct water_whirlpool {
    float x, y, radius;    /* flow coordinates */
    float spin;            /* radians per second; the sign gives the direction */

    /* A smooth dimple casting a round shadow, in place of the spiral funnel. */
    bool smooth;
    float strength;        /* 0..1, smooth dimples only */
};

struct water {
    int w, h, scale;
    float *height, *prev, *next;   /* w*h: now, a step ago, scratch */
    float *surface;                /* w*h: ripples plus vortex dimples */
    float *prev_next;              /* w*h: scratch for carrying prev */
    struct vec2 *vel;              /* w*h: the flow, on the ripple grid */
    float *gx, *gy, *lap;          /* w*h: slope and curvature of `surface` */
    float *eye, *foam;             /* w*h: 0..1, darkness and white water */
    struct water_whirlpool pools[WATER_MAX_WHIRLPOOLS];
    int npools;
    float time;
    bool calm;                     /* no dimpling from the flow's own spin */
    float *dye;                    /* w*h: 0..1, the drawn underwater tube */
    bool link;                     /* join pools[0] and pools[1] with it */
    struct vec2 bend;              /* control point of the tube, flow coords */
};

/* Takes its grids from `arena`, which must outlive them. Returns 0 on success,
 * or -1 on a bad size or a full arena, leaving the arena as it was. */
int  water_init(struct water *const s, struct arena *const arena,
                const struct fluid2d *const flow, const int scale);

/* Add a visible whirlpool: a funnel with spiral streaks. It is drawn on top of
 * the ripples and does not change the flow. Ignored once the list is full. */
void water_add_whirlpool(struct water *const s,
                         const struct water_whirlpool pool);

/* Push a round bump (negative amount: hollow) into the surface at flow
 * coordinates (x, y). */
void water_drop(struct water *const s, const float x, const float y,
                const float radius, const float amount);

/* Carry the ripples with the flow and let them spread. */
void water_step(struct water *const s, const struct fluid2d *const flow,
                const float dt);

/* Lay out what a shader needs as an RGBA float image of 2w by h texels,
 * `pitch` bytes per row: gx, gy, lap, eye on the left; foam, tube on the right. */
void water_pack(const struct water *const s, float *const rgba, const int pitch);

/* Draw into an RGBA8 image of out_w by out_h pixels, `pitch` bytes per row. */
void water_render(const struct water *const s, uint8_t *const rgba,
                  const int pitch, const int out_w, const int out_h);

#endif

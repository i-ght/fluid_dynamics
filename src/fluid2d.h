#ifndef FLUID2D_H
#define FLUID2D_H

#include "arena.h"

/* 2D incompressible flow, after https://www.karlsims.com/fluid-flow.html
 * Units are grid cells and seconds. The box is closed: outside is zero. For an
 * open stream, set `through` and `vel` holds only the difference from it. */

struct vec2 { float x, y; };
struct rgb  { float r, g, b; };

enum { FLUID2D_MAX_LEVELS = 16 };

/* One half-resolution grid of the multigrid solver. */
struct fluid2d_level {
    int w, h;
    struct vec2 *vel, *vel_tmp, *vel_orig;
};

struct fluid2d {
    int w, h;
    struct vec2 *vel, *vel_tmp;   /* w*h, row-major */
    struct vec2 through;   /* a uniform stream passing through the box */
    int dye_w, dye_h, dye_scale;  /* dye is dye_scale times finer */
    struct rgb *dye, *dye_tmp;    /* dye_w*dye_h, row-major */
    int levels;            /* number of coarse grids in use */
    struct fluid2d_level coarse[FLUID2D_MAX_LEVELS];
};

/* Takes its grids from `arena`, which must outlive them. Returns 0 on success,
 * or -1 on a bad size or a full arena, leaving the arena as it was. */
int  fluid2d_init(struct fluid2d *const f, struct arena *const arena,
                  const int w, const int h, const int dye_scale);

/* Blend velocity and add dye in a soft disc centred on (x, y). */
void fluid2d_splat(struct fluid2d *const f, const float x, const float y,
                   const float radius, const struct vec2 vel, const struct rgb dye);

/* Advect velocity, then remove divergence. `iterations` is the number of
 * smoothing passes on each grid level, before and after recursing. The dye is
 * carried separately. */
void fluid2d_step_velocity(struct fluid2d *const f, const float dt,
                           const int iterations);

/* Vorticity confinement: give back some of the spin that advection smears
 * away. Call before a step; strength around 4 suits this demo. */
void fluid2d_confine(struct fluid2d *const f, const float strength,
                     const float dt);

/* Anticlockwise-positive spin (on a y-up view) at an interior cell. */
float fluid2d_curl(const struct fluid2d *const f, const int i, const int j);

/* Carry the dye through the current velocity field, leaving the field as it is. */
void fluid2d_advect_dye(struct fluid2d *const f, const float dt);

/* Bilinear velocity at (x, y), clamped to the grid. */
struct vec2 fluid2d_velocity_at(const struct fluid2d *const f,
                                const float x, const float y);

#endif

#ifndef FLUID2D_H
#define FLUID2D_H

/* 2D incompressible flow, after https://www.karlsims.com/fluid-flow.html
 * Units are grid cells and seconds. The box is closed: outside is zero. */

struct vec2 { float x, y; };
struct rgb  { float r, g, b; };

struct fluid2d {
    int w, h;
    struct vec2 *vel, *vel_tmp;   /* w*h, row-major */
    struct rgb *dye, *dye_tmp;    /* w*h, row-major */
};

/* Returns 0 on success, -1 on bad size or out of memory. */
int  fluid2d_init(struct fluid2d *const f, const int w, const int h);
void fluid2d_free(struct fluid2d *const f);

/* Blend velocity and add dye in a soft disc centred on (x, y). */
void fluid2d_splat(struct fluid2d *const f, const float x, const float y,
                   const float radius, const struct vec2 vel, const struct rgb dye);

/* Advect velocity, remove divergence, then advect dye. */
void fluid2d_step(struct fluid2d *const f, const float dt, const int iterations);

#endif

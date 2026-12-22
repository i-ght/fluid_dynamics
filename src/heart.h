#ifndef HEART_H
#define HEART_H

/* A flat sea that something presses down and twists once a second, after
 * grailheartspin.gif. The beat spreads as two waves, one of height and one of
 * twist. Both are the same all round, so they are solved along one radius. */

#include <SDL3/SDL.h>

enum { HEART_CELLS = 420 };

struct heart {
    /* By distance from the middle: now, and the rate of change. */
    float height[HEART_CELLS], rise[HEART_CELLS];
    float round[HEART_CELLS], turn[HEART_CELLS];   /* displacement the way round */
    float since;            /* seconds since the last beat began */

    /* The forces: how hard it presses and twists, as multiples of the usual
     * (a negative twist turns the other way), and beats a minute. */
    float press, twist, bpm;

    /* When `folding`, the beats gather the sea up into the shape of a heart:
     * `fold` goes from 0, flat, to 1. */
    bool folding;
    float fold;
};

/* The usual forces. */
void heart_defaults(struct heart *const h);

/* A flat sea again, under the same forces. Set those first. */
void heart_reset(struct heart *const h);
void heart_step(struct heart *const h, const float dt);
/* `yaw` and `pitch` are in radians, pitch looking down; `distance` is as a
 * multiple of the usual. */
void heart_draw(const struct heart *const h, SDL_Renderer *const ren,
                const float width, const float height, const float yaw,
                const float pitch, const float distance);

#endif

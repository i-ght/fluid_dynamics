/* fluid_dynamics [name]: runs the named simulation, or the demo. */
#include <stdio.h>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "sims.h"

int main(const int argc, char **const argv)
{
    const char *const name = argc > 1 ? argv[1] : "demo";

    if (argc <= 2) {
        if (!SDL_strcmp(name, "demo"))
            return demo_run(argv);
        if (!SDL_strcmp(name, "real-water"))
            return real_water_run();
        if (!SDL_strcmp(name, "hopf"))
            return hopf_run();
        if (!SDL_strcmp(name, "klein"))
            return klein_run();
        if (!SDL_strcmp(name, "spring"))
            return spring_run();
        if (!SDL_strcmp(name, "cone"))
            return cone_run();
        if (!SDL_strcmp(name, "waterfall"))
            return waterfall_run();
    }
    fprintf(stderr, "usage: %s [demo | real-water | hopf | klein | spring | cone | waterfall]\n"
                    "  demo        nine scenes, keys 1-9 (the default)\n"
                    "  real-water  a beat that spins a pool into a funnel\n"
                    "  hopf        water through the Hopf fibration\n"
                    "  klein       water round a Klein bottle\n"
                    "  spring      a spring on a pinched torus\n"
                    "  cone        a funnel that fills, flips and throws water\n"
                    "  waterfall   a river over a cliff into a pool\n", argv[0]);
    return 2;
}

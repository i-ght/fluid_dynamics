# fluid_dynamics

Water animations in C and SDL3.

## Build and run

Needs gcc (with OpenMP), SDL3 and glslc.

```sh
./build.sh
./bin/fluid_dynamics [demo | real-water | hopf | klein | spring | cone | waterfall]
```

| Name | What it shows |
|------|---------------|
| `demo` (default) | nine scenes, keys 1–9 |
| `real-water` | a beat that spins a pool until a funnel opens |
| `hopf` | water through the Hopf fibration |
| `klein` | water round a Klein bottle |
| `spring` | a spring on a pinched torus |
| `cone` | water poured into a funnel that turns inside out and throws it |
| `waterfall` | a waterfall freezing by night and thawing by day |

`heart.html` is the heartbeat sea (scene 9) for a browser.

## Keys

Everywhere: Esc quits, Space pauses. Drag orbits and the wheel zooms in the 3D views.

- **demo:** 1 checker, 2 particles, 3 jets, 4 pool, 5 plate, 6 whirlpool,
  7 foam, 8 lauburu, 9 heartbeat sea. R restarts, F hides the frame rate,
  Up/Down speed.
  - whirlpool: V top view, C pipe, U underwater, T ride
  - heartbeat: V top view, Q/A press, W/S twist, E/D beat rate, X defaults,
    H heart shape
- **real-water:** Q/A press, W/S twist, `[` `]` funnel threshold, R still water
- **hopf:** Up/Down speed, G ribbons
- **klein, spring:** Up/Down speed
- **cone:** Up/Down speed
- **waterfall:** Q/A more or less water, Left/Right hour, Up/Down speed

## How real is it?

The demo's scenes 1–5 use Karl Sims' 2D method. Most of the rest follow simple
formulas or are modelled for looks; each source file says what it leaves out.

## References

- https://www.karlsims.com/fluid-flow.html
- https://physics.weber.edu/schroeder/software/demos/FluidDynamics.html

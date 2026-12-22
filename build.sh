#!/bin/sh
set -e
mkdir -p bin/
glslc -O -mfmt=num src/water.frag -o bin/water.frag.inc
glslc -O -mfmt=num src/dye.frag -o bin/dye.frag.inc
glslc -O -mfmt=num src/show.frag -o bin/show.frag.inc
glslc -O -mfmt=num src/whirlpool.frag -o bin/whirlpool.frag.inc
gcc -std=c17 -O3 -march=native -ffast-math -fopenmp -Wall -Wextra src/main.c src/code.c src/fluid2d.c src/water.c src/water_gpu.c src/dye_gpu.c src/foam.c src/heart.c src/lauburu.c src/whirlpool.c src/real_water.c src/hopf.c src/klein.c src/spring.c src/cone.c src/waterfall.c -Ibin -o bin/fluid_dynamics \
    $(pkg-config --cflags --libs sdl3) -lm

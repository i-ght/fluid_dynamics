#!/bin/sh
set -e
mkdir -p bin/
gcc -std=c17 -O3 -Wall -Wextra src/code.c src/fluid2d.c -o bin/fluid_dynamics \
    $(pkg-config --cflags --libs sdl3) -lm

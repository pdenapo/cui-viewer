#!/bin/sh
cmake -S . -B build_sdl2 -DCMAKE_BUILD_TYPE=MinSizeRel -DCUI_PLATFORM=sdl2
cmake --build build_sdl2 -j 2
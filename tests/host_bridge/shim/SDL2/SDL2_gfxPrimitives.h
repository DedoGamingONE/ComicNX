/* Compile-only host stand-in for SDL2_gfxPrimitives.h (tests/host_bridge).
 * Pulled in by Plutonium's pu/sdl2/sdl2_Types.hpp include chain; NO symbol
 * from this header is referenced by the files the bridge harness compiles
 * (sdl2_CustomTtf.c, ttf_Font.cpp). Kept so the real Plutonium headers
 * compile verbatim on a host without the SDL2_gfx package.
 */
#ifndef COMICNX_HOST_BRIDGE_SDL2_GFX_H
#define COMICNX_HOST_BRIDGE_SDL2_GFX_H
#include <SDL2/SDL.h>
#endif

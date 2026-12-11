/* Compile-only host stand-in for SDL_mixer.h (tests/host_bridge).
 * Pulled in by Plutonium's pu/sdl2/sdl2_Types.hpp include chain; NO symbol
 * from this header is referenced by the files the bridge harness compiles.
 */
#ifndef COMICNX_HOST_BRIDGE_SDL_MIXER_H
#define COMICNX_HOST_BRIDGE_SDL_MIXER_H
#include <SDL2/SDL.h>
#endif

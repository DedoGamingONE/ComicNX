/* Compile-only host stand-in for SDL_image.h (tests/host_bridge).
 * Pulled in by Plutonium's pu/sdl2/sdl2_Types.hpp include chain. The bridge
 * harness does not link libSDL2_image; the only symbols referenced from this
 * header by the parsed headers are the IMG_INIT_* flags
 * (render_Renderer.hpp's ImgAllFlags constant). Values match SDL_image.h.
 */
#ifndef COMICNX_HOST_BRIDGE_SDL_IMAGE_H
#define COMICNX_HOST_BRIDGE_SDL_IMAGE_H
#include <SDL2/SDL.h>
#define IMG_INIT_JPG  0x00000001
#define IMG_INIT_PNG  0x00000002
#define IMG_INIT_TIF  0x00000004
#define IMG_INIT_WEBP 0x00000008
#define IMG_INIT_JXL  0x00000010
#define IMG_INIT_AVIF 0x00000020
#endif

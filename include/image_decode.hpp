#pragma once
#include <string>
#include <SDL2/SDL.h>

namespace imageworker {
    struct Decoded { int token; SDL_Surface *surface; };
    void init();
    void shutdown();
    bool request(const std::string &path, int token);
    bool poll(Decoded &out);
    bool affinityEstablished();
}

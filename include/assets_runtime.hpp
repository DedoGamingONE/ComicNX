#pragma once

#include <string>
#include <pu/Plutonium>

namespace assets_runtime {

// Resolves and caches one image slot for the session. SD overrides are
// loaded before the owner-brand ROMFS fallback; absent assets return null.
pu::sdl2::Texture image(const std::string &slot);

} // namespace assets_runtime

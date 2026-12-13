#pragma once

#include <map>
#include <string>
#include <vector>

namespace assets {

struct Manifest {
    bool valid = false;
    std::map<std::string, std::string> entries;
    std::vector<std::string> warnings;
};

bool isKnownSlot(const std::string &id);
// Owner-brand ROMFS fallbacks only. SD-only slots return an empty string.
std::string embeddedFallbackPath(const std::string &id);
// Returns a normalized, relative POSIX path, or an empty string on rejection.
std::string normalizeAssetPath(const std::string &path);
Manifest parseManifest(const std::string &json);

} // namespace assets

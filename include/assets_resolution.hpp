#pragma once
#include "assets_manifest.hpp"
#include <string>

namespace assets {
enum class ResolutionState { Missing, Decoded, Undecodable, NoEntry };
template <typename Exists, typename Decode>
ResolutionState resolveImage(const Manifest &manifest, const std::string &slot,
                             const std::string &root, Exists exists, Decode decode,
                             std::string &resolvedPath) {
    resolvedPath.clear();
    if(!isKnownSlot(slot)) return ResolutionState::NoEntry;
    const auto entry = manifest.entries.find(slot);
    if(entry != manifest.entries.end()) {
        const std::string path = root + entry->second;
        if(!exists(path)) return ResolutionState::Missing;
        if(decode(path)) { resolvedPath = path; return ResolutionState::Decoded; }
        return ResolutionState::Undecodable;
    }
    const std::string fallback = embeddedFallbackPath(slot);
    if(fallback.empty()) return ResolutionState::NoEntry;
    if(!exists(fallback)) return ResolutionState::Missing;
    if(decode(fallback)) { resolvedPath = fallback; return ResolutionState::Decoded; }
    return ResolutionState::Undecodable;
}
}

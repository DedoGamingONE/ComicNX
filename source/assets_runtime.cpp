#include "assets_runtime.hpp"

#include "assets_manifest.hpp"
#include "assets_resolution.hpp"
#include "comicnx.hpp"
#include "fs.hpp"

#include <cstdio>
#include <map>
#include <set>
#include <string>

namespace assets_runtime {
namespace {

const char kAssetsRoot[] = "sdmc:/switch/ComicNX/assets/";
const char kManifestPath[] = "sdmc:/switch/ComicNX/assets/manifest.json";
const size_t kManifestLimit = 128 * 1024;

bool manifestLoaded = false;
assets::Manifest manifest;
std::map<std::string, pu::sdl2::Texture> imageCache;
std::set<std::string> attempted;

void loadManifest() {
    if(manifestLoaded) return;
    manifestLoaded = true;
    if(!fs::fileExists(kManifestPath)) return;

    FILE *file = std::fopen(kManifestPath, "rb");
    if(file == nullptr) {
        PRINTF("WARN: asset manifest could not be opened\n");
        return;
    }
    if(std::fseek(file, 0, SEEK_END) != 0) {
        std::fclose(file);
        PRINTF("WARN: asset manifest could not be sized\n");
        return;
    }
    const long size = std::ftell(file);
    if(size < 0 || (size_t)size > kManifestLimit || std::fseek(file, 0, SEEK_SET) != 0) {
        std::fclose(file);
        PRINTF("WARN: asset manifest exceeds the read limit or could not be rewound\n");
        return;
    }

    std::string bytes((size_t)size, '\0');
    const size_t read = bytes.empty() ? 0 : std::fread(&bytes[0], 1, bytes.size(), file);
    const bool readOk = read == bytes.size() && std::ferror(file) == 0;
    std::fclose(file);
    if(!readOk) {
        PRINTF("WARN: asset manifest read failed\n");
        return;
    }

    manifest = assets::parseManifest(bytes);
    if(!manifest.valid) {
        if(manifest.warnings.empty()) PRINTF("WARN: asset manifest ignored\n");
        for(const std::string &warning : manifest.warnings)
            PRINTF("WARN: asset manifest: %s\n", warning.c_str());
        return;
    }
    for(const std::string &warning : manifest.warnings)
        PRINTF("WARN: asset manifest: %s\n", warning.c_str());
}

pu::sdl2::Texture tryImage(const std::string &path) {
    if(path.empty() || !fs::fileExists(path)) return nullptr;
    return pu::ui::render::LoadImageFromFile(path);
}

} // namespace

pu::sdl2::Texture image(const std::string &slot) {
    if(!assets::isKnownSlot(slot)) return nullptr;
    auto cached = imageCache.find(slot);
    if(cached != imageCache.end()) return cached->second;
    if(attempted.count(slot) != 0) return nullptr;
    attempted.insert(slot);

    loadManifest();
    std::string resolvedPath;
    const bool sdEntryPresent = manifest.entries.count(slot) != 0;
    const assets::ResolutionState state = assets::resolveImage(
        manifest, slot, kAssetsRoot,
        [](const std::string &path) { return fs::fileExists(path); },
        [](const std::string &path) { return pu::ui::render::LoadImageFromFile(path) != nullptr; },
        resolvedPath);
    if(state == assets::ResolutionState::Decoded) {
        pu::sdl2::Texture texture = tryImage(resolvedPath);
        if(texture != nullptr) {
            imageCache.emplace(slot, texture);
            return texture;
        }
    }
    if(sdEntryPresent && state == assets::ResolutionState::Missing)
        PRINTF("WARN: asset slot %s file missing for this session\n", slot.c_str());
    else if(sdEntryPresent && state == assets::ResolutionState::Undecodable)
        PRINTF("WARN: asset slot %s failed to decode; using fallback\n", slot.c_str());
    imageCache.emplace(slot, nullptr);
    return nullptr;
}

} // namespace assets_runtime

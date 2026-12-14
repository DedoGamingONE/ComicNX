#include "assets_manifest.hpp"
#include "assets_resolution.hpp"
#include "easter_egg_triggers.hpp"

#include <cstdio>
#include <fstream>
#include <string>
#include <vector>
#include <sys/stat.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#include "stb_image.h"

static int failures = 0;
#define CHECK(c) do { if(!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while(0)

int main() {
    const std::string root = ".test_easter_behavior";
    mkdir(root.c_str());
    const std::string png = root + "/valid.png";
    const unsigned char pngBytes[] = {
        0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a,
        0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
        0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
        0x08, 0x04, 0x00, 0x00, 0x00, 0xb5, 0x1c, 0x0c, 0x02,
        0x00, 0x00, 0x00, 0x0b, 0x49, 0x44, 0x41, 0x54,
        0x78, 0x9c, 0x63, 0x60, 0x60, 0x00, 0x00, 0x00,
        0x03, 0x00, 0x01, 0x2b, 0x09, 0x4d, 0x84, 0x00,
        0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae,
        0x42, 0x60, 0x82
    };
    { std::ofstream f(png, std::ios::binary); f.write((const char*)pngBytes, sizeof(pngBytes)); }
    { std::ofstream f(root + "/broken.png", std::ios::binary); f << "not an image"; }
    const std::string manifestText = std::string("{\"schema_version\":1,\"entries\":[") +
        "{\"id\":\"easter_studio_shigeki\",\"path\":\"valid.png\"},"+
        "{\"id\":\"easter_photo_1\",\"path\":\"absent.png\"},"+
        "{\"id\":\"easter_photo_2\",\"path\":\"broken.png\"}]}";
    { std::ofstream f(root + "/manifest.json"); f << manifestText; }
    std::ifstream mf(root + "/manifest.json");
    const std::string json((std::istreambuf_iterator<char>(mf)), std::istreambuf_iterator<char>());
    const assets::Manifest m = assets::parseManifest(json);
    CHECK(m.valid);
    CHECK(m.entries.at("easter_studio_shigeki") == "valid.png");
    CHECK(m.entries.at("easter_photo_1") == "absent.png");
    CHECK(m.entries.at("easter_photo_2") == "broken.png");
    CHECK(assets::embeddedFallbackPath("easter_studio_shigeki").empty());
    CHECK(assets::embeddedFallbackPath("easter_photo_1").empty());
    CHECK(assets::embeddedFallbackPath("easter_photo_2").empty());

    auto exists = [&](const std::string &path) { std::ifstream f(path.c_str(), std::ios::binary); return f.good(); };
    int decodedWidth = 0, decodedHeight = 0, decodedChannels = 0;
    auto decodes = [&](const std::string &path) {
        std::ifstream f(path.c_str(), std::ios::binary);
        std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if(bytes.empty()) return false;
        int width = 0, height = 0, channels = 0;
        stbi_uc *pixels = stbi_load_from_memory(bytes.data(), (int)bytes.size(), &width, &height, &channels, 0);
        if(pixels == nullptr) return false;
        decodedWidth = width; decodedHeight = height; decodedChannels = channels;
        stbi_image_free(pixels);
        return true;
    };
    std::string resolved;
    CHECK(assets::resolveImage(m, "easter_studio_shigeki", root + "/", exists, decodes, resolved) == assets::ResolutionState::Decoded);
    CHECK(resolved == png);
    CHECK(decodedWidth == 1 && decodedHeight == 1 && decodedChannels == 2);
    CHECK(assets::resolveImage(m, "easter_photo_1", root + "/", exists, decodes, resolved) == assets::ResolutionState::Missing);
    CHECK(resolved.empty());
    CHECK(assets::resolveImage(m, "easter_photo_2", root + "/", exists, decodes, resolved) == assets::ResolutionState::Undecodable);
    CHECK(resolved.empty());

    CHECK(std::string(easteregg::revealSlot(easteregg::Reveal::Studio, 0)) == "easter_studio_shigeki");
    CHECK(std::string(easteregg::revealSlot(easteregg::Reveal::Photo, 1)) == "easter_photo_1");
    CHECK(std::string(easteregg::revealSlot(easteregg::Reveal::Photo, 2)) == "easter_photo_2");
    CHECK(easteregg::revealSlot(easteregg::Reveal::None, 1) == nullptr);
    CHECK(easteregg::revealSlot(easteregg::Reveal::Photo, 0) == nullptr);
    CHECK(std::string(easteregg::revealTitle(easteregg::Reveal::Studio)).size() > 0);
    CHECK(std::string(easteregg::revealCaption(easteregg::Reveal::Studio)).size() > 0);
    CHECK(std::string(easteregg::revealTitle(easteregg::Reveal::Photo)).size() > 0);
    CHECK(easteregg::revealCaption(easteregg::Reveal::Photo) != nullptr);
    CHECK(easteregg::bReturnsToCredits(easteregg::Reveal::Studio));
    CHECK(easteregg::bReturnsToCredits(easteregg::Reveal::Photo));
    CHECK(!easteregg::bReturnsToCredits(easteregg::Reveal::None));
    std::remove((root + "/manifest.json").c_str());
    std::remove(png.c_str()); std::remove((root + "/broken.png").c_str());
    std::remove(root.c_str());
    std::printf("easter_asset_behavior_test: %s\n", failures ? "FAILED" : "passed");
    return failures ? 1 : 0;
}

#include "assets_manifest.hpp"

#include <cstdio>
#include <string>

namespace {
int failures = 0;
int checks = 0;
void check(bool condition, const char *message) {
    ++checks;
    if(!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", message);
    }
}

void testValidManifestAndClosedSlots() {
    check(assets::embeddedFallbackPath("credits_splash") ==
          "romfs:/Studio Shigeki Promotional_Art_01.png", "hidden splash uses the owner-brand fallback");
    check(assets::embeddedFallbackPath("credits_splash_explicit") ==
          "romfs:/Zelda_AFK-nude_3840x2160.png", "explicit fallback is defined only for opt-in use");
    check(assets::embeddedFallbackPath("credits_watermark") == "romfs:/feature_02.png",
          "watermark uses the owner-brand fallback");
    check(assets::embeddedFallbackPath("credits_strip") == "romfs:/Patreon_banner.png",
          "credits strip uses the owner-brand fallback");
    check(assets::embeddedFallbackPath("hidden_reveal").empty() &&
          assets::embeddedFallbackPath("badge_anal_filter").empty(),
          "third-party SD-only slots have no embedded fallback");
    const auto parsed = assets::parseManifest(
        "{\"schema_version\":1,\"entries\":["
        "{\"id\":\"credits_splash\",\"path\":\"art/splash-owner.png\",\"note\":\"ok\"},"
        "{\"id\":\"hidden_reveal\",\"path\":\"reveal/cam.jpg\"},"
        "{\"id\":\"future_slot\",\"path\":\"future.png\"}]}"
    );
    check(parsed.valid, "schema v1 manifest parses");
    check(parsed.entries.size() == 2, "closed slot set ignores unknown ids");
    check(parsed.entries.at("credits_splash") == "art/splash-owner.png", "credits path is retained");
    check(parsed.entries.at("hidden_reveal") == "reveal/cam.jpg", "hidden reveal path is retained");
    check(!parsed.warnings.empty(), "unknown slot emits a warning");
}

void testEasterSlotsAreClosedAllowlistEntries() {
    const auto parsed = assets::parseManifest(
        "{\"schema_version\":1,\"entries\":["
        "{\"id\":\"easter_studio_shigeki\",\"path\":\"art/studio.png\"},"
        "{\"id\":\"easter_photo_1\",\"path\":\"private/one.jpeg\"},"
        "{\"id\":\"easter_photo_2\",\"path\":\"private/two.jpeg\"},"
        "{\"id\":\"easter_unapproved\",\"path\":\"art/unknown.png\"}]}"
    );
    check(parsed.valid, "schema v1 easter slots parse");
    check(parsed.entries.size() == 3, "only the three approved easter slots are retained");
    check(parsed.entries.at("easter_studio_shigeki") == "art/studio.png",
          "Studio Shigeki SD path is retained");
    check(parsed.entries.at("easter_photo_1") == "private/one.jpeg",
          "first photo SD path is retained");
    check(parsed.entries.at("easter_photo_2") == "private/two.jpeg",
          "second photo SD path is retained");
    check(assets::embeddedFallbackPath("easter_studio_shigeki").empty() &&
          assets::embeddedFallbackPath("easter_photo_1").empty() &&
          assets::embeddedFallbackPath("easter_photo_2").empty(),
          "easter slots have no embedded fallback");
    check(parsed.warnings.size() == 1, "unapproved easter slot is rejected with a warning");
}

void testOptionalEntriesAndUnknownMembers() {
    const auto parsed = assets::parseManifest("{\"schema_version\":1,\"future\":true}");
    check(parsed.valid, "entries is optional");
    check(parsed.entries.empty(), "missing entries produces no overrides");
    check(parsed.warnings.size() == 1, "unknown top-level member produces one warning");

    const auto nested = assets::parseManifest(
        "{\"schema_version\":1,\"entries\":["
        "{\"id\":\"credits_strip\",\"path\":\"strip.webp\",\"future_entry\":1}]}"
    );
    check(nested.valid, "unknown entry member does not reject manifest");
    check(nested.warnings.size() == 1, "unknown entry member produces one warning");
}

void testWholeManifestFailures() {
    for(const std::string json : {"", "{bad", "[]", "{}", "{\"schema_version\":2}",
                                   "{\"schema_version\":\"1\"}",
                                   "{\"schema_version\":1,\"entries\":{}}"}) {
        const auto parsed = assets::parseManifest(json);
        check(!parsed.valid, "malformed or unsupported manifest is ignored as a whole");
        check(parsed.entries.empty(), "failed manifest applies no partial entries");
    }
}

void testPathValidationAndNormalization() {
    check(assets::normalizeAssetPath("art/sub-dir/credit-1.webp") == "art/sub-dir/credit-1.webp",
          "nested lower-case webp path accepted");
    check(assets::normalizeAssetPath("art/space name.png") == "art/space name.png",
          "interior spaces are allowed");
    check(assets::normalizeAssetPath("art/./credit.png") == "art/credit.png",
          "dot segments normalize lexically");
    for(const std::string path : {"../evil.png", "art/../evil.png", "/abs.png", "sdmc:/x.png",
                                  "romfs:/x.png", "C:/x.png", "a\\b.png", " x.png", "x.png ",
                                  "x.tif", "x.PDF", "x.PNG", "x?.png",
                                  "x.png/", "", "./../x.png"}) {
        check(assets::normalizeAssetPath(path).empty(), "unsafe or unsupported asset path rejected");
    }
    const std::string controlPath("x\n.png");
    check(assets::normalizeAssetPath(controlPath).empty(), "control characters are rejected");
}

void testFirstDuplicateWinsEvenWhenInvalid() {
    const auto parsed = assets::parseManifest(
        "{\"schema_version\":1,\"entries\":["
        "{\"id\":\"credits_splash\",\"path\":\"../bad.png\"},"
        "{\"id\":\"credits_splash\",\"path\":\"good.png\"}]}"
    );
    check(parsed.valid, "duplicate manifest parses");
    check(parsed.entries.count("credits_splash") == 0,
          "invalid first duplicate reserves the slot and later entry cannot override it");
    check(parsed.warnings.size() >= 2, "invalid path and duplicate each warn");
}
}

int main() {
    testValidManifestAndClosedSlots();
    testEasterSlotsAreClosedAllowlistEntries();
    testOptionalEntriesAndUnknownMembers();
    testWholeManifestFailures();
    testPathValidationAndNormalization();
    testFirstDuplicateWinsEvenWhenInvalid();
    if(failures) {
        std::fprintf(stderr, "FAIL: %d/%d asset manifest checks failed\n", failures, checks);
        return 1;
    }
    std::printf("PASS: %d asset manifest checks\n", checks);
    return 0;
}

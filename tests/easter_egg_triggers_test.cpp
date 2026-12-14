#include "easter_egg_triggers.hpp"
#include "assets_manifest.hpp"
#include <cstdio>
#include <cstdlib>
using namespace std::chrono_literals;
static int failures = 0;
#define CHECK(x) do { if(!(x)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while(0)
int main() {
    using T = easteregg::CreditsChordTracker;
    const auto t = T::Clock::time_point{};
    T tracker;
    CHECK(tracker.update(t, false, false, false, true, true, false) == easteregg::CreditsTrigger::None);
    CHECK(tracker.update(t, true, true, true, false, false, false) == easteregg::CreditsTrigger::None);
    CHECK(tracker.update(t + 1000ms, true, true, true, false, false, false) == easteregg::CreditsTrigger::None);
    CHECK(tracker.update(t + 1001ms, true, false, false, false, false, false) == easteregg::CreditsTrigger::Studio);
    CHECK(tracker.update(t + 1100ms, true, false, false, false, false, false) == easteregg::CreditsTrigger::None);
    CHECK(tracker.update(t + 1200ms, true, true, true, false, false, false) == easteregg::CreditsTrigger::None);
    CHECK(tracker.update(t + 2201ms, true, false, false, false, false, false) == easteregg::CreditsTrigger::Studio);
    tracker.reset();
    // The list credits chord is consumed by MainLayout before CreditsLayout
    // receives input. Closing credits resets its tracker; held sticks cannot
    // generate a photo warning until a fresh full-duration chord is completed.
    CHECK(tracker.update(t, false, false, false, true, true, false) == easteregg::CreditsTrigger::None);
    CHECK(tracker.update(t + 1001ms, false, false, false, true, true, false) == easteregg::CreditsTrigger::None);
    CHECK(tracker.update(t + 1002ms, true, false, false, true, true, false) == easteregg::CreditsTrigger::None);
    CHECK(tracker.update(t + 2002ms, true, false, false, true, true, false) == easteregg::CreditsTrigger::None);
    CHECK(tracker.update(t + 2003ms, true, false, false, false, false, false) == easteregg::CreditsTrigger::PhotoWarning);
    CHECK(tracker.update(t + 2100ms, true, false, false, true, true, false) == easteregg::CreditsTrigger::None);
    CHECK(tracker.update(t + 2200ms, true, false, false, false, false, false) == easteregg::CreditsTrigger::None);
    CHECK(tracker.update(t + 2201ms, true, false, false, true, true, false) == easteregg::CreditsTrigger::None);
    CHECK(tracker.update(t + 3202ms, true, false, false, false, false, false) == easteregg::CreditsTrigger::PhotoWarning);
    CHECK(easteregg::exactPhotoSearch("anal milf tribadism"));
    CHECK(easteregg::exactPhotoSearch("ANAL MILF TRIBADISM"));
    CHECK(!easteregg::exactPhotoSearch("tag:anal milf tribadism"));
    CHECK(!easteregg::exactPhotoSearch("anal milf tribadism extra"));
    easteregg::OverscrollReveal bounce;
    CHECK(!bounce.update(true, true, 0));
    CHECK(bounce.update(true, true, 20));
    CHECK(!bounce.update(false, true, 20));
    CHECK(!bounce.update(true, false, 20));
    // Focused reveal-state coverage (design contract): each reveal route requests
    // only its own slot; a photo state without a valid choice stays degraded.
    CHECK(std::string(easteregg::revealSlot(easteregg::Reveal::Studio, 0)) == "easter_studio_shigeki");
    CHECK(std::string(easteregg::revealSlot(easteregg::Reveal::Photo, 1)) == "easter_photo_1");
    CHECK(std::string(easteregg::revealSlot(easteregg::Reveal::Photo, 2)) == "easter_photo_2");
    CHECK(easteregg::revealSlot(easteregg::Reveal::Photo, 0) == nullptr);
    CHECK(easteregg::revealSlot(easteregg::Reveal::None, 1) == nullptr);
    CHECK(std::string(easteregg::revealTitle(easteregg::Reveal::Studio)) == "Studio Shigeki");
    CHECK(std::string(easteregg::revealCaption(easteregg::Reveal::Studio)) == "SHIGEKI");
    CHECK(std::string(easteregg::revealTitle(easteregg::Reveal::Photo)) == "Hidden photo");
    CHECK(std::string(easteregg::revealCaption(easteregg::Reveal::Photo)).empty());
    CHECK(easteregg::bReturnsToCredits(easteregg::Reveal::Studio));
    CHECK(easteregg::bReturnsToCredits(easteregg::Reveal::Photo));
    CHECK(!easteregg::bReturnsToCredits(easteregg::Reveal::None));
    // Focused manifest/resolver coverage: the three new ids are accepted under the
    // closed allowlist, unknown ids are still rejected, and none of the three new
    // slots has an embedded fallback; the existing four fallbacks are unchanged.
    const auto parsed = assets::parseManifest(
        "{\"schema_version\":1,\"entries\":["
        "{\"id\":\"easter_studio_shigeki\",\"path\":\"art/studio-shigeki.png\",\"note\":\"owner art, SD only\"},"
        "{\"id\":\"easter_photo_1\",\"path\":\"private/photo-1.jpeg\",\"note\":\"sensitive owner image, SD only\"},"
        "{\"id\":\"easter_photo_2\",\"path\":\"private/photo-2.jpeg\",\"note\":\"sensitive owner image, SD only\"},"
        "{\"id\":\"future_slot\",\"path\":\"future.png\"}]}"
    );
    CHECK(parsed.valid);
    CHECK(parsed.entries.size() == 3);
    CHECK(parsed.entries.at("easter_studio_shigeki") == "art/studio-shigeki.png");
    CHECK(parsed.entries.at("easter_photo_1") == "private/photo-1.jpeg");
    CHECK(parsed.entries.at("easter_photo_2") == "private/photo-2.jpeg");
    CHECK(parsed.warnings.size() == 1);
    CHECK(assets::embeddedFallbackPath("easter_studio_shigeki").empty());
    CHECK(assets::embeddedFallbackPath("easter_photo_1").empty());
    CHECK(assets::embeddedFallbackPath("easter_photo_2").empty());
    CHECK(assets::embeddedFallbackPath("credits_splash") == "romfs:/Studio Shigeki Promotional_Art_01.png");
    CHECK(assets::embeddedFallbackPath("credits_splash_explicit") == "romfs:/Zelda_AFK-nude_3840x2160.png");
    CHECK(assets::embeddedFallbackPath("credits_watermark") == "romfs:/feature_02.png");
    CHECK(assets::embeddedFallbackPath("credits_strip") == "romfs:/Patreon_banner.png");
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}

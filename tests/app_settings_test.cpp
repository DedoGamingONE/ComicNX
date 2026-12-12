// Host unit tests for the pure settings store (source/app_settings.cpp).
//
// G4 (card t_509ca024): settings.json is the v2.0.0 settings file per the
// G0 design doc section 1.3 - a simple KV object with a pinned key set,
// default off, unknown keys surviving a load/commit round-trip untouched.
// This suite pins: the default document, the round-trip, unknown-key
// preservation, the corruption policy (load empty, never crash), the
// non-bool normalization path, and the dirty-flag semantics the device
// commit point relies on.
//
// Build & run (host toolchain, from the repo root):
//   g++ -std=c++17 -Wall -Wextra -I include -I tests/host_stub
//       tests/app_settings_test.cpp source/app_settings.cpp
//       -o build/app_settings_test
//   ./build/app_settings_test
//
// Exit code 0 = all checks passed.
#include "app_settings.hpp"

#include <cstdio>
#include <string>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond, ...) do { \
    g_checks++; \
    if (!(cond)) { g_failures++; printf("FAIL (%s:%d): ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

int main() {
    using appsettings::document;

    // ---- default document -------------------------------------------------
    {
        document d;
        CHECK(!d.hideAiGenerated(), "default: hide-AI is OFF (G0 section 3)");
        CHECK(!d.dirty(), "default: not dirty");
        CHECK(d.serialize() == "{\"hide_ai_generated\":false}",
              "default: serializes to the pinned default document (got %s)",
              d.serialize().c_str());
    }

    // ---- round-trip --------------------------------------------------------
    {
        document d;
        CHECK(d.load("{\"hide_ai_generated\":true}"), "load: valid object parses");
        CHECK(d.hideAiGenerated(), "load: true value reads back");
        CHECK(!d.dirty(), "load: fresh parse is not dirty");
        std::string once = d.serialize();
        document d2;
        CHECK(d2.load(once), "round-trip: serialize output reloads");
        CHECK(d2.hideAiGenerated(), "round-trip: value survives");
        CHECK(d2.serialize() == once, "round-trip: serialize is idempotent");
    }

    // ---- unknown keys survive the round-trip (G0 section 1.3) -------------
    {
        document d;
        CHECK(d.load("{\"hide_ai_generated\":true,\"future_key\":{\"a\":[1,2]}}"),
              "unknown-key: object with extra member parses");
        d.setHideAiGenerated(false);
        std::string out = d.serialize();
        CHECK(out.find("\"future_key\":{\"a\":[1,2]}") != std::string::npos,
              "unknown-key: extra member survives untouched (got %s)", out.c_str());
        CHECK(out.find("\"hide_ai_generated\":false") != std::string::npos,
              "unknown-key: pinned key updated alongside");
    }

    // ---- corruption policy: load empty, never crash ------------------------
    {
        const char *bad[] = {"{not json", "", "[1,2]", "\"str\"", "123", "null", "{", "{\"a\":}"};
        for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
            document d;
            d.setHideAiGenerated(true); // pre-dirty the document
            CHECK(!d.load(bad[i]), "corrupt (%s): load reports failure", bad[i]);
            CHECK(!d.hideAiGenerated(), "corrupt (%s): value reads the default (off)", bad[i]);
            CHECK(!d.dirty(), "corrupt (%s): failed load resets dirty", bad[i]);
            CHECK(d.serialize() == "{\"hide_ai_generated\":false}",
                  "corrupt (%s): document falls back to a valid default (got %s)",
                  bad[i], d.serialize().c_str());
        }
    }

    // ---- non-bool member: reads default, commit normalizes -----------------
    {
        document d;
        CHECK(d.load("{\"hide_ai_generated\":\"yes\"}"), "non-bool: valid object parses");
        CHECK(!d.hideAiGenerated(), "non-bool: reads the default (off)");
        d.setHideAiGenerated(false);
        CHECK(d.dirty(), "non-bool: normalizing write marks dirty");
        CHECK(d.serialize() == "{\"hide_ai_generated\":false}",
              "non-bool: commit normalizes to a bool (got %s)", d.serialize().c_str());
    }

    // ---- dirty semantics ----------------------------------------------------
    {
        document d;
        CHECK(!d.dirty(), "dirty: fresh document clean");
        d.setHideAiGenerated(false); // same as the stored default
        CHECK(!d.dirty(), "dirty: no-op write stays clean");
        d.setHideAiGenerated(true);
        CHECK(d.dirty(), "dirty: changed value marks dirty");
        d.setHideAiGenerated(true);
        CHECK(d.dirty(), "dirty: repeat write stays dirty (sticky until commit)");
        // a successful load resets the state entirely
        CHECK(d.load("{\"hide_ai_generated\":true}"), "dirty: reload parses");
        CHECK(!d.dirty(), "dirty: successful load resets dirty");
        CHECK(d.hideAiGenerated(), "dirty: reloaded value intact");
    }

    // ---- toggle round-trip (the device commit flow) -------------------------
    {
        document d;                       // startup: no file yet -> defaults
        d.setHideAiGenerated(true);       // user toggles hide-AI on
        std::string committed = d.serialize();
        document reload;                  // next launch reads it back
        CHECK(reload.load(committed), "toggle: committed bytes reload");
        CHECK(reload.hideAiGenerated(), "toggle: ON persists across the round-trip");
        reload.setHideAiGenerated(false); // user toggles it back off
        std::string committed2 = reload.serialize();
        document reload2;
        CHECK(reload2.load(committed2), "toggle: second commit reloads");
        CHECK(!reload2.hideAiGenerated(), "toggle: OFF persists across the round-trip");
    }

    printf("%s: %d checks, %d failures\n",
           g_failures == 0 ? "PASSED" : "FAILED", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
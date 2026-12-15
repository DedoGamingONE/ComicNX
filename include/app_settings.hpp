#pragma once

// G4 (hide-AI toggle, card t_509ca024): pure half of the settings store.
//
// The settings item is the v2.0.0 settings payload (G0 design doc section
// 1.3): a simple KV object with a pinned key set, default off:
//
//   { "hide_ai_generated": false, "english_only": false, "theme": "dark",
//     "verbose_phase_timing": false }
//
// It is the SINGLE item of the shared settings.json envelope (section 1.2:
// {"schema":1,"items":[...]}, owned end to end by the G1 persist layer);
// source/settings_store.cpp adapts envelope items to this document at load
// time and back at commit time. Unknown keys survive a load/commit
// round-trip untouched: the document keeps the parsed object and only ever
// touches its own pinned key.
//
// Corruption policy (G0 section 1.2): load() returns false on a parse
// error or a non-object document and leaves the document at its defaults
// (load EMPTY, never crash). The envelope-level corruption handling (the
// .bad backup of the corrupt original bytes before the next rewrite) is
// the shared persist layer's job - it owns the file - and the composed
// behavior is host-proven by tests/app_settings_test.cpp.
//
// Pure C++17 + vendored rapidjson, no libnx/swurl/Plutonium dependency:
// host-compilable and covered by tests/app_settings_test.cpp.

#include <memory>
#include <string>
#include "rapidjson/document.h"

namespace appsettings {

    // the pinned key set (G0 section 1.3 + v2.1.0 section 2.1)
    inline const char kHideAiGeneratedKey[] = "hide_ai_generated";
    inline const char kEnglishOnlyKey[] = "english_only";
    inline const char kThemeKey[] = "theme";
    inline const char kVerbosePhaseTimingKey[] = "verbose_phase_timing";
    inline const char kLeftHandedKey[] = "left_handed";

    class document {
        public:
            // the default document: boolean settings off and theme dark
            document();

            // Parses `bytes` as a JSON object and adopts it (unknown keys
            // included) when it parses cleanly; returns true. On a parse
            // error or a non-object document the document resets to its
            // defaults and false is returned (the caller then applies the
            // corruption policy: load empty, keep the original bytes for
            // the .bad backup before the next commit rewrite). Each load
            // builds a FRESH rapidjson document (no state reuse): the
            // in-place parse references _storage, which only this class
            // reassigns, and only together with a fresh document.
            bool load(const std::string &bytes);

            // Current document bytes (compact JSON), for the settings-store commit.
            std::string serialize() const;

            // Pinned-key access. A missing or non-bool member reads as the
            // default (false); the next commit normalizes it to a bool.
            bool hideAiGenerated() const;

            // Sets the pinned key. dirty becomes true when a commit is
            // owed: the value differs from the stored one, or the stored
            // member was missing/non-bool (normalization). Sticky: once
            // set, dirty stays set until a successful load() resets it.
            void setHideAiGenerated(bool value);

            // v2.1.0: the global English-only browse setting (default off).
            bool englishOnly() const;
            void setEnglishOnly(bool value);
            // v2.1.0 pinned settings. Invalid stored values normalize to
            // dark/false during load and mark the document dirty. The theme
            // string is deliberately independent of the device color type.
            std::string themeName() const;
            bool setTheme(const std::string &value);
            bool verbosePhaseTiming() const;
            void setVerbosePhaseTiming(bool value);
            bool leftHanded() const;
            void setLeftHanded(bool value);
            bool dirty() const { return _dirty; }

        private:
            void resetToDefaults();
            std::unique_ptr<rapidjson::Document> _doc;
            // owns the bytes the document's strings reference (rapidjson
            // parses in place); reassigned only by load(), which rebuilds
            // the document in the same step, so no reference dangles.
            std::string _storage;
            bool _dirty = false;
    };
}
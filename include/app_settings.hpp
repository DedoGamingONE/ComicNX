#pragma once

// G4 (hide-AI toggle, card t_509ca024): pure half of the settings store.
//
// settings.json is the v2.0.0 settings file (G0 design doc section 1.3):
// a simple KV object with a pinned key set, default off:
//
//   { "hide_ai_generated": false }
//
// Unknown keys survive a load/commit round-trip untouched: the document
// keeps the parsed object and only ever touches its own pinned key. This
// is the G4-local implementation of the store G0 assigns to G4 (the
// section 1.2 table lists G4 as writer AND reader of settings.json); when
// the G1 shared storage layer (persist::commit) lands it subsumes this
// module - the device-side read/write half lives in source/settings_store.
// cpp and is the documented swap point.
//
// Corruption policy (G0 section 1.2, shared-layer rules applied here):
// load() returns false on a parse error or a non-object document and
// leaves the document at its defaults (load EMPTY, never crash); keeping
// the corrupt original bytes as a .bad backup before the next commit
// rewrite is the device half's job (it owns the file).
//
// Pure C++17 + vendored rapidjson, no libnx/swurl/Plutonium dependency:
// host-compilable and covered by tests/app_settings_test.cpp.

#include <memory>
#include <string>
#include "rapidjson/document.h"

namespace appsettings {

    // the pinned key set (G0 section 1.3)
    inline const char kHideAiGeneratedKey[] = "hide_ai_generated";

    class document {
        public:
            // the default document: every pinned key at its default (off)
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

            // Current document bytes (compact JSON), for the atomic commit.
            std::string serialize() const;

            // Pinned-key access. A missing or non-bool member reads as the
            // default (false); the next commit normalizes it to a bool.
            bool hideAiGenerated() const;

            // Sets the pinned key. dirty becomes true when a commit is
            // owed: the value differs from the stored one, or the stored
            // member was missing/non-bool (normalization). Sticky: once
            // set, dirty stays set until a successful load() resets it.
            void setHideAiGenerated(bool value);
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
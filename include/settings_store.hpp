#pragma once

// G4 (hide-AI toggle, card t_509ca024): device half of the settings store.
//
// The pure document logic (parse, pinned keys, default off, dirty flag)
// lives in app_settings.hpp and is host-tested; the FILE is owned by the
// shared G1 persistence layer (persist::loadStore/commitStore - G0 design
// doc sections 1.1-1.3): settings.json is the common
// {"schema":1,"items":[...]} envelope and the settings KV object
// ({"hide_ai_generated":false,"english_only":false,"theme":"dark",
//  "verbose_phase_timing":false}, unknown keys preserved) is that store's
// single item. This module is the adapter between the two: it adopts
// envelope items into the document at load time and hands the document
// back as the single item at commit time. The corruption policy (the .bad
// backup of a corrupt original, the recoverable tmp+rename replacement, the failure
// semantics) is the SHARED one - proven on the host by tests/persist_test
// .cpp and composed with the document by tests/app_settings_test.cpp.
//
// THREADING INVARIANT: UI-thread only. load() runs once from main's init()
// before the netq worker starts; option setters run from the options dialog
// on the UI thread. Workers never read the store: MainLayout copies the
// values into each listingRequest, and the job carries the flags to the
// adapter, so no worker thread touches the document.

#include <string>
#include "app_settings.hpp"

namespace settingsstore {

    // Reads settings.json through the shared persist layer (call once at
    // startup). A missing file leaves the default document (every pinned
    // key off, nothing to commit yet); a corrupt file loads EMPTY and its
    // bytes are kept as a <file>.bad.<n> backup before the next commit
    // rewrite (G0 section 1.2, the shared corruption policy).
    void load();

    // Current persisted value of hide_ai_generated (default off).
    bool hideAiGenerated();

    // Current persisted value of english_only (default off).
    bool englishOnly();
    bool leftHanded();
    void setLeftHanded(bool value);
    // Theme choice is one of dark/light/accent. Returns true only after its
    // write-through commit succeeds; on failure the in-memory choice rolls back.
    std::string themeName();
    bool setTheme(const std::string &name);

    // Verbose phase timing applies immediately to status assembly.
    bool verbosePhaseTiming();
    void setVerbosePhaseTiming(bool value);

    // Sets hide_ai_generated and commits write-through when the document
    // is dirty (value changed or a non-bool member normalized). The commit
    // is the shared recoverable tmp+rename path (persist::commitStore); a
    // failed commit is logged, never fatal - persist preserves the previous
    // bytes at the target or under its recovery name, while the in-memory
    // value still applies for this session.
    void setHideAiGenerated(bool value);

    // Sets english_only and commits write-through through the shared store.
    // A failed commit is logged, never fatal; the value applies this session.
    void setEnglishOnly(bool value);

}
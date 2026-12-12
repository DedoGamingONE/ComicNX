#pragma once

// G4 (hide-AI toggle, card t_509ca024): device half of the settings store.
//
// The pure document logic (parse, pinned keys, default off, dirty flag,
// corruption policy shape) lives in app_settings.hpp and is host-tested;
// this module owns the FILE: sdmc:/switch/ComicNX/settings.json (G0 design
// doc section 1.3), the .bad backup of a corrupt document, and the atomic
// tmp+rename commit. It is the documented swap point for the G1 shared
// storage layer (persist::commit): when that lands, the file mechanics
// move there and this module's callers keep the same three entry points.
//
// THREADING INVARIANT: UI-thread only. load() runs once from main's init()
// before the netq worker starts; setHideAiGenerated() runs from the options
// dialog on the UI thread. Workers never read the store: MainLayout copies
// the current value into each listingRequest (req.aiExclude), and the job
// carries the flag to the adapter, so no worker thread touches the document.

#include <string>
#include "app_settings.hpp"

namespace settingsstore {

    // Reads settings.json into the store (call once at startup). A missing
    // file leaves the default document (every pinned key off, nothing to
    // commit yet); a corrupt file loads EMPTY and its bytes are kept as
    // settings.json.bad before the next commit rewrite (G0 section 1.2).
    void load();

    // Current persisted value of hide_ai_generated (default off).
    bool hideAiGenerated();

    // Sets hide_ai_generated and commits write-through when the document
    // is dirty (value changed or a non-bool member normalized). The commit
    // is an atomic tmp+rename; a failed commit is logged, never fatal (the
    // in-memory value still applies for this session).
    void setHideAiGenerated(bool value);

}
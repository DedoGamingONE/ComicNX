// Device half of the settings store - see include/settings_store.hpp for
// the contract (G4, card t_509ca024; rework card t_cee55378: shared
// persistence). settings.json is the shared {"schema":1,"items":[...]}
// envelope and is owned end to end by the single G1 persist implementation
// (persist::loadStore/commitStore, G0 design doc sections 1.1-1.3): the
// file read, the .bad backup of a corrupt original, the atomic tmp+rename
// commit and their failure semantics all live in source/persist.cpp. The
// settings KV object ({"hide_ai_generated":false}, unknown keys preserved)
// is that store's single item, and this module is the thin adapter between
// the envelope items and the pure document - no file mechanics of its own.
//
// Device-only (the persist.hpp __SWITCH__ half); not host-compiled. The
// document behavior it relies on is pinned by tests/app_settings_test.cpp,
// which composes it with the shared envelope rules on the host.
#include "settings_store.hpp"
#include "persist.hpp"
#include "comicnx.hpp"

#include <stdio.h>
#include <string>
#include <vector>

namespace settingsstore {

namespace {

    // default-constructed: every pinned key at its default (off)
    appsettings::document g_doc;

} // namespace

void load() {
    // The shared corruption policy (G0 section 1.2), applied by persist:
    //  * OK: items[0] is the settings KV object - adopt it (unknown keys
    //    included); the document only ever touches its pinned key;
    //  * MISSING: first run - defaults, nothing committed yet (the next
    //    commit materializes the envelope);
    //  * CORRUPT: load EMPTY; persist retains the original bytes and
    //    writes the <file>.bad.<n> backup before the next commitStore.
    std::vector<std::string> items;
    persist::loadState st = persist::loadStore(persist::STORE_SETTINGS, items);
    if(st == persist::loadState::OK && !items.empty()) {
        // parseEnvelope only hands out validated JSON objects, so this
        // load cannot fail in practice; the defensive branch keeps the
        // documented never-crash contract if that ever changes.
        if(!g_doc.load(items[0]))
            PRINTF("WARN: settings item unparsable; using defaults\n");
    }
}

bool hideAiGenerated() {
    return g_doc.hideAiGenerated();
}

bool englishOnly() {
    return g_doc.englishOnly();
}

void setHideAiGenerated(bool value) {
    g_doc.setHideAiGenerated(value);
    if(!g_doc.dirty())
        return; // no commit owed (same value, stored as bool)
    // Write-through: the document IS the single settings item, so the
    // commit payload is exactly it; persist wraps it into the envelope,
    // drains any pending .bad backup first, and commits atomically. A
    // failed commit is logged, never fatal: the prior target stays
    // byte-intact and the in-memory value still applies for this session.
    std::vector<std::string> items;
    items.push_back(g_doc.serialize());
    if(persist::commitStore(persist::STORE_SETTINGS, items))
        PRINTF("INFO: settings committed\n");
    else
        PRINTF("WARN: settings commit FAILED; value applies for this session only\n");
}

void setEnglishOnly(bool value) {
    g_doc.setEnglishOnly(value);
    if(!g_doc.dirty())
        return;
    std::vector<std::string> items;
    items.push_back(g_doc.serialize());
    if(persist::commitStore(persist::STORE_SETTINGS, items))
        PRINTF("INFO: settings committed\n");
    else
        PRINTF("WARN: settings commit FAILED; value applies for this session only\n");
}

} // namespace settingsstore
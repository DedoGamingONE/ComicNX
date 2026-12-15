// Host unit tests for the pure settings store (source/app_settings.cpp),
// composed with the shared persistence envelope (source/persist.cpp).
//
// G4 (card t_509ca024; rework card t_cee55378): the settings item is the
// v2.0.0 settings payload per the G0 design doc section 1.3 - a simple KV
// object with a pinned key set, default off, unknown keys surviving a
// load/commit round-trip untouched - and it is the SINGLE item of the
// shared settings.json envelope (section 1.2) owned end to end by the G1
// persist layer. This suite pins: the default document, the round-trip,
// unknown-key preservation, the corruption policy (load empty, never
// crash), the non-bool normalization path, the dirty-flag semantics the
// device commit point relies on, and - against the EXACT shared envelope
// rules (parseEnvelope/serializeEnvelope/classifyLoad) and the EXACT
// device commit flow (commitStoreWithOps over an in-memory fs) - the
// composed load/commit behavior: first-run materialization, the envelope
// round-trip with unknown-key preservation, and the corrupt-file .bad
// backup path.
//
// v2.1.0 (cards t_283e6efc and t_04f2fe77): english_only, theme and
// verbose_phase_timing join the pinned key set with their documented defaults.
// The new checks pin their dirty/normalization semantics,
// its independence from hide_ai_generated (a v2.0.0-era document without
// it loads with the english value at its default, and the first english
// write adds the member - no cross-key normalization), and the composed
// envelope round-trip for the new key.
//
// Build & run (host toolchain, from the repo root):
//   g++ -std=c++17 -Wall -Wextra -I include -I tests/host_stub
//       tests/app_settings_test.cpp source/app_settings.cpp source/persist.cpp
//       -o build/app_settings_test
//   ./build/app_settings_test
//
// Exit code 0 = all checks passed.
#include "app_settings.hpp"
#include "persist.hpp"
#include "persist_io.hpp"

#include <cstdio>
#include <map>
#include <string>
#include <vector>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond, ...) do { \
    g_checks++; \
    if (!(cond)) { g_failures++; printf("FAIL (%s:%d): ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

// -------------------------------------------------------------------
// In-memory filesystem + commitOps binding for the composed load/commit
// checks below (same pattern as tests/persist_test.cpp, minus the fault
// injection: the commit failure-path contracts are pinned there).
// -------------------------------------------------------------------
static std::map<std::string, std::string> g_files;
static std::vector<std::string> g_writes;

static bool compMkpath(const std::string&) { return true; }
static bool compWriteFile(const std::string& path, const std::string& bytes) {
    g_writes.push_back(path);
    g_files[path] = bytes;
    return true;
}
static bool compFileExists(const std::string& path) {
    return g_files.count(path) != 0;
}
static int compRename(const std::string& from, const std::string& to) {
    auto it = g_files.find(from);
    if (it == g_files.end() || g_files.count(to)) return -1;
    g_files[to] = it->second;
    g_files.erase(it);
    return 0;
}
static void compRemove(const std::string& path) { g_files.erase(path); }

static const persist::commitOps kCompOps = {
    compMkpath, compWriteFile, compFileExists, compRename, compRemove
};

static std::string settingsFile() {
    return persist::storePath(persist::STORE_SETTINGS);
}

// The composed load: the decision flow source/settings_store.cpp's load()
// runs through persist::loadStore (read -> parseEnvelope -> classifyLoad,
// CORRUPT retaining the original for the .bad backup). On OK with items
// the document adopts items[0]; on MISSING/CORRUPT it stays at its
// defaults and `state` carries the pending backup event when applicable.
static persist::loadState composedLoad(appsettings::document& doc,
                                       persist::corruptState& state) {
    persist::recoverStoreWithOps(persist::STORE_SETTINGS, kCompOps);
    std::string bytes;
    bool fileOk = false;
    std::map<std::string, std::string>::iterator it = g_files.find(settingsFile());
    if (it != g_files.end()) { fileOk = true; bytes = it->second; }
    persist::document pdoc;
    bool parseOk = fileOk && persist::parseEnvelope(bytes, pdoc);
    persist::loadState st = persist::classifyLoad(fileOk, parseOk);
    if (st == persist::loadState::OK) {
        if (!pdoc.items.empty())
            doc.load(pdoc.items[0]);
    } else if (st == persist::loadState::CORRUPT) {
        if (!state.pending) {
            state.pending = true;
            state.originalBytes = bytes;
        }
    }
    return st;
}

// The composed commit: the document becomes the single settings item and
// runs through the EXACT device commit flow (persist::commitStoreWithOps,
// the pure function device commitStore binds to the fs:: edge).
static bool composedCommit(appsettings::document& doc, persist::corruptState& state) {
    std::vector<std::string> items;
    items.push_back(doc.serialize());
    return persist::commitStoreWithOps(
               persist::STORE_SETTINGS, items, state, kCompOps)
           == persist::commitOutcome::OK;
}

int main() {
    using appsettings::document;

    // ---- default document -------------------------------------------------
    {
        document d;
        CHECK(!d.hideAiGenerated(), "default: hide-AI is OFF (G0 section 3)");
        CHECK(!d.englishOnly(), "default: english-only is OFF (v2.1.0, t_283e6efc)");
        CHECK(d.themeName() == "dark", "default: dark theme");
        CHECK(!d.verbosePhaseTiming(), "default: verbose phase timing is OFF");
        CHECK(!d.leftHanded(), "default: handedness is right-handed");
        CHECK(!d.dirty(), "default: not dirty");
        // All pinned keys serialize in their insertion order.
        CHECK(d.serialize() == "{\"hide_ai_generated\":false,\"english_only\":false,\"theme\":\"dark\",\"verbose_phase_timing\":false,\"left_handed\":false}",
              "default: serializes all pinned defaults (got %s)",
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

    // ---- v2.1 theme and verbose-timing keys -------------------------------
    {
        document d;
        CHECK(d.load("{\"hide_ai_generated\":true,\"theme\":\"accent\",\"verbose_phase_timing\":true,\"future\":7}"),
              "v2.1 keys: valid settings object parses");
        CHECK(d.hideAiGenerated(), "v2.1 keys: existing hide-AI key is unchanged");
        CHECK(d.themeName() == "accent", "v2.1 keys: theme reads back");
        CHECK(d.verbosePhaseTiming(), "v2.1 keys: verbose timing reads back");
        CHECK(!d.dirty(), "v2.1 keys: valid values load clean");
        d.setTheme("light");
        d.setVerbosePhaseTiming(false);
        const std::string updated = d.serialize();
        CHECK(updated.find("\"theme\":\"light\"") != std::string::npos,
              "v2.1 keys: theme write-through value serializes");
        CHECK(updated.find("\"verbose_phase_timing\":false") != std::string::npos,
              "v2.1 keys: verbose timing write-through value serializes");
        CHECK(updated.find("\"future\":7") != std::string::npos,
              "v2.1 keys: unknown members remain preserved");
        document reload;
        CHECK(reload.load(updated), "v2.1 keys: updated document reloads");
        CHECK(reload.themeName() == "light", "v2.1 keys: theme persists across reload");
        CHECK(!reload.verbosePhaseTiming(), "v2.1 keys: verbose timing persists across reload");
    }
    {
        document d;
        CHECK(d.load("{\"theme\":\"sepia\",\"verbose_phase_timing\":\"yes\"}"),
              "v2.1 invalid keys: valid JSON object parses");
        CHECK(d.themeName() == "dark", "v2.1 invalid keys: unknown theme normalizes to dark");
        CHECK(!d.verbosePhaseTiming(), "v2.1 invalid keys: non-bool timing normalizes to false");
        CHECK(d.dirty(), "v2.1 invalid keys: invalid pinned values owe a normalization commit");
        CHECK(d.serialize().find("\"theme\":\"dark\"") != std::string::npos,
              "v2.1 invalid keys: theme bytes normalize immediately");
        CHECK(d.serialize().find("\"verbose_phase_timing\":false") != std::string::npos,
              "v2.1 invalid keys: timing bytes normalize immediately");
        d.setTheme("not-a-theme");
        CHECK(d.themeName() == "dark", "v2.1 invalid setter: rejects unknown theme values");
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
            CHECK(!d.englishOnly(), "corrupt (%s): english reads the default (off)", bad[i]);
            CHECK(!d.dirty(), "corrupt (%s): failed load resets dirty", bad[i]);
            CHECK(d.serialize() == "{\"hide_ai_generated\":false,\"english_only\":false,\"theme\":\"dark\",\"verbose_phase_timing\":false,\"left_handed\":false}",
                  "corrupt (%s): document falls back to pinned defaults (got %s)",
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

    // ---- v2.1.0 (t_283e6efc): the english_only pinned key ------------------
    {
        document d;
        CHECK(!d.englishOnly(), "english: default document reads OFF");
        CHECK(!d.dirty(), "english: default document is clean");
        d.setEnglishOnly(true);
        CHECK(d.englishOnly(), "english: changed value reads back");
        CHECK(d.dirty(), "english: changed value marks dirty");
        CHECK(d.serialize() == "{\"hide_ai_generated\":false,\"english_only\":true,\"theme\":\"dark\",\"verbose_phase_timing\":false,\"left_handed\":false}",
              "english: serializes alongside the other pinned keys (got %s)",
              d.serialize().c_str());
        // key independence: the english write never touches hide_ai_generated
        CHECK(!d.hideAiGenerated(), "english: hide-AI key untouched by the english write");
        // round-trip
        std::string once = d.serialize();
        document d2;
        CHECK(d2.load(once), "english: committed bytes reload");
        CHECK(d2.englishOnly() && !d2.hideAiGenerated(), "english: value survives the round-trip");
        CHECK(d2.serialize() == once, "english: serialize is idempotent");
        d2.setEnglishOnly(false);
        CHECK(d2.dirty(), "english: toggling back marks dirty");
        CHECK(!d2.englishOnly(), "english: toggled back reads OFF");
    }
    // non-bool english_only member: reads default, commit normalizes
    // (the same shape the hide-AI non-bool check pins)
    {
        document d;
        CHECK(d.load("{\"english_only\":\"yes\"}"), "english non-bool: valid object parses");
        CHECK(!d.englishOnly(), "english non-bool: reads the default (off)");
        d.setEnglishOnly(false);
        CHECK(d.dirty(), "english non-bool: normalizing write marks dirty");
        CHECK(d.serialize() == "{\"english_only\":false}",
              "english non-bool: commit normalizes to a bool (got %s)", d.serialize().c_str());
    }
    // a v2.0.0-era document (hide_ai only, the shape G4 shipped): the
    // missing english key reads its default; the first english write ADDS
    // the member (no cross-key normalization on unrelated commits)
    {
        document d;
        CHECK(d.load("{\"hide_ai_generated\":true}"), "english legacy: v2.0.0-era document parses");
        CHECK(d.hideAiGenerated(), "english legacy: hide-AI value intact");
        CHECK(!d.englishOnly(), "english legacy: missing english key reads the default (off)");
        CHECK(!d.dirty(), "english legacy: a fresh load is clean");
        d.setEnglishOnly(true);
        CHECK(d.dirty(), "english legacy: the write marks dirty");
        CHECK(d.serialize() == "{\"hide_ai_generated\":true,\"english_only\":true}",
              "english legacy: the member is added alongside (got %s)", d.serialize().c_str());
        // an unrelated hide-AI commit must NOT materialize the english member
        document u;
        CHECK(u.load("{\"hide_ai_generated\":false}"), "english legacy: clean v2.0.0 document parses");
        u.setHideAiGenerated(true);
        CHECK(u.serialize() == "{\"hide_ai_generated\":true}",
              "english legacy: hide-AI commit does not add the english member (got %s)",
              u.serialize().c_str());
    }
    // composed cycle: english-only persists through the shared envelope
    {
        g_files.clear();
        g_writes.clear();
        document d;
        persist::corruptState state;
        CHECK(composedLoad(d, state) == persist::loadState::MISSING,
              "english composed: missing file loads MISSING");
        d.setEnglishOnly(true);
        CHECK(composedCommit(d, state), "english composed: first commit succeeds");
        persist::document pdoc;
        const bool envelopeOk = g_files.count(settingsFile()) != 0 &&
            persist::parseEnvelope(g_files[settingsFile()], pdoc);
        CHECK(envelopeOk,
              "english composed: the file on disk is the shared envelope");
        const std::string settingsItem = pdoc.items.empty() ? std::string() : pdoc.items[0];
        document reloaded;
        CHECK(!settingsItem.empty() && reloaded.load(settingsItem),
              "english composed: the item is a parsable KV object");
        CHECK(reloaded.englishOnly(), "english composed: ON persists across the composed round-trip");
        reloaded.setEnglishOnly(false);
        CHECK(composedCommit(reloaded, state), "english composed: second commit succeeds");
        CHECK(persist::parseEnvelope(g_files[settingsFile()], pdoc),
              "english composed: envelope rewritten");
        document reloaded2;
        CHECK(reloaded2.load(pdoc.items[0]), "english composed: final item parses");
        CHECK(!reloaded2.englishOnly(), "english composed: OFF persists across the round-trip");
    }

    // All three persistent keys survive a complete shared-store cycle.
    {
        g_files.clear();
        g_writes.clear();
        document settings;
        persist::corruptState state;
        CHECK(composedLoad(settings, state) == persist::loadState::MISSING,
              "settings keys: first run starts with defaults");
        settings.setEnglishOnly(true);
        settings.setHideAiGenerated(true);
        settings.setTheme("accent");
        CHECK(composedCommit(settings, state),
              "settings keys: commit all three changed values");

        document loaded;
        CHECK(composedLoad(loaded, state) == persist::loadState::OK,
              "settings keys: committed envelope reloads");
        CHECK(loaded.englishOnly(), "settings keys: English-only ON survives reload");
        CHECK(loaded.hideAiGenerated(), "settings keys: hide-AI ON survives reload");
        CHECK(loaded.themeName() == "accent", "settings keys: accent theme survives reload");

        loaded.setEnglishOnly(false);
        loaded.setHideAiGenerated(false);
        loaded.setTheme("light");
        CHECK(composedCommit(loaded, state),
              "settings keys: second commit replaces the existing file");
        document reloaded;
        CHECK(composedLoad(reloaded, state) == persist::loadState::OK,
              "settings keys: replaced envelope reloads");
        CHECK(!reloaded.englishOnly(), "settings keys: English-only OFF survives reload");
        CHECK(!reloaded.hideAiGenerated(), "settings keys: hide-AI OFF survives reload");
        CHECK(reloaded.themeName() == "light", "settings keys: light theme survives reload");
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

    // ---- composed load/commit with the shared envelope ---------------------
    // The device store is a thin adapter: the settings document IS the
    // single item of the shared settings.json envelope. These checks run
    // the EXACT shared rules and the EXACT device commit flow over the
    // in-memory fs (see the helpers above).
    {
        g_files.clear();
        g_writes.clear();
        document d;
        persist::corruptState state;

        // first run: no file -> MISSING, defaults, nothing committed yet
        CHECK(composedLoad(d, state) == persist::loadState::MISSING,
              "composed: missing file loads MISSING");
        CHECK(!d.hideAiGenerated(), "composed: missing file leaves the default (off)");
        CHECK(!state.pending, "composed: missing file has no .bad backup event");

        // toggle ON -> the write-through commit materializes the envelope
        d.setHideAiGenerated(true);
        CHECK(composedCommit(d, state), "composed: first commit succeeds");
        CHECK(g_files.count(settingsFile()) == 1,
              "composed: first commit writes settings.json");
        persist::document pdoc;
        CHECK(persist::parseEnvelope(g_files[settingsFile()], pdoc),
              "composed: the file on disk is the shared envelope");
        CHECK(pdoc.items.size() == 1,
              "composed: the envelope carries exactly one settings item");
        document reloaded;
        CHECK(reloaded.load(pdoc.items[0]),
              "composed: the item is a parsable KV object");
        CHECK(reloaded.hideAiGenerated(),
              "composed: ON persists across the composed round-trip");
        CHECK(!reloaded.dirty(), "composed: a fresh load is clean");

        // unknown keys survive a FULL composed cycle (load -> toggle ->
        // envelope commit -> reload)
        document u;
        CHECK(u.load("{\"hide_ai_generated\":false,\"future_key\":{\"a\":[1,2]}}"),
              "composed: unknown-key item parses");
        u.setHideAiGenerated(true);
        CHECK(composedCommit(u, state), "composed: unknown-key commit succeeds");
        CHECK(persist::parseEnvelope(g_files[settingsFile()], pdoc),
              "composed: unknown-key commit rewrites the envelope");
        document u2;
        CHECK(u2.load(pdoc.items[0]), "composed: unknown-key item reloads");
        CHECK(u2.hideAiGenerated(),
              "composed: unknown-key cycle: the pinned value updated");
        CHECK(u2.serialize().find("\"future_key\":{\"a\":[1,2]}") != std::string::npos,
              "composed: unknown-key cycle: extra member preserved (got %s)",
              u2.serialize().c_str());
    }

    // ---- composed corruption: legacy top-level KV -> .bad.1 backup ---------
    {
        g_files.clear();
        g_writes.clear();
        // exactly what the pre-rework G4 wrote: the KV object as the whole
        // file (no envelope) - a schema violation for the shared loader
        const std::string legacy = "{\"hide_ai_generated\":true}";
        g_files[settingsFile()] = legacy;
        document d;
        persist::corruptState state;

        CHECK(composedLoad(d, state) == persist::loadState::CORRUPT,
              "composed-corrupt: non-envelope file classifies CORRUPT");
        CHECK(!d.hideAiGenerated(), "composed-corrupt: loads EMPTY (default off)");
        CHECK(state.pending && state.originalBytes == legacy,
              "composed-corrupt: the original bytes are retained for the .bad backup");

        // the first commit drains the backup FIRST, then rewrites
        d.setHideAiGenerated(true);
        CHECK(composedCommit(d, state),
              "composed-corrupt: commit after recovery succeeds");
        CHECK(!state.pending,
              "composed-corrupt: the event clears after a successful backup");
        const std::string bad1 = settingsFile() + ".bad.1";
        CHECK(g_writes.size() >= 2 && g_writes[0] == bad1,
              "composed-corrupt: the .bad backup is written before the rewrite");
        CHECK(g_files.count(bad1) == 1 && g_files[bad1] == legacy,
              "composed-corrupt: the backup holds the original bytes verbatim");
        persist::document pdoc;
        CHECK(persist::parseEnvelope(g_files[settingsFile()], pdoc),
              "composed-corrupt: the rewritten file is the shared envelope");
        CHECK(pdoc.items.size() == 1,
              "composed-corrupt: the rewritten envelope carries one item");
        document reloaded;
        CHECK(reloaded.load(pdoc.items[0]),
              "composed-corrupt: the rewritten item parses");
        CHECK(reloaded.hideAiGenerated(),
              "composed-corrupt: the setting survives the corruption event");
    }

    printf("%s: %d checks, %d failures\n",
           g_failures == 0 ? "PASSED" : "FAILED", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
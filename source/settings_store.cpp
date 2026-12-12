// Device half of the settings store - see include/settings_store.hpp for
// the contract (G4, card t_509ca024). Owns the settings.json FILE: read at
// startup, written write-through on toggle, corrupt originals backed up as
// settings.json.bad, commits atomic via tmp+rename. The pure document
// semantics (parse, pinned keys, dirty flag) stay in app_settings.cpp, so
// this file is thin I/O and the G0-documented swap point for the G1 shared
// storage layer is exactly the commit path below.
//
// Device-only (libnx FILE I/O via fs.hpp); not host-compiled. The document
// behavior it relies on is pinned by tests/app_settings_test.cpp.
#include "settings_store.hpp"
#include "comicnx.hpp"
#include "fs.hpp"

#include <stdio.h>
#include <string>

namespace settingsstore {

namespace {

    const char* kSettingsDir  = "sdmc:/switch/ComicNX";
    const char* kSettingsPath = "sdmc:/switch/ComicNX/settings.json";
    const char* kBadPath      = "sdmc:/switch/ComicNX/settings.json.bad";
    const char* kTmpPath      = "sdmc:/switch/ComicNX/settings.json.tmp";

    // default-constructed: every pinned key at its default (off)
    appsettings::document g_doc;

    bool readWholeFile(const std::string& path, std::string& out) {
        FILE* f = fopen(path.c_str(), "rb");
        if (!f)
            return false;
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
            out.append(buf, n);
        bool ok = (ferror(f) == 0);
        fclose(f);
        return ok;
    }

    // Atomic commit: write the tmp file, then rename() it over the target
    // (same directory, so the rename is the atomic exchange point on sdmc).
    // A rename failure falls back to the direct write fs::writeFile already
    // performs; the fallback is logged-bad but never loses the setting for
    // the running session (g_doc holds it either way).
    bool commitAtomic(const std::string& bytes) {
        fs::mkpath(kSettingsDir);
        if (!fs::writeFile(kTmpPath, bytes))
            return false;
        if (rename(kTmpPath, kSettingsPath) == 0)
            return true;
        PRINTF("WARN: settings commit: rename failed, falling back to direct write\n");
        bool ok = fs::writeFile(kSettingsPath, bytes);
        remove(kTmpPath);
        return ok;
    }

} // namespace

void load() {
    if (!fs::fileExists(kSettingsPath))
        return; // first run: default document, nothing persisted yet
    std::string bytes;
    if (!readWholeFile(kSettingsPath, bytes)) {
        // unreadable (I/O error): default document, no backup (no bytes to
        // keep); the next successful commit recreates the file
        PRINTF("WARN: settings.json unreadable; using defaults\n");
        return;
    }
    if (!g_doc.load(bytes)) {
        // corruption policy (G0 section 1.2): load EMPTY (document::load
        // already reset to defaults) and keep the corrupt bytes as the .bad
        // backup before the next commit rewrite. Writing the backup HERE is
        // equivalent to deferring it to commit time (settings.json is not
        // touched until then) and keeps the commit path a single atomic write.
        if (fs::writeFile(kBadPath, bytes))
            PRINTF("WARN: settings.json corrupt; loaded empty, backup kept at settings.json.bad\n");
        else
            PRINTF("WARN: settings.json corrupt; loaded empty (backup write failed)\n");
    }
}

bool hideAiGenerated() {
    return g_doc.hideAiGenerated();
}

void setHideAiGenerated(bool value) {
    g_doc.setHideAiGenerated(value);
    if (!g_doc.dirty())
        return; // no commit owed (same value, stored as bool)
    std::string bytes = g_doc.serialize();
    if (commitAtomic(bytes))
        PRINTF("INFO: settings committed: %s\n", bytes.c_str());
    else
        PRINTF("WARN: settings commit FAILED (%s); value applies for this session only\n",
               kSettingsPath);
}

} // namespace settingsstore
#pragma once

// Shared SD persistence layer (G1, card t_0e256f48, v2.0.0 design spec
// section 1). This is the SINGLE shared storage implementation every v2.0.0
// state store goes through: history (G1, this card), saved searches (G2),
// settings (G4) and the download manifest (G5). The item payloads are opaque
// JSON strings here - each store's record module owns its own item schema
// (see include/history.hpp for the first consumer) - while the envelope,
// the schema/corruption policy, the ordering/dedupe/cap rules and the file
// mechanics are shared and host-tested once, for everyone.
//
// Module shape (spec section 1.1):
//  * pure half (host-tested by tests/persist_test.cpp): envelope
//    parse/serialize, schema validation, ordering/dedupe/cap rules and the
//    corruption-policy decision table. No libnx/swurl/Plutonium dependency
//    (the search_path / site_eh pattern);
//  * the commit-mechanics seam (persist_io.hpp, rework card t_6dfad69f):
//    the device commit flow is one pure function (commitStoreWithOps) over
//    an injectable file-ops table, so the host suite runs the EXACT device
//    logic with injected I/O faults and proves the failure-path contracts
//    (a failed rename never overwrites the target, a failed .bad backup
//    never loses the original);
//  * device half (compiled only for the Switch, __SWITCH__): read the file,
//    recover an interrupted replacement, hand the bytes to the pure parser,
//    write the .bad backup of a corrupt original, and replace the file via a
//    tmp plus a recoverable rename sequence. All device writes to the state
//    files go through persist::commitStore(); nothing else writes them.
//
// Storage root (spec section 0): sdmc:/switch/ComicNX/, one file per store
// (history.json, searches.json, settings.json, downloads.json). The shared
// envelope is {"schema": 1, "items": [...]} for every store file.
//
// THREADING: load/commit run on the UI thread only, at commit points (view
// exits, explicit saves, gallery opens, app exit) - never on the render
// thread and never from the netq worker. State files are small, so each
// commit writes a full tmp file and uses recoverable renames. The sequence
// is not atomic across process interruption; loadStore repairs its
// recovery file before parsing.

#include <cstddef>
#include <string>
#include <vector>

namespace persist {

    // ---------------------------------------------------------------------
    // Store registry (spec section 1.2)
    // ---------------------------------------------------------------------
    enum StoreId {
        STORE_HISTORY = 0,    // history.json   - read history (G1)
        STORE_SEARCHES = 1,   // searches.json  - saved searches (G2)
        STORE_SETTINGS = 2,   // settings.json  - toggles incl. hide-AI (G4)
        STORE_DOWNLOADS = 3,  // downloads.json - download manifest (G5)
        STORE_COUNT = 4
    };

    // Current envelope schema version. The loader accepts schema == 1 only.
    const int kSchemaVersion = 1;

    // Storage root for all persistent state (spec section 0).
    const char* storeRootDir();
    // Per-store file name under the root ("history.json" etc.).
    const char* storeFileName(StoreId id);
    // Root + "/" + file name (the full device path).
    std::string storePath(StoreId id);
    // Item cap per store (spec section 1.2): history 1000, searches 100,
    // settings and downloads uncapped (0 = no cap). Out-of-range ids read 0.
    std::size_t storeCap(StoreId id);

    // ---------------------------------------------------------------------
    // Envelope (pure; spec section 1.2)
    // ---------------------------------------------------------------------
    // One parsed store file. `items` holds the raw JSON strings of the
    // stored items (each one a JSON object), in stored order. The flags
    // encode the corruption policy:
    //  * dirty: the next commit must rewrite the file (it loaded EMPTY
    //    because the file was missing, unreadable or schema-invalid);
    //  * corrupt: the file EXISTED with bytes but failed validation, so the
    //    original bytes must be kept as <file>.bad.<n> before the rewrite.
    struct document {
        std::vector<std::string> items;
        bool dirty = false;
        bool corrupt = false;
    };

    // Parse one envelope. Returns false on ANY schema violation: bad JSON,
    // non-object root, missing/non-integer/> 1 schema, missing or
    // non-array items, or a non-object element inside items (the envelope
    // is strict: one bad element invalidates the whole file, and the
    // corruption policy then loads EMPTY + dirty + .bad backup instead of
    // silently truncating). Unknown root keys are tolerated (ignored on
    // parse, dropped by the next serialize - forward compatibility).
    // On success out holds the item strings in stored order; on failure
    // out is left untouched (the caller applies the policy).
    bool parseEnvelope(const std::string& json, document& out);

    // Serialize items into the envelope: compact single line, deterministic
    // field order ({"schema":1,"items":[...]}). Item strings are expected
    // to be validated JSON objects; a malformed one degrades to an empty
    // object placeholder (the envelope stays parseable - the layer never
    // emits a file it could not read back).
    std::string serializeEnvelope(const std::vector<std::string>& items);

    // ---------------------------------------------------------------------
    // Corruption policy (pure; spec section 1.2)
    // ---------------------------------------------------------------------
    enum class loadState {
        OK,       // file read AND validated: use the items (normalized)
        MISSING,  // file missing/unreadable: load EMPTY, dirty, no backup
                  // (there are no original bytes to keep; the next commit
                  // materializes a valid file)
        CORRUPT   // file existed but failed validation: load EMPTY, dirty,
                  // and the original bytes need the .bad backup before the
                  // next commit rewrite (one backup per distinct corruption
                  // event per session)
    };

    // The decision table, pure: fileOk = the file was read successfully;
    // parseOk = parseEnvelope returned true for its bytes.
    loadState classifyLoad(bool fileOk, bool parseOk);

    // ---------------------------------------------------------------------
    // Item rules (pure; spec sections 1.2-1.3)
    // ---------------------------------------------------------------------
    // The item's "ts" (unix seconds, int64 per spec); 0 when missing,
    // non-integer or unparseable. Used by the ordering rule only.
    long long itemTs(const std::string& itemJson);

    // Ordering rule: loads keep stored order after the first normalize, a
    // STABLE sort by ts desc (newest first; equal ts keep stored order).
    void normalizeNewestFirst(std::vector<std::string>& items);

    // Insert rule (spec sections 1.2-1.3): the new item goes at index 0;
    // existing items whose dedupe key equals the new item's key are removed
    // first (re-opening a gallery moves its item to the top instead of
    // adding a duplicate - the key function is the store's choice: history
    // dedupes on (site, id), saved searches on (site, mode, query)); then
    // the cap is enforced by dropping from the TAIL (oldest), cap 0 = no
    // cap. Items with an empty dedupe key are never deduped against (an
    // item without a usable key cannot collide meaningfully).
    void insertNewest(std::vector<std::string>& items,
                      const std::string& itemJson,
                      std::size_t cap,
                      std::string (*keyOf)(const std::string&));

    // ---------------------------------------------------------------------
    // Device half (Switch-only; thin file mechanics, spec section 1.1)
    // ---------------------------------------------------------------------
#ifdef __SWITCH__

    // Read one whole state file; false when missing/unreadable (the bytes
    // of a corrupt file still come back true - corruption is a PARSE
    // outcome, not a read outcome).
    bool readStoreFile(StoreId id, std::string& bytesOut);

    // Full store load with the shared policy applied: read + parse +
    // classify. itemsOut receives the (possibly empty) item list, newest-
    // first after the first normalize. On CORRUPT the original bytes are
    // retained for the .bad backup the next commitStore writes (one backup
    // per distinct corruption event per session).
    loadState loadStore(StoreId id, std::vector<std::string>& itemsOut);

    // Full store commit: recover an interrupted replacement first, then if
    // a previous loadStore flagged this store CORRUPT, write the retained
    // original bytes to <file>.bad.<n> before the rewrite. A failed backup
    // write aborts the commit and keeps the event pending. The new document
    // is written to <file>.tmp. Because SD rename does not replace an
    // existing target, the current target is moved to <file>.replace-old
    // before the tmp is installed. On install failure the old target is
    // restored or retained under that recovery name for the next load.
    // This is recoverable replacement, not an atomic exchange across process
    // interruption. The host tests exercise the same flow through the
    // injectable seam in persist_io.hpp. Returns false on I/O failure; the
    // in-memory state still applies for the session.
    bool commitStore(StoreId id, const std::vector<std::string>& items);

#endif // __SWITCH__
}
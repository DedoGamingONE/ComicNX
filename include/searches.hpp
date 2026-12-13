#pragma once

// Saved-search store (G2, card t_cc2c8dc8, v2.0.0 design spec sections
// 1.2-1.3). The second consumer of the shared persistence layer:
// searches.json under sdmc:/switch/ComicNX/, one item per saved search,
// deduped on (site, mode, query), newest-first, cap 100. The shared layer
// (persist.hpp) enforces envelope/ordering/dedupe/cap/file mechanics; this
// module owns the record shape and the record flow.
//
// Record shape (spec section 1.3), one JSON object per saved search:
//   {"site": "e-hentai", "mode": "search", "query": "hot+spring",
//    "tag_id": null, "ts": 1797012345}
// mode is "search" | "tag" (a manual tag search included); query is the
// normalized wire format ('+'-separated, as searchpath::normalizeInput /
// searchpath::manualTagQuery produce it); tag_id is >= 0 when mode == "tag"
// and a picked tag (nhentai id or eh FNV hash) exists, null otherwise.
//
// Open contract (spec section 1.3): loading a search fills MainLayout's
// mode/searchString/searchTag exactly as the interactive path does - a
// stored search must round-trip through searchpath::listingRequestFor
// unchanged. stateFromEntry() below is that rebuild and entryFromState()
// is the save-side builder; both are pure and host-tested
// (tests/searches_test.cpp), including the request round-trip.
//
// Module shape mirrors history.hpp: pure half (host-tested) + thin device
// half (__SWITCH__-guarded) that owns the searches.json file through
// persist::loadStore/commitStore: load once at startup, write-through on
// every explicit save (a commit point: saving is an explicit user action
// on the UI thread, and the file is small, so the full rewrite per save is
// the atomic, crash-resilient choice - spec section 1.2 commit policy).
//
// THREADING: UI thread only (startup load, save commits, view refreshes).
// Never on the render thread, never from the netq worker.

#include <cstddef>
#include <string>
#include <vector>

#include "model.hpp"
#include "persist.hpp"
#include "search_path.hpp"

namespace searches {

    // One searches.json item (the spec section 1.3 record shape).
    struct entry {
        std::string site;    // siteName()-style: "e-hentai" | "nhentai"
        std::string mode;    // "search" | "tag" (spec section 1.3)
        std::string query;   // normalized wire format, '+'-separated
        long long tagId = -1; // >= 0: picked tag (nhentai id or eh FNV
                              // hash); < 0: null in the record shape
                              // (plain search or manual tag search)
        long long ts = 0;    // unix seconds (save time; the UI sorts
                             // relatively, never absolutely - spec 1.2)
    };

    // The MainLayout state a stored search fills (spec section 1.3:
    // "loading a search fills MainLayout's mode/searchString/searchTag
    // exactly as the interactive path does").
    struct searchState {
        model::searchMode mode = model::searchMode::ALL;
        std::string searchString;
        model::tag searchTag;
    };

    // ---------------------------------------------------------------------
    // Record shape (pure; spec section 1.3)
    // ---------------------------------------------------------------------
    // Serialize one entry: deterministic field order (site, mode, query,
    // tag_id, ts); tag_id is written as null when no picked tag exists
    // (the spec record shape). The result is a valid JSON object string,
    // ready for persist::insertNewest.
    std::string entryToJson(const entry& e);

    // Parse one stored item. Requires a string site, a mode of exactly
    // "search" or "tag" and a non-empty string query; tag_id accepts
    // missing, null or an integer >= 0 (any other member - a negative
    // integer, a string - makes the item unusable); ts via the shared
    // persist::itemTs rule (missing/non-integer -> 0). false -> the item
    // is unusable and the caller skips it (the view never crashes on a
    // hand-edited file).
    bool jsonToEntry(const std::string& itemJson, entry& out);

    // ---------------------------------------------------------------------
    // Dedupe (pure; spec section 1.3)
    // ---------------------------------------------------------------------
    // The dedupe key is (site, mode, query): re-saving an existing search
    // moves its item to index 0 with a fresh ts instead of adding a
    // duplicate. The separator is \x1f (a control char that never occurs
    // in site names, mode names or '+'-encoded wire queries). Items
    // without a usable key get the EMPTY key, which the shared layer
    // never dedupes against.
    std::string dedupeKeyOf(const entry& e);
    // persist::insertNewest hook: the key of a STORED item JSON.
    std::string dedupeKeyOfItem(const std::string& itemJson);

    // ---------------------------------------------------------------------
    // Record flow (pure)
    // ---------------------------------------------------------------------
    // Insert e (already carrying its fresh ts) into items under the
    // store's dedupe + cap rules. Production call sites pass
    // persist::storeCap(STORE_SEARCHES); the parameter keeps the rule
    // host-testable at small caps.
    void recordIn(std::vector<std::string>& items, const entry& e, std::size_t cap);

    // Display helper (pure): the query as the user typed it ('+' back to
    // spaces). The wire format stores '+'-separated terms; every row and
    // confirmation shows the spaced form.
    std::string displayQuery(const std::string& query);

    // ---------------------------------------------------------------------
    // Save-side builder (pure)
    // ---------------------------------------------------------------------
    // The CURRENT MainLayout state -> entry. ok=false when there is
    // nothing to save (ALL mode: the browse-all view is not a query; an
    // empty search string or tag name). SEARCH keeps the normalized wire
    // query (searchpath::normalizeInput, idempotent on already-normalized
    // input); TAG with a picked tag (id >= 0) keeps the normalized tag
    // name + tag_id; TAG manual (id < 0, issue #5) keeps the
    // "tag:<name>" query (searchpath::manualTagQuery) with a null tag_id.
    bool entryFromState(const std::string& siteName,
                        model::searchMode mode,
                        const std::string& searchString,
                        const model::tag& searchTag,
                        long long ts,
                        entry& out);

    // ---------------------------------------------------------------------
    // Open-side rebuild (pure; spec section 1.3)
    // ---------------------------------------------------------------------
    // entry -> the state the interactive path would hold for the same
    // query. Round-trip contract (host-tested): the listingRequest built
    // from stateFromEntry(entryFromState(st)) is wire-equivalent to the
    // one built from st - byte-identical for SEARCH and for manual TAG;
    // for a picked tag the stored query is the '+'-normalized name, so
    // the rebuilt request differs only in that encoding (byte-identical
    // for names without spaces; both sites decode '+' as space, and
    // nhentai's tagged endpoint keys on tag_id alone). false when the
    // entry cannot fill a state (unknown mode or empty query); out is
    // left untouched.
    //
    // The fill is deterministic: SEARCH mode sets mode + searchString and
    // a no-tag placeholder (searchTag.id = -1); TAG mode sets mode +
    // searchTag (searchString stays empty - listingRequestFor ignores it
    // in TAG mode, exactly as the interactive path does).
    bool stateFromEntry(const entry& e, searchState& out);

    // ---------------------------------------------------------------------
    // Save-result dialog decision (pure; G2 rework, card t_fa86478c)
    // ---------------------------------------------------------------------
    // The save-search confirmation the UI shows after recordSave(). The
    // bool IS the commit outcome: committed=true means the entry is in
    // searches.json (it survives an exit) -> the success dialog;
    // committed=false means the commit failed and the record stays in the
    // in-memory list for this session only -> an honest session-only
    // message that never claims the search survived. Pure so the failure
    // path is host-tested (tests/searches_test.cpp): MainLayout's
    // save-search entry shows exactly what this returns, so the UI can
    // never claim persistence before the commit succeeded.
    struct saveDialog {
        std::string title;
        std::string body;
    };

    // Build the dialog for one save attempt. The query is shown in the
    // display form ('+' back to spaces), bounded to 48 characters (the
    // bound the UI applied inline before the rework; it now lives here so
    // both branches truncate identically). committed=false covers the
    // commit failure: the record is in memory for this session. The UI
    // reaches the function only after entryFromState succeeded, so the
    // entry always carries a site, a mode and a query here.
    saveDialog saveDialogFor(bool committed, const entry& e);

    // ---------------------------------------------------------------------
    // Device half (Switch-only): the searches.json file edge. UI thread
    // only, at commit points (explicit saves) - never on the render
    // thread, never from the netq worker.
    // ---------------------------------------------------------------------
#ifdef __SWITCH__

    // Load searches.json through the shared persist layer (startup, once;
    // a missing or corrupt file loads EMPTY per the shared corruption
    // policy - the .bad backup happens at the next commit). Idempotent
    // per session. Returns the item count.
    std::size_t load();

    // Record one saved search (write-through): insert the entry under the
    // dedupe + cap rules and commit through persist::commitStore. An
    // unusable entry (empty site/mode/query) records nothing (returns
    // false). A failed commit is logged, never fatal: the in-memory list
    // still holds the record for this session.
    bool recordSave(const entry& e);

    // Current items (raw stored JSON strings, newest-first) and their
    // count - the saved-searches view parses rows on demand via entryAt().
    // Pure getters over the loaded state (call load() at startup).
    const std::vector<std::string>& items();
    std::size_t size();
    // Parsed view of one stored item; false when the index is out of
    // range or the stored item is unusable.
    bool entryAt(std::size_t index, entry& out);

#endif // __SWITCH__
}
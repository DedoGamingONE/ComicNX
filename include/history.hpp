#pragma once

// Read-history store (G1, card t_0e256f48, v2.0.0 design spec sections
// 1.2-1.3). The first consumer of the shared persistence layer:
// history.json under sdmc:/switch/ComicNX/, one item per gallery,
// deduped on (site, id), newest-first, cap 1000. The shared layer
// (persist.hpp) enforces envelope/ordering/dedupe/cap/file mechanics;
// this module owns the record shape and the record flow.
//
// Reopen contract (spec section 1.3): the token (e-hentai) / media_id
// (nhentai) replay fields are load-bearing - a history entry alone must
// be able to reopen the gallery through the EXISTING open path
// (DetailLayout -> ImageLayout), with no listing state. comicFromEntry()
// below is that rebuild, pure and host-tested.
//
// Module shape mirrors persist.hpp: pure half (host-tested by
// tests/history_test.cpp) + thin device half (__SWITCH__-guarded) that
// owns the history.json file through persist::loadStore/commitStore:
// load once at startup, write-through on every gallery open (a commit
// point: opening a gallery is an explicit user action on the UI thread,
// and the file is small, so the full rewrite per open is the atomic,
// crash-resilient choice - spec section 1.2 commit policy).
//
// THREADING: UI thread only (startup load, gallery-open commits, view
// refreshes). Never on the render thread, never from the netq worker.

#include <cstddef>
#include <string>
#include <vector>

#include "model.hpp"
#include "persist.hpp"
#include "site.hpp"

namespace history {

    // One history.json item (the spec section 1.3 record shape).
    struct entry {
        std::string site;    // siteName()-style: "e-hentai" | "nhentai"
        std::string id;      // e-hentai gid / nhentai gallery id (string)
        std::string token;   // e-hentai gallery token; empty for nhentai
        std::string mediaId; // nhentai media id; empty for e-hentai
        std::string title;
        long long ts = 0;    // unix seconds (open time; the UI sorts
                             // relatively, never absolutely - spec 1.2)
    };

    // ---------------------------------------------------------------------
    // Record shape (pure; spec section 1.3)
    // ---------------------------------------------------------------------
    // Serialize one entry: deterministic field order (site, id, token,
    // media_id, title, ts); token/media_id are OMITTED when empty (the
    // spec record shape shows them omitted per site). The result is a
    // valid JSON object string, ready for persist::insertNewest.
    std::string entryToJson(const entry& e);

    // Parse one stored item. Requires a string site and a non-empty
    // string id; token/media_id accept missing, null or string; title
    // missing -> empty (the row still opens by id); ts via the shared
    // persist::itemTs rule (missing/non-integer -> 0). false -> the item
    // is unusable and the caller skips it (the view never crashes on a
    // hand-edited file).
    bool jsonToEntry(const std::string& itemJson, entry& out);

    // ---------------------------------------------------------------------
    // Dedupe (pure; spec section 1.3)
    // ---------------------------------------------------------------------
    // The dedupe key is (site, id): re-opening an existing gallery moves
    // its item to index 0 with a fresh ts instead of adding a duplicate.
    // The separator is \x1f (a control char that never occurs in site
    // names or numeric ids). Items without a usable site+id get the
    // EMPTY key, which the shared layer never dedupes against.
    std::string dedupeKeyOf(const entry& e);
    // persist::insertNewest hook: the key of a STORED item JSON.
    std::string dedupeKeyOfItem(const std::string& itemJson);

    // ---------------------------------------------------------------------
    // Record flow (pure)
    // ---------------------------------------------------------------------
    // Insert e (already carrying its fresh ts) into items under the
    // store's dedupe + cap rules. Production call sites pass
    // persist::storeCap(STORE_HISTORY); the parameter keeps the rule
    // host-testable at small caps.
    void recordIn(std::vector<std::string>& items, const entry& e, std::size_t cap);

    // Row freshness label for the History view (pure): human-readable age
    // of ts relative to now. ts <= 0 (never recorded / hand-edited) ->
    // "unknown"; clock skew (now < ts) -> "just now"; < 60 s -> "just
    // now"; < 1 h -> "N min ago"; < 24 h -> "N h ago"; else "N d ago".
    std::string formatAge(long long ts, long long now);

    // ---------------------------------------------------------------------
    // Reopen (pure; spec section 1.3 replay fields)
    // ---------------------------------------------------------------------
    // siteName()-style name -> site::SiteId (the pure mirror of the
    // adapter-seam wire values; the history store must not depend on the
    // device-side adapter instances). false for any other name.
    bool siteIdFromName(const std::string& siteName, site::SiteId& out);

    // Rebuild the model::comic the existing open path consumes: the same
    // fields MainLayout::onItemClick sets from a listing row
    // (name/id/mediaId/token/site). pages and timestamp stay 0: the
    // record shape carries neither (spec section 1.3) - nhentai entries
    // get enriched by the lazy detail fetch (DetailLayout), e-hentai
    // entries reopen through the gallery-token chain
    // (EhAdapter::pageImageUrl). false when the entry cannot open a
    // gallery (unknown site name or empty id); out is left untouched.
    bool comicFromEntry(const entry& e, model::comic& out);

    // ---------------------------------------------------------------------
    // Device half (Switch-only): the history.json file edge. UI thread
    // only, at commit points (gallery opens) - never on the render
    // thread, never from the netq worker.
    // ---------------------------------------------------------------------
#ifdef __SWITCH__

    // Load history.json through the shared persist layer (startup, once;
    // a missing or corrupt file loads EMPTY per the shared corruption
    // policy - the .bad backup happens at the next commit). Idempotent
    // per session. Returns the item count.
    std::size_t load();

    // Record one gallery open (write-through): build the entry from the
    // comic (site string via site::siteName, id/token/mediaId/title from
    // the comic, ts = time(0)), insert under the dedupe + cap rules and
    // commit through persist::commitStore. An empty comic.id records
    // nothing (returns false). A failed commit is logged, never fatal:
    // the in-memory list still holds the record for this session.
    bool recordOpen(const model::comic& comic);

    // Current items (raw stored JSON strings, newest-first) and their
    // count - the History view parses rows on demand via entryAt().
    // Pure getters over the loaded state (call load() at startup).
    const std::vector<std::string>& items();
    std::size_t size();
    // Parsed view of one stored item; false when the index is out of
    // range or the stored item is unusable.
    bool entryAt(std::size_t index, entry& out);

#endif // __SWITCH__
}
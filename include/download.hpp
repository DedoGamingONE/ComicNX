#pragma once

// Full-gallery download manager - PURE logic (G5, card t_41a1cfee, v2.0.0
// design spec section 4). Everything in this module is pure C++17 with no
// libnx/swurl/Plutonium runtime dependency (the search_path / site_eh
// pattern): the device code (source/download_manager.cpp, the swurl file
// sink, the netq DL_PAGE job) calls these functions, and the host suite
// (tests/download_test.cpp) exercises the exact shipping code against
// fake cache-probe sets. No fixtures needed: the module decides scheduling,
// retry, pause/resume and manifest schemas, all from injectable probes.
//
// Design contract (spec section 4 + section 1.3 downloads.json):
//  * the manifest (downloads.json) stores DESIRED state only; per-page
//    completion is NEVER stored - it is derived from cache probes, so a
//    download is resumable across launches by pure replay (probe slots
//    1..pages, enqueue misses);
//  * one item in flight at a time, globally; within an item the scheduler
//    keeps at most MAX_PENDING_DOWNLOAD_JOBS page jobs pending in netq
//    (the queue depth that lets interactive listing/detail work slot in
//    between pages); netq's single worker thread guarantees one page is
//    transferring at any instant (Switch memory envelope);
//  * transport/HTTP failures retry the page ONCE, then the item goes
//    paused with the failure status recorded in the manifest note field
//    (the My Downloads view shows it);
//  * items added with pages == 0 (a listing that never yielded a page
//    count) keep the total UNKNOWN (rework card t_5641a061 gap 1): the
//    e-hentai grid chain teaches a session-scoped LOWER bound (its
//    high-water mark) that is never treated as a final total - planning
//    continues past it (missing pages 1..bound batched + a probe page
//    above the bound) until a failure beyond the bound carries EXPLICIT
//    END-OF-GALLERY PROOF from a successfully parsed grid-chain clamp
//    (rework card t_78b5136b), the only way such an item's pages settle
//    (it is then recorded as the proven count). A transport, HTTP or
//    parse failure is NOT proof: it retries once, then pauses the item.

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "site_eh.hpp"

namespace downloads {

    // Queue depth cap from the spec: the scheduler may keep at most this
    // many download jobs pending in netq for the in-flight item.
    const size_t MAX_PENDING_DOWNLOAD_JOBS = 8;

    // ---------------------------------------------------------------------
    // Manifest record (spec section 1.3, downloads.json item shape)
    // ---------------------------------------------------------------------
    // Replay fields follow the history rule: token is the e-hentai gallery
    // token, mediaId the nhentai media id, so an item can reopen the
    // gallery through the existing detail/reader open path with no listing
    // state. `note` is the G5 addition the spec section 4 requires ("the
    // status recorded in the manifest ... shown by the My Downloads view");
    // the section 1.3 example omits it, so the loader tolerates it being
    // absent and the schema stays 1.
    struct Item {
        std::string site;              // siteName()-style: "e-hentai" | "nhentai"
        std::string id;                // e-hentai gid / nhentai gallery id (string)
        std::string token;             // e-hentai replay token; empty for nhentai
        std::string mediaId;           // nhentai replay media id; empty for e-hentai
        std::string title;             // display title (entity-decoded at capture)
        int pages = 0;                 // expected total at add time (advisory); 0 = unknown
        std::string state = "active";  // "active" | "paused"
        long long ts = 0;              // unix seconds (insert/update time)
        std::string note;              // failure/status note shown by My Downloads
    };

    // ---------------------------------------------------------------------
    // Item JSON schema (spec section 1.3 item shape)
    // ---------------------------------------------------------------------
    // G0 (spec section 1) + rework (card t_5641a061): the ENVELOPE, the
    // corruption policy and the commit mechanics belong to the shared
    // persist layer - the device half of this module loads/commits through
    // persist::loadStore(persist::STORE_DOWNLOADS, ...) /
    // persist::commitStore(...) like every other store. This module owns
    // only the ITEM schema: one row = one opaque JSON object string (the
    // persist layer's item contract, the same shape history's entryToJson
    // uses), schema and note field included.
    //
    // itemToJson: deterministic field order (site, id, token, media_id,
    // title, pages, state, ts, note); token/media_id are written as null
    // when empty, note is always written (possibly empty).
    // itemFromJson: parse ONE stored item object; false when the row is
    // unusable (parse error, non-object, no site, no id) - the device
    // load skips such rows. Item-level tolerance (unchanged from the old
    // envelope parser): unknown fields are ignored; an integer id
    // stringifies; token/media_id accept null; an unknown state string
    // loads as "active"; negative or missing pages load as 0 (unknown).
    std::string itemToJson(const Item &item);
    bool itemFromJson(const std::string &itemJson, Item &out);

    // ---------------------------------------------------------------------
    // Manifest operations (pure; newest-first inserts per spec section 1.2)
    // ---------------------------------------------------------------------
    // Insert at index 0; dedupe on (site, id): an existing item is replaced
    // with the new data and moved to index 0 (re-download intent wins).
    void insertItem(std::vector<Item> &items, const Item &item);
    Item *findItem(std::vector<Item> &items, const std::string &site, const std::string &id);
    void removeItem(std::vector<Item> &items, const std::string &site, const std::string &id);

    // ---------------------------------------------------------------------
    // Cache-slot probing (pure, injectable exists fn - the site_eh pattern)
    // ---------------------------------------------------------------------
    // Per-gallery cache dir, mirroring web.cpp's comicCacheDir:
    // sdmc:/switch/ComicNX/comics/<siteDir>/<id>/ with the site dirs from
    // the site::siteDir convention ("ehentai" / "nhentai").
    std::string cacheDirFor(const Item &item);
    // site string -> site::SiteId value (-1 unknown); the mirror of
    // site::siteName() used to rebuild a model::comic for the open path.
    int siteIdForName(const std::string &siteName);

    // One page slot: true when ANY renderable extension of the slot base
    // (site::eh::cacheCandidates, the same probe order getPath uses) exists.
    bool pageSlotCached(const Item &item, int page,
                        const std::function<bool(const std::string &)> &exists);

    // done/total for the My Downloads view: how many of pages 1..item.pages
    // are already on disk. item.pages == 0 -> 0 (unknown total).
    int countCachedPages(const Item &item,
                         const std::function<bool(const std::string &)> &exists);

    // Pages 1..item.pages NOT cached, ascending, capped at `limit` (the
    // scheduler's plan window). Empty when pages == 0 or nothing is missing.
    std::vector<int> missingPages(const Item &item,
                                  const std::function<bool(const std::string &)> &exists,
                                  size_t limit);

    // ---------------------------------------------------------------------
    // Open-path decision (spec section 4, My Downloads open action; rework
    // card t_5641a061 gap 2)
    // ---------------------------------------------------------------------
    // kCacheOnly: the item is COMPLETE - known total and every page
    // 1..pages on disk - so the open path must make ZERO network requests
    // (the cache-only open: no detail fetch, no cover fetch; the reader's
    // page path is cache-probe-first by construction). kNetwork: the open
    // may use the network (download in flight or paused, or the total is
    // unknown so completion cannot be proven).
    enum class OpenMode { kNetwork, kCacheOnly };
    OpenMode openModeFor(const Item &item,
                         const std::function<bool(const std::string &)> &exists);

    // ---------------------------------------------------------------------
    // Failure-note formatting (spec section 4: failure classes reuse
    // model::fetchStatus). Mirrors searchpath::statusMessage's texts so the
    // manifest note reads like the listing error line; the transport detail
    // is capped so a long curl text can never bloat the manifest.
    // ---------------------------------------------------------------------
    std::string failureNote(bool transportOk, long httpStatus, const std::string &transportError);

    // ---------------------------------------------------------------------
    // Scheduler state machine (pure, deterministic, host-tested)
    // ---------------------------------------------------------------------
    class Scheduler {
    public:
        // One planned page job for the selected item.
        struct PageJob {
            int page = 0; // 1-based
        };
        // One planned batch: the selected item + the pages to enqueue
        // (ascending). Empty `pages` = nothing to do this plan pass.
        struct Plan {
            std::string site;
            std::string id;
            std::vector<int> pages;
        };
        // Outcome of one DL_PAGE job (the device maps netq::Result onto it).
        struct Outcome {
            bool ok = false;
            int learnedPages = 0;     // adapter-learned gallery page count (0 = none)
            bool transportOk = true;  // false = curl-level failure
            long httpStatus = 0;      // HTTP response code (0 = no response)
            std::string transportError;
            // G5-rework (t_78b5136b, re-count rework t_269bace8): explicit
            // END-OF-GALLERY proof carried from the adapter, BOUND TO THE
            // EXACT COUNT a successfully fetched AND parsed grid-chain
            // response proved the clamp at; 0 = no proof. Transport, HTTP
            // and parse failures must leave this 0 - only fresh proof at
            // the current high-water count settles an unknown total; a
            // proof from a lower (superseded) count is rejected.
            int endProofCount = 0;
        };
        // Download jobs already enqueued but not reported back. At most one
        // item's worth exists at a time (single-flight), which is what the
        // device guarantees; the struct still carries the key so an orphan
        // (item paused/removed mid-flight) can never mask a new item's plan.
        struct Outstanding {
            std::string site;
            std::string id;
            std::set<int> pages;
        };

        std::vector<Item> &items() { return _items; }
        const std::vector<Item> &items() const { return _items; }
        void setItems(std::vector<Item> items) { _items = std::move(items); }

        // Plan the next page jobs (const: planning never mutates state).
        // Selects the FIRST active item with missing work in manifest order
        // (newest-first; single-flight: one item at a time). Emits at most
        // (maxOutstanding - outstanding.pages.size()) jobs, skipping cached
        // pages and - for the selected item - already-outstanding pages.
        // An item with pages > 0 plans its missing pages ascending. An item
        // with pages == 0 keeps the total unknown: before any bound is
        // learned it emits a single sequential probe (the first uncached
        // page, so the resolve pass can learn the grid chain's count); once
        // the session-learned LOWER bound exists it batches the missing
        // pages 1..bound AND probes the first uncached page above the bound
        // (continuation past the high-water mark - the bound is never a
        // final total), emitting nothing when the bound is fully cached and
        // no probe page is available.
        Plan plan(const std::function<bool(const std::string &)> &exists,
                  size_t maxOutstanding, const Outstanding &outstanding) const;

        // Record one page outcome. Returns true when the manifest changed
        // (the device commits on changed outcomes only):
        //  * success: clears the page's failure budget; for pages == 0
        //    items raises the session-learned LOWER bound to learnedPages
        //    (the total stays unknown - the manifest is NOT touched); for
        //    pages > 0 items applies learnedPages as the total when it is
        //    higher (an advisory count corrected mid-run);
        //  * failure: consumes the page's retry-once budget (two failures of
        //    one page end the run for the item). A pages == 0 item settles
        //    ONLY on explicit END-OF-GALLERY PROOF (rework card t_78b5136b):
        //    the outcome must carry the adapter's clamp proof, the failed
        //    page must be beyond every learned count, and no higher count
        //    may have been learned - then pages := the proven count and the
        //    item stays active and complete. Any other double failure
        //    (transport, HTTP, parse, resolve) pauses the item with the
        //    failure note recorded: a generic failure NEVER converts a
        //    learned lower bound into a final total.
        // Outcomes for items no longer in the manifest (removed mid-flight)
        // are ignored (false).
        bool onOutcome(const std::string &site, const std::string &id, int page, const Outcome &outcome);

        // User actions (My Downloads view + the detail-screen Y action).
        // addOrReplace inserts/replaces an active item with fresh retry
        // budgets (the detail Y action's "start the download").
        // resumeItem flips paused -> active, clears the note and gives the
        // item fresh retry budgets (a resumed run retries its failed pages).
        // pauseItem flips active -> paused (user-initiated: no error note).
        bool addOrReplace(const Item &item);
        bool resumeItem(const std::string &site, const std::string &id);
        bool pauseItem(const std::string &site, const std::string &id);
        void remove(const std::string &site, const std::string &id);

        // Inspection (host tests + UI)
        int failureBudgetUsed(const std::string &site, const std::string &id, int page) const;
        // The session-learned page-count LOWER bound for one item (the
        // e-hentai grid chain's high-water mark; 0 = nothing learned yet).
        // The bound is NEVER the final total: planning continues past it
        // until end-of-gallery is proven (onOutcome then settles
        // item.pages as the proven count). Session-scoped: it resets to 0
        // on every launch (the manifest never stores it).
        int lowerBound(const std::string &site, const std::string &id) const;

    private:
        // per-item failure counters: "site|id" -> (page -> failures)
        std::map<std::string, std::map<int, int>> _failures;
        // per-item session-learned LOWER bounds: "site|id" -> high-water
        // mark (pages == 0 items only; see lowerBound())
        std::map<std::string, int> _lowerBound;
        std::vector<Item> _items;
        static std::string key(const std::string &site, const std::string &id) {
            return site + "|" + id;
        }
        void clearFailures(const std::string &site, const std::string &id) {
            _failures.erase(key(site, id));
        }
        // first page from `fromPage` that is not cached (bounded scan;
        // 0 when the bound is exhausted). fromPage == 1 is the
        // sequential-probe mode; fromPage > 1 probes above a learned
        // lower bound (continuation past the high-water mark).
        int firstUncachedPageFrom(int fromPage, const Item &item,
                                  const std::function<bool(const std::string &)> &exists) const;
        int firstUncachedPage(const Item &item,
                              const std::function<bool(const std::string &)> &exists) const {
            return firstUncachedPageFrom(1, item, exists);
        }
    };

    // Bounded scan cap for sequential-probe mode (pages == 0 items). Real
    // galleries are far below this; the bound only keeps a pathological
    // probe set from scanning forever.
    const int PROBE_SCAN_CAP = 100000;

} // namespace downloads
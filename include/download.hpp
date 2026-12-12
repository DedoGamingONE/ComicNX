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
//    count) run in sequential-probe mode until the first resolve pass
//    learns the count from the e-hentai grid-token chain.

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
        // An item with pages > 0 plans its missing pages ascending; an item
        // with pages == 0 runs sequential-probe mode: a single job for the
        // first uncached page is emitted (so the resolve pass can learn the
        // count), and nothing is emitted while that probe is outstanding.
        Plan plan(const std::function<bool(const std::string &)> &exists,
                  size_t maxOutstanding, const Outstanding &outstanding) const;

        // Record one page outcome. Returns true when the manifest changed
        // (the device commits on changed outcomes only):
        //  * success: clears the page's failure budget; applies learnedPages
        //    as a lower bound on the item's pages (pages == 0 items become
        //    plannable once the count is learned);
        //  * failure: consumes the page's retry-once budget (two failures of
        //    one page end the run for the item): end-of-gallery when the
        //    failed page is beyond the learned count (pages := learned, the
        //    item stays active and complete), otherwise the item goes paused
        //    with the failure note recorded.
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

    private:
        // per-item failure counters: "site|id" -> (page -> failures)
        std::map<std::string, std::map<int, int>> _failures;
        std::vector<Item> _items;
        static std::string key(const std::string &site, const std::string &id) {
            return site + "|" + id;
        }
        void clearFailures(const std::string &site, const std::string &id) {
            _failures.erase(key(site, id));
        }
        // sequential-probe mode: first page from 1 that is not cached
        // (bounded scan; 0 when the bound is exhausted)
        int firstUncachedPage(const Item &item,
                              const std::function<bool(const std::string &)> &exists) const;
    };

    // Bounded scan cap for sequential-probe mode (pages == 0 items). Real
    // galleries are far below this; the bound only keeps a pathological
    // probe set from scanning forever.
    const int PROBE_SCAN_CAP = 100000;

} // namespace downloads
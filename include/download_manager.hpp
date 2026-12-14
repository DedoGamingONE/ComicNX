#pragma once

// Device half of the G5 full-gallery download manager (card t_41a1cfee,
// v2.0.0 design spec section 4). The pure scheduling/manifest/parse logic
// lives in include/download.hpp (host-tested); this module is the device
// glue: the downloads.json persistence, the scheduler driver (plan -> netq
// DL_PAGE jobs -> outcomes), the startup resume replay and the user-action
// API the UI calls (detail-screen Y action, My Downloads view).
//
// Threading: init/addComic/resumeItem/pauseItem/removeItem/pump run on the
// UI thread (pump from MainApplication::pumpNet, once per frame,
// NON-BLOCKING: it only polls completions and enqueues jobs).
// prepareComic runs ONLY on the netq worker thread (it may block on the
// nhentai detail fetch).
#include <string>
#include <vector>

#include "download.hpp"
#include "download_progress.hpp"
#include "model.hpp"

namespace dlmgr {

    // Startup: create the storage root if needed and load the manifest
    // (resume = desired-state replay: the loaded items drive the scheduler;
    // cached pages are probed and skipped by plan(), never re-fetched).
    // The manifest file is owned by the SHARED persistence layer
    // (persist::loadStore, STORE_DOWNLOADS): any FS/parse problem degrades
    // to an EMPTY manifest and the shared corruption policy keeps a corrupt
    // original as downloads.json.bad.<n> before the next commit rewrite.
    // Call once from MainApplication::OnLoad.
    void init();

    // Per-frame pump (UI thread): applies completed DL_PAGE results,
    // reconciles vanished jobs, then plans + enqueues page jobs under the
    // queue-depth cap (downloads::MAX_PENDING_DOWNLOAD_JOBS). Single-flight:
    // one item in flight at a time; a planned item that is not the one
    // already in flight defers until the current one drains.
    void pump();

    // Non-blocking UI-agnostic event consumption. Updates may be dropped if
    // the bounded mailbox is full; poll until false each frame.
    bool pollProgress(ProgressEvent &event);

    // ---- user actions (UI thread; each commits the manifest) -------------
    // Detail-screen Y action: insert/replace an active item for this comic
    // (replay fields + advisory page count from the listing) and start it.
    bool addComic(const model::comic &comic);
    bool resumeItem(const std::string &site, const std::string &id);
    bool pauseItem(const std::string &site, const std::string &id);
    // Remove from the manifest only: cached image files are left alone
    // (they become invisible rows the next time the gallery is browsed).
    // Outstanding page jobs keep running to completion (their outcomes are
    // ignored for a removed item); single-flight stays honest meanwhile.
    bool removeItem(const std::string &site, const std::string &id);

    // Manifest snapshot (newest-first) for the My Downloads view.
    const std::vector<downloads::Item> &items();
    // done/total for one item: cache-slot probes, zero network. The total
    // is item.pages when known, else the session-learned lower bound (the
    // My Downloads progress line shows it with a "+" marker: learned, not
    // proven final).
    int donePages(const downloads::Item &item);
    // The session-learned page-count lower bound for one item (0 = nothing
    // learned; never the final total - see downloads::Scheduler::lowerBound).
    int lowerBound(const std::string &site, const std::string &id);
    // The My Downloads open-path decision (cache probe, zero network):
    // downloads::OpenMode::kCacheOnly for a COMPLETED gallery (known total,
    // every page on disk) - the view then opens cache-only (no detail
    // fetch, no cover fetch); kNetwork otherwise.
    downloads::OpenMode openMode(const downloads::Item &item);

    // netq worker-thread helper: session-cached nhentai detail enrichment
    // (the detail endpoint is the only source of the per-page extensions
    // pageImageUrl needs; every page job of one gallery shares ONE fetch).
    model::comic prepareComic(const model::comic &comic);

} // namespace dlmgr
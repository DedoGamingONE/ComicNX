#pragma once

// Asynchronous network job queue (D1, card t_1f847469 — RC-1 fix).
//
// Root cause: every network op used to run synchronously on Plutonium's
// single UI/input/render thread (swurl's curl_easy_perform with NO timeouts),
// so a stalled connection froze input, rendering and exit for minutes. This
// module moves ALL network I/O to one worker thread:
//
//   * the UI thread only ENQUESUES jobs and POLLS completions (non-blocking);
//   * listings get supersede semantics: a new listing request purges every
//     pending INTERACTIVE job, so the newest user intent always wins and
//     the queue can never lag behind rapid navigation; DL_PAGE download
//     jobs survive the purge (G5, t_41a1cfee: desired-state work owned by
//     the download manager, not screen work) and the worker runs the
//     interactive jobs before them, so interactive work slots in between
//     download pages instead of queueing behind up to 8 of them;
//   * completions carry the parsed outcome (model::page / enriched comic /
//     local path) plus an explicit transport/HTTP status, so failures surface
//     as ERROR/EMPTY states instead of silent empty pages (RC-2);
//   * an abort flag lets shutdown() cut an in-flight transfer short (wired
//     into swurl's curl progress callback on the device), keeping exit
//     snappy instead of waiting out a bounded-but-long timeout.
//
// The queue mechanics below are pure C++17 (thread/mutex/deque) with the
// actual I/O injected as an Executor — the device wires the swurl-backed
// executor in main.cpp; the host tests (tests/net_queue_test.cpp) wire a
// fake and prove supersede, non-blocking poll, error surfacing and snappy
// shutdown without any device dependencies.
//
// THREADING INVARIANT: only the worker thread calls the Executor (so all
// adapter/pacing state stays worker-side); only the main thread enqueues and
// polls. Only the layout that owns a JobKind polls that kind — Plutonium
// runs render callbacks for the ACTIVE layout only, so kind-level filtering
// can never steal another screen's results.

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "model.hpp"
#include "search_path.hpp"
#include "site.hpp"

namespace netq {

    enum class JobKind {
        LISTING,        // search/browse listing fetch (MainLayout)
        DETAIL,         // nhentai gallery detail fetch (DetailLayout)
        IMG_DOWNLOAD,   // plain paced GET of a resolved URL to a file (covers, grid thumbs)
        IMG_RESOLVE,    // full web::getPath flow: adapter URL resolution + download (reader pages)
        DL_PAGE         // G5 (t_41a1cfee): full-gallery download manager page job -
                        // cache-first resolve + STREAMING download (swurl file sink,
                        // .part rename policy); only dlmgr::Manager enqueues/polls it
    };

    struct Job {
        JobKind kind = JobKind::LISTING;
        int seq = 0;                       // monotonic; consumers match results against it
        site::SiteId site = site::SITE_NHENTAI;
        searchpath::listingRequest req;    // LISTING
        model::comic comic;                // DETAIL / IMG_*
        int page = 1;                      // IMG_RESOLVE
        bool thumb = false;                // IMG_RESOLVE
        bool prefetch = false;             // background reader IMG_RESOLVE
        std::string url;                   // IMG_DOWNLOAD
        std::string localPath;             // IMG_DOWNLOAD
    };

    struct Result {
        JobKind kind = JobKind::LISTING;
        int seq = 0;
        bool ok = false;                   // job-level success
        long httpStatus = 0;               // 0 = no HTTP response (transport failure)
        std::string transportError;        // curl-level failure text (empty = none)
        model::page page;                  // LISTING: parsed listing (status set)
        model::comic comic;                // DETAIL: enriched comic
        std::string path;                  // IMG_*: local file path on success
        // G5 (t_41a1cfee): DL_PAGE only - the highest gallery page the site
        // adapter's resolution chain has seen (0 = unknown). The download
        // manager applies it as a lower bound for manifest items added with
        // pages == 0 (spec section 4: the count is learned from the first
        // resolve pass).
        int learnedPages = 0;
        // G5-rework (t_78b5136b, re-count rework t_269bace8): DL_PAGE only
        // - the adapter carries explicit END-OF-GALLERY proof BOUND TO THE
        // EXACT COUNT it proved (a parsed grid-chain clamp; a later
        // high-water advance supersedes it). 0 = no proof. Carried verbatim
        // from web::pageDownload so the scheduler can settle an unknown
        // total ONLY on proof that matches every learned count; transport/
        // HTTP/parse failures leave this 0.
        int endProofCount = 0;
    };

    // Runs ONLY on the worker thread. The device executor performs the real
    // I/O (adapters + swurl with bounded timeouts); tests use a fake.
    using Executor = std::function<Result(const Job&)>;

    // Starts the worker thread. `exec` must be set before the first enqueue.
    void init(Executor exec);
    // Stops accepting work, raises the abort flag (cuts in-flight transfers
    // short via the swurl progress hook) and joins the worker. Bounded and
    // snappy: exit must not wait out full transfer timeouts.
    void shutdown();
    bool running();
    // True once shutdown() was called — the device wires this into
    // swurl::SessionManager::shouldAbort so curl_easy_perform returns early.
    bool abortRequested();

    // ---- enqueue (main thread) -------------------------------------------
    // Each returns the job seq the consumer should wait for.
    // enqueueListing PURGES every pending job: the newest browse/search
    // intent supersedes all queued background work (priority semantics).
    int enqueueListing(site::SiteId siteId, const searchpath::listingRequest& req);
    int enqueueDetail(model::comic comic);
    int enqueueImageDownload(const std::string& url, const std::string& localPath, site::SiteId siteId);
    int enqueueImageResolve(model::comic comic, int page, bool thumb);
    // Atomically replace the speculative window and enqueue the visible
    // reader page so the current page is never stuck behind new prefetches.
    int enqueueReaderPage(model::comic comic, int page,
                          const std::vector<int>& prefetchPages);
    // Replace the pending reader-prefetch window. At most five unique pages
    // are accepted, and speculative work never evicts other queued jobs.
    std::vector<int> retargetReaderPrefetch(const model::comic& comic,
                                            const std::vector<int>& pages);
    // Remove queued reader-prefetch work when leaving or reopening the reader.
    void cancelReaderPrefetch();
    // G5 (t_41a1cfee): full-gallery download manager page job (cache-first
    // resolve + streaming download; only dlmgr::Manager enqueues/polls it).
    int enqueueDownloadPage(model::comic comic, int page);

    // ---- completion polling (main thread, NON-BLOCKING) -------------------
    // Pops the first completed result of `kind`; false when none is ready.
    // Never blocks: the UI calls this once per frame from a Plutonium render
    // callback. Consumers discard results whose seq they don't wait for.
    bool poll(JobKind kind, Result& out);

    // ---- inspection (tests) ------------------------------------------------
    size_t pendingCount();   // queued-but-not-started jobs
    size_t doneCount();      // completed-but-unpolled results
    // G5 (t_41a1cfee): true while the job is queued or in flight; false
    // once it is purged, backlog-dropped or completed (a completed job
    // stays "inactive" even while its result waits to be polled - the
    // download manager consumes its own results before it reconciles, so
    // this never races a delivered result). The manager reconciles its
    // outstanding-job tracking against this: a vanished page job re-enters
    // the plan instead of eating the queue-depth budget forever.
    bool jobActive(int seq);

}
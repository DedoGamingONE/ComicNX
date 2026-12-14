#pragma once

#include "comicnx.hpp"
#include <Swurl.hpp>
#include "fs.hpp"
#include "site.hpp"
#include "model.hpp"

// Device-side fetch plumbing — see source/web.cpp for the D1 (t_1f847469)
// notes. All PURE logic (URL builders, JSON mappers, response
// classification, display-header derivation) lives in search_path.hpp now,
// host-unit-tested against recorded live API responses. What stays here is
// the swurl/filesystem edge — and per D1 every entry point runs ONLY on the
// netq worker thread, never on the UI/input/render thread.
namespace web {
    // Fetch a listing URL. The returned page carries an EXPLICIT fetchStatus
    // (RC-2: transport error / 429 / other non-200 / parse failure / empty
    // envelope are all distinct — no more silent empty pages).
    model::page getComics(std::string url);
    // Resolve (and download if needed) one comic page's local path.
    // CACHE-FIRST (C8-fix); may issue paced GETs (e-hentai resolution chains).
    std::string getPath(model::comic comic, int page, bool thumb);
    // D1 pure cache probes (NO network): the local path when the listing
    // thumbnail / detail cover is already cached, "" otherwise. The UI uses
    // these to decide sync-load vs async-fetch without ever blocking I/O.
    std::string findCachedThumb(model::comic comic);
    std::string findCachedCover(model::comic comic);
    // UI-thread, cache-only probe for one full-resolution page. Uses the same
    // validated image-signature lookup as getPath(), with no network access.
    std::string findCachedPage(const model::comic& comic, int page);
    // UI-thread, cache-only probe. True only when every known gallery page
    // has a completed cache file; unknown totals and partial galleries are false.
    bool hasAllCachedPages(const model::comic &comic);
    // LEGACY (pre-D1 synchronous cover resolve+download). Kept for call
    // sites that predate the async UI; new code uses findCachedCover +
    // netq image jobs instead.
    std::string getCoverPath(model::comic comic);
    bool fetchComicDetail(model::comic &comic);
    // Downloads url to fileName. `site` selects the adapter whose
    // minRequestIntervalSeconds() throttle paces this request — the signed
    // e-hentai image GET must be paced together with the show/grid-page
    // resolution that produced it (C8-fix review finding 1). Adapters with a
    // 0 interval (nhentai) are unaffected.
    bool downloadFile(std::string url, std::string path, site::SiteId siteId);
    // G5 (t_41a1cfee): outcome of one full-gallery download page job. The
    // netq DL_PAGE executor maps this onto netq::Result and the download
    // manager onto downloads::Scheduler::Outcome (transportOk is derived
    // app-wide from transportError.empty(); httpStatus 0 means no HTTP
    // response - a transport failure OR a resolve failure that never
    // reached the transport).
    struct pageDownload {
        std::string path;            // final cached path on success; "" on failure
        bool transportOk = true;     // false = curl-level failure
        long httpStatus = 0;         // HTTP response code (0 = none)
        std::string transportError;  // curl-level failure text (empty = none)
        // G5-rework (t_78b5136b, re-count rework t_269bace8): the adapter
        // holds explicit END-OF-GALLERY proof for this comic, BOUND TO THE
        // EXACT COUNT it proved (a parsed grid-chain clamp at that count;
        // a later high-water advance supersedes it). 0 = no proof. Only
        // ever set alongside a resolve failure; a transport/HTTP/parse
        // failure keeps it 0 so the scheduler retries instead of settling
        // an unknown total on a failure that is not proof.
        int endProofCount = 0;
    };
    // The download manager's per-page job: cache-first resolve + STREAMING
    // download into <page>.part (the swurl file sink - bounded chunk buffer
    // only, the Switch memory envelope), renamed onto <page><ext> ONLY on
    // a 200 + successful rename (a partial or an error body never
    // masquerades as a cached page; any non-success deletes the partial).
    // A cache hit returns with zero network requests - the resume replay
    // relies on exactly that. Runs ONLY on the netq worker thread; the
    // image GET is paced by the adapter's throttle like every other
    // outbound request (C8-fix rule).
    pageDownload downloadPage(model::comic comic, int page);
    void onProgressChanged(swurl::WebRequest * request, double progress);
    void onCompleted(swurl::WebRequest * request);
    void onError(swurl::WebRequest * request, std::string error);
}
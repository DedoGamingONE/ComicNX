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
    // G5 (t_41a1cfee): the download manager's per-page job - resolve +
    // STREAM one full-gallery page into its cache slot. Cache-first (a
    // cached page costs zero network, so the resume replay never re-fetches
    // it); on a miss the adapter resolves the URL and the image GET streams
    // through the swurl file sink into <page>.part, renamed onto
    // <page><ext> only on success (a partial never masquerades as a cached
    // page). Returns the final path, "" on failure. Runs ONLY on the netq
    // worker thread; the image GET is paced like every other outbound
    // request (C8-fix rule).
    std::string downloadPage(model::comic comic, int page);
    void onProgressChanged(swurl::WebRequest * request, double progress);
    void onCompleted(swurl::WebRequest * request);
    void onError(swurl::WebRequest * request, std::string error);
}
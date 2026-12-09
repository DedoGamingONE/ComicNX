#pragma once

#include <string>
#include <vector>
#include "model.hpp"

// E-Hentai lo-fi HTML parsing — pure std::string in / model out, no libnx or
// network dependencies, so it can be unit-tested on a host against captured
// probe HTML (see source/site_eh.cpp for the live-verified HTML contract).
//
// The lo-fi markup is semi-stable by nature (design card risk note); everything
// site-specific about parsing lives in this one module.
namespace site {
namespace eh {
    std::string trim(const std::string& s);
    std::string decodeEntities(const std::string& s);
    std::string encodeQuery(const std::string& q);
    // "YYYY-MM-DD HH:MM" (lo-fi posted dates, UTC) -> unix seconds; 0 on failure
    uint64_t parsePostedDate(const std::string& s);
    // image file extension (.jpg/.png/.gif/.webp) for a URL; ".webp" fallback
    std::string extFromUrl(const std::string& url);
    // cursor-based pagination marker: <a href="...&next={cursor}">Next Page ></a>
    bool hasNextPage(const std::string& html);
    // extract the `next=` cursor value from a lo-fi search page; false if absent
    bool nextPageCursor(const std::string& html, std::string& cursorOut);
    // parse one lo-fi search results page; appends rows to out, returns row count.
    // A row is only emitted when it carries a gallery link + title + cover image.
    int parseSearchPage(const std::string& html, std::vector<model::comic>& out);
    // parse a lo-fi gallery grid page (/lofi/g/{gid}/{token}/[k]):
    // collects per-page show tokens in page order; *maxPageSeenOut receives the
    // highest page number present (grid pages clamp at the gallery end, which is
    // how the caller detects "no more tokens")
    void parseGalleryPageTokens(const std::string& html, long long gid,
                                std::vector<std::string>& tokensOut, int* maxPageSeenOut);
    // parse a lo-fi show page (/lofi/s/{token}/{gid}-{page}): extracts the
    // signed full-page image URL from <img id="sm" src="...">; false when the
    // page is an error/`Invalid page.` body
    bool parseShowPageImage(const std::string& html, std::string& urlOut);

    // ---- C8-fix (t_c1af1465): pure helpers, host-unit-tested -------------
    //
    // Pacing decision (review finding 1). EVERY outbound request an adapter
    // issues — its own httpGet() AND the signed image GET that
    // web::downloadFile() fires — must be paced by minRequestIntervalSeconds().
    // This is the pure decision both paths share: given seconds elapsed since
    // the previous request and the adapter's minimum interval, return how
    // many microseconds to sleep before issuing the next one (0 = go now).
    // Formula matches the original on-device throttle exactly:
    // floor((interval - elapsed) * 1e6) + 1000us scheduling slack.
    long long throttleSleepMicroseconds(double elapsedSeconds,
                                        double minIntervalSeconds);

    // Cache lookup strategy (review finding 2). getPath() must check the
    // per-site cache BEFORE resolving remote URLs — for e-hentai a page URL
    // costs a grid-page + show-page GET each, and a cached page has to stay
    // usable offline. The cached file's extension is only known after URL
    // resolution, so the lookup probes every image extension the app
    // recognizes for the slot's filename base instead.
    // Extensions in deterministic probe order; ".jpeg" is kept as a legacy
    // alias of ".jpg" (extFromUrl normalizes .jpeg -> .jpg, so new caches
    // never use it, but older/foreign caches might).
    const std::vector<std::string>& cacheExtensions();
    // Ordered candidate paths for one cache slot: dir + base + ext for every
    // cacheExtensions() entry. `base` is the extension-less cache filename
    // (e.g. "12" for page 12, "3t" for the page-3 thumbnail). A `dir` without
    // a trailing '/' gets one appended.
    std::vector<std::string> cacheCandidates(const std::string& dir,
                                             const std::string& base);
    // First existing candidate, in cacheExtensions() order, or "" when none
    // exist. `exists` mirrors fs::fileExists (kept a template so the host
    // tests can run the strategy against a fake set).
    template<typename ExistsFn>
    std::string findCachedPath(const std::string& dir, const std::string& base,
                               ExistsFn exists) {
        std::vector<std::string> cands = cacheCandidates(dir, base);
        for (size_t i = 0; i < cands.size(); i++)
            if (exists(cands[i])) return cands[i];
        return std::string();
    }
}}
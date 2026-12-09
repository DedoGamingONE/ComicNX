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
}}
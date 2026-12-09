#pragma once

// Pure, host-unit-testable logic of the listing/search path (D1, card
// t_1f847469). Everything in this module is the exact C++ that ships on the
// Switch: the device code (web.cpp, the site.cpp adapters, the UI layouts)
// calls these functions, and the host tests (tests/search_path_test.cpp)
// feed recorded live API responses through the same code. No libnx/swurl/
// Plutonium runtime dependency — only model.hpp + vendored rapidjson +
// site_eh.hpp — so it compiles off-device.
//
// Root causes addressed (full analysis in the card's root-cause comment):
//  RC-1: all network I/O was synchronous on the UI thread with no curl
//        timeouts -> fixed device-side by the netq worker queue + bounded
//        swurl timeouts; this module keeps the pure half testable.
//  RC-2: every failure mode collapsed into a silently empty page (and the
//        HTTP status was read uninitialized after transport errors) -> the
//        fetchStatus classification below makes each failure explicit.

#include <string>
#include "model.hpp"
#include "site_eh.hpp"

namespace searchpath {

    // ---------------------------------------------------------------------
    // Endpoint constants (moved verbatim from web.hpp so this module — and
    // its host tests — stay free of the swurl-dependent header).
    // ---------------------------------------------------------------------
    // CDN hosts (verified 2026-12-08 still serving the v2 path formats, HTTP 206:
    // t.nhentai.net/galleries/<media_id>/thumb.webp, .../thumb.jpg.webp, .../cover.jpg;
    // i.nhentai.net/galleries/<media_id>/<n>.jpg). The sanctioned alternative is
    // GET /api/v2/config -> image_servers i1-i4 / thumb_servers t1-t4; the old
    // unnumbered hosts are kept per the C11 design contract (minimal change).
    // NOTE: cover.jpg is served by the THUMB hosts — i.nhentai.net drops the
    // connection on cover paths (3/3 probe failures), so covers use FORMAT_THUMB.
    inline const std::string FORMAT_THUMB = "https://t.nhentai.net/galleries/";
    inline const std::string FORMAT_IMG = "https://i.nhentai.net/galleries/";
    // nhentai v2 API (https://nhentai.net/api/v2/docs). The legacy /api/galleries/*
    // paths are dead: HTTP 403 "Use new API https://nhentai.net/api/v2/docs".
    // Query strings are appended by the builders below.
    inline const std::string FORMAT_API_V2 = "https://nhentai.net/api/v2/";
    inline const std::string FORMAT_GALLERIES = "https://nhentai.net/api/v2/galleries";   // list; detail = FORMAT_GALLERIES + "/" + id
    inline const std::string FORMAT_SEARCH = "https://nhentai.net/api/v2/search";         // ?query=&page=&sort=date|popular|...
    inline const std::string FORMAT_TAGGED = "https://nhentai.net/api/v2/galleries/tagged"; // ?tag_id=&page=&per_page=
    inline const std::string FORMAT_EH_LOFI = "https://e-hentai.org/lofi/";

    // ---------------------------------------------------------------------
    // Input normalization (swkbd -> wire format)
    // ---------------------------------------------------------------------
    // Spaces become '+' (the wire separator both sites decode as space —
    // verified live 2026-12-09: nhentai "hot+spring" == "hot%20spring").
    // Leading/trailing whitespace is trimmed; empty input is rejected.
    // Replaces the sizeof()-on-a-std::string loop that used to live in
    // MainLayout::getInput (UB past the NUL) with a size()-bounded scan.
    bool normalizeInput(const std::string &raw, std::string &out);

    // Manual tag search (issue #5): no tag id, so the query uses the
    // "tag:<name>" search syntax. nhentai processes the prefix (tag:yuri ->
    // 35,749 hits vs 38,785 plain, 2026-12-09); e-hentai ignores the unknown
    // namespace and degrades to full-text (identical gids to plain search —
    // also 2026-12-09), which still returns results.
    std::string manualTagQuery(const std::string &normalizedName);

    // ---------------------------------------------------------------------
    // Listing request construction
    // ---------------------------------------------------------------------
    struct listingRequest {
        std::string query;  // "" = browse all; full-text; or "tag:<name>"
        int pageNo = 1;
        bool popular = false;
        int tagId = -1;     // >= 0: picked tag -> nhentai /galleries/tagged
    };

    // mode/searchString/searchTag -> listingRequest (MainLayout's old
    // loadPage() switch, pure). TAG with id >= 0 keeps name+id; TAG with
    // id < 0 (manual, issue #5) becomes the "tag:<name>" query.
    listingRequest listingRequestFor(model::searchMode mode,
                                     const std::string &searchString,
                                     const model::tag &searchTag);

    // nhentai v2 listing URL (C11 endpoints). per_page=25 matches the grid
    // page size and is passed explicitly for the /galleries endpoints.
    std::string nhentaiListingUrl(const listingRequest &req);

    // e-hentai lo-fi listing URL. pageNo > 1 replays the cursor emitted by
    // page pageNo-1; an empty cursor means "not cached yet" (the adapter
    // decides what to do — see EhAdapter::search).
    std::string ehListingUrl(const listingRequest &req, const std::string &cursor);

    // ---------------------------------------------------------------------
    // Response classification (RC-2: no more silent empty pages)
    // ---------------------------------------------------------------------
    // transportOk: false when curl itself failed (timeout/DNS/reset/abort —
    // the old code read an uninitialized statusCode on this path).
    // httpStatus: the HTTP response code (meaningless when !transportOk).
    model::fetchStatus classifyFetch(bool transportOk, long httpStatus);

    // Bounded, human-readable one-liner for the UI error/empty line.
    std::string statusMessage(model::fetchStatus st, long httpStatus);

    // ---------------------------------------------------------------------
    // nhentai v2 JSON parsing (mappers moved verbatim from web.cpp — the
    // guarded-access helpers are kept exactly as C11 shipped them)
    // ---------------------------------------------------------------------
    model::FType getFtype(const std::string &path);

    // Full listing response body ({"result":[...], num_pages, ...}) -> page.
    // Sets page.status: PARSE_ERROR on bad JSON / error documents,
    // NO_RESULTS on a valid empty envelope, OK otherwise.
    model::page parseGalleryListBody(const std::string &jsonBody);

    // Gallery detail body (GET /api/v2/galleries/{id}) -> comic (detail
    // mapper). false on unparseable / error documents.
    bool parseGalleryDetailBody(const std::string &jsonBody, model::comic &out);

    // Merge detail over a list-derived comic; detail wins where present
    // (fetchComicDetail's old merge rule, pure).
    void mergeComicDetail(model::comic &base, const model::comic &detail);

    // ---------------------------------------------------------------------
    // Display header (displayPage's top text, pure)
    // ---------------------------------------------------------------------
    // "all sort by: date (page: 1/5)"-style header. searchTag is only read
    // in TAG mode (its bare name — the "tag:" prefix is query-only).
    // maxPage <= 0 renders "(page: N)" without the total (loading state).
    // The old displayPage loop iterated sizeof(std::string) (the struct
    // size!) over the query instead of its length — UB; this is size()-
    // bounded and keeps the '+'-to-space display conversion.
    std::string listingHeader(model::searchMode mode,
                              const std::string &searchString,
                              const model::tag &searchTag,
                              bool popular, int page, int maxPage);
}
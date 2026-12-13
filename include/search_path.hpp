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
#include "site.hpp" // SiteId only (host-pure declarations; the adapter impl
                    // lives in the device-side site.cpp): the sort-toggle
                    // decision below is site-aware, and site.hpp adds no
                    // swurl/Plutonium dependency to this pure module.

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
    // NOTE: cover.jpg is served by the THUMB hosts; build its URL with
    // nhentaiThumbUrl because v2 API paths already include "galleries/".
    inline const std::string FORMAT_THUMB = "https://t.nhentai.net/";
    inline const std::string FORMAT_IMG = "https://i.nhentai.net/galleries/";
    // Build a thumbnail/cover CDN URL from either an API path
    // ("galleries/<id>/...") or a legacy media path ("<id>/...").
    std::string nhentaiThumbUrl(const std::string& path);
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
        // G4 (hide-AI, t_509ca024): the persisted hide_ai_generated setting.
        // e-hentai turns it into the server-side f_search exclusion term
        // (ehListingUrl, G0 appendix B probes); nhentai's browse-all surface
        // does NOT honor a negative-only query (G0 appendix C), so its
        // adapter filters client-side at the seam instead - the flag rides
        // along so both adapters receive the uniform request shape.
        bool aiExclude = false;
        // v2.1.0: e-hentai uses a server-side language term plus backstop;
        // nhentai uses the pinned id for browse-all and filters other modes.
        bool englishOnly = false;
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
    // aiExclude appends the "-ai_generated" exclusion term to f_search (G0
    // appendix B: the anonymous lo-fi surface honors the term alone and
    // combined with a positive term; site::eh::encodeQuery passes '-' and
    // '+' through untouched). The cursor joins the same query string with
    // '&' whenever f_search is present, including the aiExclude-only
    // empty-query case.
    std::string ehListingUrl(const listingRequest &req, const std::string &cursor);

    // ---------------------------------------------------------------------
    // G4 hide-AI-generated filter (pure predicate seam, card t_509ca024)
    // ---------------------------------------------------------------------
    // Pinned nhentai tag id for the "ai generated" tag, verified live
    // 2026-12-11 via GET /api/v2/tags/ids?ids=145703 -> name "ai generated",
    // slug "ai-generated" (G0 design doc appendix C). v2 LIST items carry
    // tag_ids without names, so the nhentai-side predicate consumes ids;
    // e-hentai lo-fi rows carry full tag tables, so its backstop predicate
    // consumes names (e-hentai tag ids are client-side FNV hashes, not
    // server ids). If nhentai ever re-tags the class the pinned id changes
    // and the nhentai filter degrades to a no-op; re-verify with the probe
    // command above (G0 documents the degradation as accepted).
    inline constexpr int kAiGeneratedTagId = 145703;
    // The e-hentai lo-fi tag-table name for the same class, matched in any
    // namespace (appendix B probe 1 found it under namespace "other").
    inline const char kAiGeneratedTagName[] = "ai generated";

    // name form (e-hentai rows): true when any parsed tag carries the
    // "ai generated" name (trimmed, case-insensitive; any namespace).
    bool hasAiTagByName(const model::comic &c);
    // id form (nhentai list items): true when the item's tag_ids contain
    // the pinned id, or a named tag carries it (detail-enriched comics).
    bool hasAiTagById(const model::comic &c);
    // either form: the uniform seam predicate. Both forms agree on
    // enriched comics (they carry the id AND the name).
    bool isAiGenerated(const model::comic &c);
    // In-place listing filters: drop every comic the form matches, keep
    // the survivors in order (stable), return the dropped count. The
    // adapters call their site's form: EhAdapter the name form (server-
    // side exclusion is primary, this is the leak backstop), NhentaiAdapter
    // the id form (client-side IS the mechanism there).
    int filterAiGeneratedByName(std::vector<model::comic> &comics);
    int filterAiGeneratedById(std::vector<model::comic> &comics);

    // v2.1.0 English-only browse filter. E-hentai rows have tag names but
    // not server ids; nhentai v2 list items carry tag_ids.
    inline constexpr int kEnglishTagId = 12227;
    inline const char kEnglishTagName[] = "english";
    bool hasEnglishTagByName(const model::comic &c);
    bool hasEnglishTagById(const model::comic &c);
    bool isEnglish(const model::comic &c);
    int filterEnglishByName(std::vector<model::comic> &comics);
    int filterEnglishById(std::vector<model::comic> &comics);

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

    // ---------------------------------------------------------------------
    // v2.1.0 global sort decision (card t_e6a4c12c)
    // ---------------------------------------------------------------------
    // The owner wants sort applied globally, not only inside a search.
    // Live re-probe 2026-12-13 (anonymous; tools/probe_sort_support.py,
    // full evidence on-card):
    //  * nhentai: /api/v2/galleries (the empty-query browse) documents
    //    only page+per_page (OpenAPI spec /api/v2/openapi.json) and every
    //    sort variant (date/popular/popular-week/bogus/empty) returned the
    //    IDENTICAL 25-item sequence; /api/v2/search documents and honors
    //    the sort enum but rejects an empty query (HTTP 400, "String
    //    should have at least 1 character"), so it cannot carry the
    //    browse; /galleries/popular is a fixed 5-item feed that ignores
    //    the page params.
    //  * e-hentai: lo-fi ignores orderby/sort (7 variants, identical
    //    25-gid sequences) and carries no sort UI; the anonymous main site
    //    has no sort inputs either; api.e-hentai.org/api.php rejects the
    //    globaledsearch method outright ("Unsupported method provided")
    //    and is POST-only regardless.
    // Positive control: nhentai /search and /galleries/tagged DO honor the
    // documented sort enum (live reorders verified 2026-12-13) - the only
    // places sort applies, and the shipped URL builders already wire both
    // (nhentaiListingUrl appends &sort=popular for search and tagged).
    // So a global sort is not wireable without faking it client-side over
    // paginated results (forbidden by the card): the ALL-mode toggle stays
    // blocked and this pure decision builds the honest dialog instead (the
    // G2 saveDialogFor pattern).
    struct sortToggleDecision {
        bool blocked = false; // true: show the dialog, leave the toggle as-is
        std::string title;    // dialog title when blocked
        std::string body;     // dialog body when blocked (multi-line,
                              // ASCII-only, longest line <= 64 chars;
                              // pinned byte-exact by tests and by the
                              // dialog-geometry suite)
    };

    // mode/site -> the popular-toggle decision. Only the ALL browse blocks
    // (neither site's browse API honors sort there); SEARCH/TAG pass
    // through (the toggle proceeds exactly as it shipped). An unknown site
    // id falls back to the e-hentai text, consistent with the
    // site::adapterFor fallback.
    sortToggleDecision sortToggleFor(model::searchMode mode, site::SiteId siteId);
}
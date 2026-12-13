#pragma once

#include <string>
#include "model.hpp"
#include "site.hpp"

// G3 (t_50b5ae3b): pure listing-thumbnail policy for the v2.0.0 thumbnail
// unification (docs/feature_design_v2.md section 2).
//
// Same module shape as site_eh / search_path: pure C++17 in, decision out,
// no libnx/swurl/Plutonium runtime dependency, host-unit-tested under
// tests/ before device time (tests/thumb_policy_test.cpp). The module owns
// the two pure decisions the list-view thumbnail path makes per row:
//
//   1. ELIGIBILITY: can this row resolve a listing thumbnail URL from data
//      it already carries? It mirrors the per-site adapter thumbnailUrl()
//      capability so the RichMenu icon gate is never looser than what the
//      adapter can actually resolve (a stricter gate is safe: it only saves
//      requests; a looser one would enqueue doomed fetches).
//   2. CACHE KEYING: listing thumbnails share ONE scheme for both sites:
//      comics/<site>/<id>/1t.<ext> (the "1t" slot rule; the extension is
//      decided by site::eh::extFromUrl at download time). web::findCachedThumb
//      and web::getPath consume these rules so the cache probe and the
//      downloader can never drift apart.
//
// The graceful fallback is the composition of these rules: an ineligible row
// is TEXT_ONLY (zero requests, renders text-only); an eligible row with a
// cache hit loads locally (zero network); an eligible row without one
// enqueues the async paced fetch (e-hentai: the ehgt.org cover URL costs
// zero resolve requests) and stays text-only until the result arrives, or
// forever if the fetch fails (the D1 null-icon guard).
namespace thumbpolicy {
    // Slot-base rule for cached image files (spec section 2.3). Listing
    // thumbnails ARE page-1 thumbnails and share the "1t" base; reader
    // pages use "<page>" and page-thumb jobs "<page>t" (web::getPath).
    const char* const LISTING_THUMB_BASE = "1t";

    // Cache-slot base for one (page, thumb) pair; page < 1 clamps to 1.
    // cacheSlotBase(1, true) == LISTING_THUMB_BASE always.
    std::string cacheSlotBase(int page, bool thumb);

    // Per-site cache subdirectory segment under comics/ (the cache-dir half
    // of site::siteDir). Only SITE_EHENTAI maps to "ehentai"; every other
    // value (including the model's default 0) maps to "nhentai", mirroring
    // the historical site::siteDir mapping exactly. site::siteDir delegates
    // here so the cache-keying rule has a single source of truth.
    const char* siteCacheDirName(int site);

    // Full cache dir for one comic's images:
    //   sdmc:/switch/ComicNX/comics/<siteCacheDirName(site)>/<id>/
    std::string comicCacheDir(const model::comic& comic);

    // Cache path a listing thumbnail downloads to for one row:
    //   comicCacheDir(comic) + LISTING_THUMB_BASE + extFromUrl(thumbUrl)
    // The extension comes from the thumb URL at download time (ehgt thumbs
    // are webp; nhentai v2 thumbs webp/jpg, including double extensions),
    // and the result is always one of the site::eh::cacheExtensions()
    // probe extensions, so a file the downloader wrote is always findable
    // by the cache probe (host-tested agreement).
    std::string listingThumbCachePath(const model::comic& comic, const std::string& thumbUrl);

    // ELIGIBILITY decision (spec section 2.1), generalizing the old
    // "mediaId non-empty" RichMenu gate:
    //   nhentai (site 0, the model default): thumbnailPath non-empty (the
    //     v2 CDN path, zero requests), else the legacy per-page scheme:
    //     mediaId non-empty AND mediaFType carries index 2 AND that entry
    //     is not UNSUPPORTED (an ".unsupported" suffix is not a resolvable
    //     thumbnail URL, so such rows stay text-only instead of enqueuing
    //     a doomed fetch; the adapter would build exactly that dead URL).
    //   e-hentai (site 1): thumb non-empty (the ehgt.org listing cover,
    //     zero resolve requests), else the page-1 chain: comic.id is a
    //     positive integer gid AND token non-empty (EhAdapter::thumbnailUrl
    //     falls back to pageImageUrl(comic, 1, ...), which needs exactly
    //     those two fields).
    bool resolveListThumbEligibility(const model::comic& comic);

    enum class ListThumbDecision {
        TEXT_ONLY,   // ineligible: never fetch, render the row text-only
        SHOW_CACHED, // a cached listing-thumb file exists: load it, no network
        FETCH        // eligible, nothing cached: enqueue the async resolve
    };

    // The per-row decision the list view makes on (re)load. Eligibility is
    // the master gate: an ineligible row is TEXT_ONLY even when a stale
    // cache file exists (the render gate would not draw it anyway). Among
    // eligible rows the cache wins (cache-first, C8-fix rule).
    ListThumbDecision listThumbDecision(const model::comic& comic, bool cacheHit);

    // True when the leading bytes identify a supported cache image: JPEG,
    // PNG, GIF87a/GIF89a, or WebP. Rejects empty and HTML error bodies.
    bool hasImageMagic(const std::string& bytes);

    // A download is cacheable only after successful transport, HTTP 200, and
    // a supported image signature in the response body.
    bool imageResponseAccepted(bool transportOk, long httpStatus,
                               const std::string& body);

    // Shared guard for applying an asynchronous image to a UI slot.
    bool shouldApplyImageResult(bool pending, bool sequenceMatches,
                                bool resultOk, bool imageFileValid);
}
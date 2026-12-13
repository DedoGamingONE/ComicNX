#pragma once

#include <string>
#include "model.hpp"

// Per-site adapter seam (C8-design contract, t_82f50250 comment #5).
//
// The app used to talk to nhentai directly through two seams:
//   - web::getComics(url)   (listing/search fetch)
//   - web::getPath(...)     (per-file download URL construction)
// Both now route through a site::ISiteAdapter so more than one site can be
// supported. The nhentai adapter wraps the legacy JSON-API code; the e-hentai
// adapter parses the lo-fi HTML + resolves short-TTL signed page URLs.
namespace site {
    enum SiteId {
        SITE_NHENTAI = 0,
        SITE_EHENTAI = 1
    };
    const char* siteName(SiteId id);
    // per-site cache subdirectory under sdmc:/switch/ComicNX/comics/
    const char* siteDir(SiteId id);

    struct ISiteAdapter {
        virtual ~ISiteAdapter() {}
        virtual const char* name() = 0;
        // listing/search -> model::page (pageNo >= 1; popular = optional sort
        // hint; empty query = browse "all"). Adapters that cannot honor a hint
        // must ignore it, not fail.
        // tagId (added by the C8-integrate merge): >= 0 when the listing came
        // from a comic's tag list, so the nhentai adapter can use its v2
        // /galleries/tagged endpoint; -1 otherwise (plain browse, full-text
        // search, or the manual "tag:<name>" query syntax). Adapters without a
        // tag-id surface (e-hentai lo-fi search is name-based) ignore it.
        // aiExclude (G4, card t_509ca024): the persisted hide_ai_generated
        // setting. e-hentai turns it into the server-side f_search exclusion
        // term (G0 appendix B probes: honored alone and combined); nhentai's
        // v2 API does NOT honor a negative-only query (G0 appendix C), so its
        // adapter filters the parsed rows client-side at this seam instead.
        // Default false keeps every pre-G4 caller source-compatible; adapters
        // without a mechanism must ignore it, not fail.
        // englishOnly (v2.1.0) is server-side where the site supports the
        // positive language tag; otherwise adapters filter parsed rows.
        virtual model::page search(const std::string& query, int pageNo, bool popular, int tagId = -1, bool aiExclude = false, bool englishOnly = false) = 0;
        // resolve the download URL for one full page; MAY issue HTTP GETs to
        // resolve it; returned URL must be downloaded immediately (may be a
        // short-TTL signed URL, so never persist it)
        virtual bool pageImageUrl(model::comic& comic, int page, std::string& urlOut) = 0;
        // URL for listing thumbnail; false -> render without thumbnail
        virtual bool thumbnailUrl(model::comic& comic, std::string& urlOut) = 0;
        // client-side throttle this adapter must observe between successive requests
        virtual double minRequestIntervalSeconds() = 0;
        // Block until the next outbound request is legal under
        // minRequestIntervalSeconds(). The adapter's own httpGet() calls the
        // throttle internally; requests the adapter does NOT issue itself —
        // notably the short-TTL signed image GET that web::downloadFile()
        // fires after pageImageUrl() resolved it — must call pace() too, so
        // resolution and download can never run back-to-back (C8-fix review
        // finding 1). Default: no-op for adapters that don't pace.
        virtual void pace() {}
        // G5 (t_41a1cfee): the highest gallery page the adapter's resolution
        // chain has SEEN so far (0 = unknown / no chain state). e-hentai
        // learns it from the gallery-grid token chain (grid pages clamp at
        // the gallery end); adapters without such a chain keep the default.
        // The download manager applies it as a lower bound for manifest
        // items added with pages == 0 (spec section 4: the count is learned
        // from the first resolve pass). Runs on the netq worker thread.
        virtual int learnedPageCount(model::comic& comic) { (void)comic; return 0; }
        // G5-rework (t_78b5136b, re-count rework t_269bace8): explicit
        // END-OF-GALLERY proof, BOUND TO THE COUNT IT PROVED. Returns the
        // exact page count a successfully fetched AND parsed grid-chain
        // response showed the chain clamped at (it carried tokens but no
        // page beyond the known high-water mark); 0 = no proof. A later
        // high-water advance SUPERSEDES the prior proof (the adapter drops
        // it), so a returned count always matches the current high-water
        // mark. Transport failures, HTTP failures and parse failures must
        // NEVER report proof - they are retryable failures, not the end of
        // the gallery. The download scheduler settles an unknown total
        // ONLY on this count (carried through web::pageDownload /
        // netq::Result / Scheduler::Outcome) and only when it equals every
        // learned count - a proof from a LOWER count is stale and is
        // rejected. Adapters without a learning chain keep the default 0.
        // Runs on the netq worker thread.
        virtual int endOfGalleryProvenCount(model::comic& comic) { (void)comic; return 0; }
    };

    // stable adapter instances; adapterFor never returns null (falls back to e-hentai)
    ISiteAdapter* adapterFor(SiteId id);
    ISiteAdapter* active();
    void setActive(SiteId id);
    // D1: the active site's id (the UI enqueues netq jobs per site; pointer
    // identity against adapterFor() also works, but an explicit id keeps the
    // enqueue sites honest).
    SiteId activeId();
}
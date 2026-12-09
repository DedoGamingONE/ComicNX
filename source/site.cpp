// Site adapters (C8-impl, t_45863e40) — implements the site::ISiteAdapter
// contract from the C8-design card (t_82f50250 comment #5).
//
//  * NhentaiAdapter wraps the nhentai JSON-API code that used to live inline
//    in web.cpp/MainLayout.cpp. C8-integrate merge note: C11's v2 API
//    migration is folded in here — URLs are built from the web::FORMAT_* v2
//    constants (the legacy /api/galleries/* paths 403), including the
//    /galleries/tagged endpoint for tag-id listings and the manual "tag:"
//    search-query syntax (issue #5). The '+'-separated query wire format is
//    preserved.
//  * EhAdapter implements E-Hentai over the anonymous lo-fi HTML surface:
//      - listing/search: https://e-hentai.org/lofi/ HTML rows (25/page).
//        Lo-fi pagination is CURSOR-based only (`next={gid}`; p=N is ignored —
//        re-probed 2026-12-08), so the adapter caches the cursor each result
//        page emits and replays it for the following pageNo, which keeps the
//        UI's linear next/prev navigation working within a query session.
//      - per-page image URLs: each gallery page has its OWN show token, only
//        published on the gallery grid page /lofi/g/{gid}/{token}/[k] (20
//        tokens per request, clamped at the gallery end). Tokens are fetched
//        lazily and cached per gid; then /lofi/s/{token}/{gid}-{page} yields
//        the short-TTL signed image URL (keystamp expiry ~10 min — re-probed),
//        which web::getPath downloads immediately.
//      - the official JSON API (api.e-hentai.org/api.php) is POST-body-only
//        ("Empty JSON Request" on GET — re-probed) and swurl sends no POST
//        body, and lo-fi already carries every field the app models
//        (title/cover/pages/date/category/namespaced tags), so the API is not
//        used at all. This is a deliberate, evidence-backed deviation from the
//        design's recommended gdata step.
#include "site.hpp"
#include "site_eh.hpp"
#include "web.hpp"
#include "fs.hpp"
#include "comicnx.hpp"

#include <Swurl.hpp>
#include <switch.h>

#include <chrono>
#include <cctype>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace site {

const char* siteName(SiteId id) { return id == SITE_EHENTAI ? "e-hentai" : "nhentai"; }
const char* siteDir(SiteId id)  { return id == SITE_EHENTAI ? "ehentai" : "nhentai"; }

namespace {

// shared throttle + synchronous GET plumbing (swurl blocks; the app's UI thread
// already blocks on web::getComics/downloadFile, so this is consistent).
// The throttle decision itself lives in the pure, host-unit-tested
// eh::throttleSleepMicroseconds(); pace() exposes it so requests the adapter
// does not issue itself (web::downloadFile's signed image GET) are paced by
// the SAME per-adapter state — C8-fix review finding 1.
class HttpAdapterBase : public ISiteAdapter {
    public:
        void throttle() {
            double interval = minRequestIntervalSeconds();
            if (interval <= 0.0) return;
            auto now = std::chrono::steady_clock::now();
            if (_lastRequest.time_since_epoch().count() != 0) {
                double elapsed = std::chrono::duration<double>(now - _lastRequest).count();
                long long us = eh::throttleSleepMicroseconds(elapsed, interval);
                if (us > 0)
                    svcSleepThread((u64)us * 1000ULL);
            }
            _lastRequest = std::chrono::steady_clock::now();
        }
        // ISiteAdapter seam: block until the next outbound request is legal.
        // web::downloadFile() calls this before its swurl GET so the image
        // download shares this adapter's throttle state with httpGet().
        void pace() override { throttle(); }
        bool httpGet(const std::string& url, std::string& bodyOut) {
            throttle();
            swurl::WebRequest* request = new swurl::WebRequest(url);
            swurl::SessionManager::makeRequest(request);
            long status = request->response.statusCode;
            bodyOut = request->response.rawResponseBody;
            delete request; // makeRequest has returned; swurl keeps no ref past it
            if (status != 200) {
                PRINTF("WARN: %s: GET %s -> %ld\n", name(), url.c_str(), status);
                return false;
            }
            return true;
        }
    private:
        std::chrono::steady_clock::time_point _lastRequest{};
};

bool parseGid(const std::string& s, long long* out) {
    if (s.empty()) return false;
    for (size_t i = 0; i < s.size(); i++)
        if (!isdigit((unsigned char)s[i])) return false;
    *out = strtoll(s.c_str(), nullptr, 10);
    return *out > 0;
}

// ---------------------------------------------------------------- nhentai ---
class NhentaiAdapter : public HttpAdapterBase {
    public:
        const char* name() override { return "nhentai"; }

        model::page search(const std::string& query, int pageNo, bool popular, int tagId) override {
            // nhentai v2 API URL construction (C11 migration folded into the
            // adapter by the C8-integrate merge): the legacy /api/galleries/*
            // paths are dead — HTTP 403 "Use new API
            // https://nhentai.net/api/v2/docs". per_page=25 matches the grid
            // page size and is passed explicitly for the /galleries endpoints.
            std::string url;
            if (tagId >= 0) {
                url = web::FORMAT_TAGGED;
                url += "?tag_id=";
                url += std::to_string(tagId);
                url += "&page=";
                url += std::to_string(pageNo);
                url += "&per_page=25";
            } else if (query.empty()) {
                url = web::FORMAT_GALLERIES;
                url += "?page=";
                url += std::to_string(pageNo);
                url += "&per_page=25";
            } else {
                url = web::FORMAT_SEARCH;
                url += "?query=";
                url += query; // MainLayout already '+'-encodes spaces
                url += "&page=";
                url += std::to_string(pageNo);
            }
            if (popular && !query.empty()) {
                // v2 sort enum: date|popular|popular-today|popular-week|
                // popular-month. /galleries (the empty-query "all" browse) has
                // no sort parameter and the ALL-mode toggle is blocked in
                // showOptions, so this only ever fires for search/tagged.
                url += "&sort=popular";
            }
            model::page page = web::getComics(url);
            for (size_t i = 0; i < page.comics.size(); i++)
                page.comics[i].site = SITE_NHENTAI;
            return page;
        }

        bool pageImageUrl(model::comic& comic, int page, std::string& urlOut) override {
            // v2 reader pages: FORMAT_IMG + mediaId + "/" + page + ext — the
            // extension comes from the lazy detail fetch (fetchComicDetail
            // fills mediaFType[page+1]); bounds- AND value-checked (the C11
            // getPath rules, moved into the adapter by the merge).
            if (comic.mediaId.empty() || page < 1 || page + 1 >= (int)comic.mediaFType.size() ||
                comic.mediaFType[page + 1] == (int)model::FType::UNSUPPORTED)
                return false;
            urlOut = web::FORMAT_IMG + comic.mediaId + "/" + std::to_string(page) +
                     fs::getSuffix(comic.mediaFType[page + 1]);
            return true;
        }

        bool thumbnailUrl(model::comic& comic, std::string& urlOut) override {
            // callers request the page-1 thumbnail (RichMenu / detail cover)
            if (!comic.thumbnailPath.empty()) {
                // v2: list items carry a single CDN thumbnail path
                // ("galleries/<media_id>/thumb.<ext>", sometimes double-
                // extended like thumb.jpg.webp); use it verbatim (C11 rule).
                urlOut = web::FORMAT_THUMB + comic.thumbnailPath;
                return true;
            }
            // legacy fallback: per-page thumbnail scheme (old API shape)
            if (comic.mediaId.empty() || comic.mediaFType.size() < 3)
                return false;
            urlOut = web::FORMAT_THUMB + comic.mediaId + "/1t" + fs::getSuffix(comic.mediaFType[2]);
            return true;
        }

        double minRequestIntervalSeconds() override { return 0.0; }
};

// ---------------------------------------------------------------- e-hentai ---
class EhAdapter : public HttpAdapterBase {
    public:
        const char* name() override { return "e-hentai"; }

        model::page search(const std::string& query, int pageNo, bool popular, int tagId) override {
            // tagId is nhentai-v2-only (the /galleries/tagged endpoint); the
            // lo-fi surface is name-based, so the tag NAME MainLayout passes as
            // query is what f_search uses. tagId intentionally ignored.
            (void)tagId;
            model::page result; // maxPages defaults to 1; set below on every path
            result.maxPages = pageNo;

            std::string url = "https://e-hentai.org/lofi/";
            if (!query.empty())
                url += "?f_search=" + eh::encodeQuery(query);

            if (pageNo > 1) {
                // lo-fi ignores p=N; replay the cursor emitted by page pageNo-1
                std::string cursor;
                std::map<std::string, std::map<int, std::string>>::iterator qIt = _cursors.find(query);
                if (qIt != _cursors.end()) {
                    std::map<int, std::string>::iterator cIt = qIt->second.find(pageNo - 1);
                    if (cIt != qIt->second.end()) cursor = cIt->second;
                }
                if (cursor.empty()) {
                    PRINTF("WARN: %s: no cached cursor for page %d of query '%s'\n",
                           name(), pageNo, query.c_str());
                    return result; // empty page; the UI can still page backwards
                }
                url += query.empty() ? ("?next=" + cursor) : ("&next=" + cursor);
            }

            std::string html;
            if (!httpGet(url, html))
                return result;

            int rows = eh::parseSearchPage(html, result.comics);
            for (size_t i = 0; i < result.comics.size(); i++)
                result.comics[i].site = SITE_EHENTAI;

            if (rows == 0) {
                result.maxPages = pageNo; // end of results (or an empty search)
            } else {
                result.maxPages = pageNo + 1; // one-page lookahead; an empty next
                                              // page clamps via the rows==0 path
                std::string cursor;
                if (eh::nextPageCursor(html, cursor))
                    _cursors[query][pageNo] = cursor;
            }
            PRINTF("INFO: %s: page %d -> %d comics (maxPages %d)\n",
                   name(), pageNo, rows, result.maxPages);
            return result;
        }

        bool pageImageUrl(model::comic& comic, int page, std::string& urlOut) override {
            long long gid = 0;
            if (!parseGid(comic.id, &gid) || comic.token.empty() || page < 1)
                return false;
            std::string pageToken = fetchPageToken(gid, comic.token, page);
            if (pageToken.empty())
                return false;
            std::string html;
            std::string showUrl = "https://e-hentai.org/lofi/s/" + pageToken + "/" + comic.id + "-" + std::to_string(page);
            if (!httpGet(showUrl, html))
                return false;
            // short-TTL signed URL: hand it to the caller for immediate download
            return eh::parseShowPageImage(html, urlOut);
        }

        bool thumbnailUrl(model::comic& comic, std::string& urlOut) override {
            if (!comic.thumb.empty()) {
                urlOut = comic.thumb; // ehgt.org cover from the listing, no request needed
                return true;
            }
            return pageImageUrl(comic, 1, urlOut); // fallback: full page 1
        }

        // EHWiki pacing guidance (design card P3): keep ~1 request/second
        double minRequestIntervalSeconds() override { return 1.0; }

    private:
        // query -> (pageNo -> `next=` cursor that page emitted)
        std::map<std::string, std::map<int, std::string>> _cursors;
        // gid -> per-page show tokens (index page-1), plus highest page covered
        std::map<long long, std::vector<std::string>> _pageTokens;
        std::map<long long, int> _tokenMaxPage;

        // lazily collect per-page show tokens from the gallery grid pages
        // (/lofi/g/{gid}/{token}/[k], 20 tokens each). Grid pages clamp at the
        // gallery end: when a fetch stops advancing maxPageSeen, we're done.
        std::string fetchPageToken(long long gid, const std::string& gtoken, int page) {
            std::vector<std::string>& tokens = _pageTokens[gid]; // std::map: ref-stable
            if (page >= 1 && page <= (int)tokens.size())
                return tokens[(size_t)page - 1];
            int known = 0;
            std::map<long long, int>::iterator mIt = _tokenMaxPage.find(gid);
            if (mIt != _tokenMaxPage.end()) known = mIt->second;
            for (int k = known / 20 + 1; k <= 64; k++) { // grid pages hold 20 tokens
                std::string base = std::string("https://e-hentai.org/lofi/g/") +
                                   std::to_string(gid) + "/" + gtoken + "/";
                std::string gurl = (k > 1) ? (base + std::to_string(k)) : base;
                std::string html;
                if (!httpGet(gurl, html)) break;
                std::vector<std::string> toks;
                int maxSeen = 0;
                eh::parseGalleryPageTokens(html, gid, toks, &maxSeen);
                if (toks.empty() || maxSeen <= known) break; // clamped at gallery end
                tokens.insert(tokens.end(), toks.begin(), toks.end());
                known = maxSeen;
                _tokenMaxPage[gid] = maxSeen;
                if (page >= 1 && page <= (int)tokens.size()) break;
            }
            if (page >= 1 && page <= (int)tokens.size())
                return tokens[(size_t)page - 1];
            return "";
        }
};

NhentaiAdapter gNhAdapter;
EhAdapter gEhAdapter;
// default: e-hentai (C8's shipped default, kept by the merge). nhentai works
// too now that its adapter speaks the v2 API — switching is one dialog away
// (showOptions -> site)
ISiteAdapter* gActive = &gEhAdapter;

} // namespace

ISiteAdapter* adapterFor(SiteId id) {
    switch (id) {
        case SITE_NHENTAI: return &gNhAdapter;
        case SITE_EHENTAI: return &gEhAdapter;
        default:           return &gEhAdapter;
    }
}

ISiteAdapter* active() { return gActive; }

void setActive(SiteId id) { gActive = adapterFor(id); }

} // namespace site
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
#include "search_path.hpp"
#include "thumb_policy.hpp"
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
// G3 (t_50b5ae3b): the cache-dir segment mapping moved to the pure,
// host-tested thumbpolicy module (single source of truth for cache keying;
// pinned by tests/thumb_policy_test.cpp). Values are unchanged.
const char* siteDir(SiteId id)  { return thumbpolicy::siteCacheDirName((int)id); }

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
        // D1 (RC-2): raw GET carrying the FULL transport outcome. Callers
        // need to distinguish transport failure / 429 / other non-200 /
        // parseable body — the old bool+body contract collapsed all of those
        // into "false". Runs on the netq worker thread; throttle included.
        struct RawGet {
            bool transportOk = false;
            long status = 0;
            std::string transportError;
            std::string body;
        };
        RawGet httpGetRaw(const std::string& url) {
            throttle();
            swurl::WebRequest* request = new swurl::WebRequest(url);
            swurl::SessionManager::makeRequest(request);
            RawGet r;
            r.transportOk = request->response.transportError.empty();
            r.status = request->response.statusCode;
            r.transportError = request->response.transportError;
            r.body = request->response.rawResponseBody;
            delete request; // makeRequest has returned; swurl keeps no ref past it
            return r;
        }
        bool httpGet(const std::string& url, std::string& bodyOut) {
            RawGet r = httpGetRaw(url);
            bodyOut = r.body;
            if (!r.transportOk || r.status != 200) {
                PRINTF("WARN: %s: GET %s -> transport_ok=%d status=%ld %s\n",
                       name(), url.c_str(), (int)r.transportOk, r.status, r.transportError.c_str());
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

        model::page search(const std::string& query, int pageNo, bool popular, int tagId, bool aiExclude, bool englishOnly) override {
            // D1: URL construction moved to the pure, host-tested module
            // (searchpath::nhentaiListingUrl — the exact builders the search
            // path tests cover against recorded live responses). The legacy
            // /api/galleries/* paths are dead — HTTP 403 "Use new API
            // https://nhentai.net/api/v2/docs". per_page=25 matches the grid
            // page size and is passed explicitly for the /galleries endpoints.
            searchpath::listingRequest req;
            req.query = query;   // MainLayout already '+'-encodes spaces
            req.pageNo = pageNo;
            req.popular = popular;
            req.tagId = tagId;
            req.aiExclude = aiExclude; // uniform request shape; the nh URL ignores it
            req.englishOnly = englishOnly;
            model::page page = web::getComics(searchpath::nhentaiListingUrl(req));
            for (size_t i = 0; i < page.comics.size(); i++)
                page.comics[i].site = SITE_NHENTAI;
            if (aiExclude) {
                // G4 client-side mechanism (G0 appendix C): nhentai's v2
                // negation is honored only WITH a positive term, so the
                // toggle filters parsed rows at this seam, keyed on the
                // pinned "ai generated" tag id (search_path.hpp). The
                // server-side page counts may include filtered rows: short
                // pages are expected and NOT an error state (G0 section 3).
                size_t before = page.comics.size();
                int dropped = searchpath::filterAiGeneratedById(page.comics);
                if (dropped > 0)
                    PRINTF("INFO: nhentai: hide-AI dropped %d of %zu rows\n", dropped, before);
            }
            if (englishOnly) {
                // Browse-all uses the positively-tagged endpoint; search and
                // picked-tag listings use this id filter because tagged accepts
                // only one tag_id. Short pages are expected after filtering.
                size_t before = page.comics.size();
                int dropped = searchpath::filterEnglishById(page.comics);
                if (dropped > 0)
                    PRINTF("INFO: nhentai: english-only dropped %d of %zu rows\n", dropped, before);
            }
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
            urlOut = searchpath::FORMAT_IMG + comic.mediaId + "/" + std::to_string(page) +
                     fs::getSuffix(comic.mediaFType[page + 1]);
            return true;
        }

        bool thumbnailUrl(model::comic& comic, std::string& urlOut) override {
            // callers request the page-1 thumbnail (RichMenu / detail cover)
            if (!comic.thumbnailPath.empty()) {
                // v2: list items carry a single CDN thumbnail path
                // ("galleries/<media_id>/thumb.<ext>", sometimes double-
                // extended like thumb.jpg.webp); use it verbatim (C11 rule).
                urlOut = searchpath::FORMAT_THUMB + comic.thumbnailPath;
                return true;
            }
            // legacy fallback: per-page thumbnail scheme (old API shape)
            if (comic.mediaId.empty() || comic.mediaFType.size() < 3)
                return false;
            urlOut = searchpath::FORMAT_THUMB + comic.mediaId + "/1t" + fs::getSuffix(comic.mediaFType[2]);
            return true;
        }

        double minRequestIntervalSeconds() override { return 0.0; }
};

// ---------------------------------------------------------------- e-hentai ---
class EhAdapter : public HttpAdapterBase {
    public:
        const char* name() override { return "e-hentai"; }

        model::page search(const std::string& query, int pageNo, bool popular, int tagId, bool aiExclude, bool englishOnly) override {
            // tagId is nhentai-v2-only (the /galleries/tagged endpoint); the
            // lo-fi surface is name-based, so the tag NAME MainLayout passes as
            // query is what f_search uses. tagId intentionally ignored.
            (void)popular;
            (void)tagId;
            searchpath::listingRequest req;
            req.query = query;
            req.pageNo = pageNo;
            // G4 (t_509ca024): the server-side mechanism - ehListingUrl
            // appends the -ai_generated exclusion term to f_search (G0
            // appendix B: honored alone for the empty-query browse and
            // combined with a positive term; toggle-off output stays
            // byte-identical to the pre-G4 wire format).
            req.aiExclude = aiExclude;
            req.englishOnly = englishOnly;
            model::page result; // maxPages defaults to 1; set below on every path
            result.maxPages = pageNo;

            std::string cursor;
            if (pageNo > 1) {
                // lo-fi ignores p=N; replay the cursor emitted by page pageNo-1
                std::map<std::string, std::map<int, std::string>>::iterator qIt = _cursors.find(query);
                if (qIt != _cursors.end()) {
                    std::map<int, std::string>::iterator cIt = qIt->second.find(pageNo - 1);
                    if (cIt != qIt->second.end()) cursor = cIt->second;
                }
                if (cursor.empty()) {
                    PRINTF("WARN: %s: no cached cursor for page %d of query '%s'\n",
                           name(), pageNo, query.c_str());
                    result.status = model::fetchStatus::NO_RESULTS; // explicit, not silent-empty (RC-2)
                    result.statusDetail = "page cursor not cached";
                    return result; // empty page; the UI can still page backwards
                }
            }
            // D1: URL built by the pure, host-tested module
            std::string url = searchpath::ehListingUrl(req, cursor);

            // D1 (RC-2): explicit outcome classification - transport errors,
            // 429s and other non-200s each get their own status instead of
            // collapsing into a silently empty page.
            HttpAdapterBase::RawGet r = httpGetRaw(url);
            if (!r.transportOk) {
                result.status = model::fetchStatus::TRANSPORT_ERROR;
                result.statusDetail = r.transportError;
                PRINTF("WARN: %s: listing transport error: %s\n", name(), r.transportError.c_str());
                return result;
            }
            result.httpStatus = r.status;
            if (r.status == 429) {
                result.status = model::fetchStatus::RATE_LIMITED;
                PRINTF("WARN: %s: HTTP 429 rate-limited - retry later\n", name());
                return result;
            }
            if (r.status != 200) {
                result.status = model::fetchStatus::HTTP_ERROR;
                PRINTF("WARN: %s: listing GET -> HTTP %ld\n", name(), r.status);
                return result;
            }

            int rows = eh::parseSearchPage(r.body, result.comics);
            for (size_t i = 0; i < result.comics.size(); i++)
                result.comics[i].site = SITE_EHENTAI;
            if (aiExclude) {
                // G4 belt-and-backstop (G0 section 3): the server-side
                // exclusion is primary; this drops any parsed row the lo-fi
                // page leaks, keyed on the tag NAME in any namespace (the
                // pure predicate is host-tested in search_path_test). The
                // parse count, cursor handling and page classification stay
                // untouched: filtering only decides which rows display.
                size_t before = result.comics.size();
                int dropped = searchpath::filterAiGeneratedByName(result.comics);
                if (dropped > 0)
                    PRINTF("INFO: %s: hide-AI backstop dropped %d of %zu rows\n", name(), dropped, before);
            }

            if (englishOnly) {
                // The server-side language:english f_search term is primary;
                // this name predicate is the leak backstop for lo-fi rows.
                size_t before = result.comics.size();
                int dropped = searchpath::filterEnglishByName(result.comics);
                if (dropped > 0)
                    PRINTF("INFO: %s: english-only backstop dropped %d of %zu rows\n", name(), dropped, before);
            }

            if (rows == 0) {
                result.maxPages = pageNo; // end of results (or an empty search)
                result.status = model::fetchStatus::NO_RESULTS;
            } else {
                result.maxPages = pageNo + 1; // one-page lookahead; an empty next
                                              // page clamps via the rows==0 path
                result.status = model::fetchStatus::OK;
                std::string nextCursor;
                if (eh::nextPageCursor(r.body, nextCursor))
                    _cursors[query][pageNo] = nextCursor;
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

        // G5 (t_41a1cfee): the grid-token chain learns the gallery's page
        // count batch by batch (_tokenMaxPage is the highest page number the
        // last fetched grid page covered, and grid pages clamp at the
        // gallery end). 0 until the first grid fetch has run. The download
        // manager uses it for manifest items added with pages == 0.
        int learnedPageCount(model::comic& comic) override {
            long long gid = 0;
            if (!parseGid(comic.id, &gid))
                return 0;
            std::map<long long, int>::iterator mIt = _tokenMaxPage.find(gid);
            if (mIt != _tokenMaxPage.end())
                return mIt->second;
            return 0;
        }

        // G5-rework (t_78b5136b, re-count rework t_269bace8): returns the
        // exact page count a parsed grid-chain page proved the gallery end
        // at (0 = no proof). Only real clamps land in _endProven;
        // transport, HTTP and parse failures never write it, and a later
        // high-water advance drops the entry (see fetchPageToken), so a
        // reported proof always binds to the CURRENT high-water count.
        int endOfGalleryProvenCount(model::comic& comic) override {
            long long gid = 0;
            if (!parseGid(comic.id, &gid))
                return 0;
            std::map<long long, int>::iterator pIt = _endProven.find(gid);
            if (pIt == _endProven.end())
                return 0;
            return pIt->second;
        }

    private:
        // query -> (pageNo -> `next=` cursor that page emitted)
        std::map<std::string, std::map<int, std::string>> _cursors;
        // gid -> per-page show tokens (index page-1), plus highest page covered
        std::map<long long, std::vector<std::string>> _pageTokens;
        std::map<long long, int> _tokenMaxPage;
        // G5-rework (t_78b5136b): gid -> set ONLY when a parsed grid-chain
        // response proved the chain clamped at the gallery end (explicit
        // end-of-gallery evidence; the value is the proven page count).
        // Fetch/HTTP/parse failures never write here, so a transient error
        // can never masquerade as the end of the gallery.
        std::map<long long, int> _endProven;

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
                // G5-rework (t_78b5136b): failures and proof are DISTINCT.
                // A transport/HTTP failure breaks WITHOUT recording proof;
                // so does a parse failure (a 200 body that yields no
                // tokens). Only a valid grid page that carried tokens but
                // did not advance the high-water mark proves the clamp.
                if (!httpGet(gurl, html)) break;
                std::vector<std::string> toks;
                int maxSeen = 0;
                eh::parseGalleryPageTokens(html, gid, toks, &maxSeen);
                if (toks.empty()) break; // parse failure: NOT end proof
                if (maxSeen <= known) {  // valid chain response clamped: PROOF
                    _endProven[gid] = known;
                    break; // clamped at gallery end
                }
                tokens.insert(tokens.end(), toks.begin(), toks.end());
                known = maxSeen;
                _tokenMaxPage[gid] = maxSeen;
                // G5-rework (t_269bace8): the high-water ADVANCED, so any
                // clamp proven at a lower count is superseded - drop it. A
                // proof is only valid while it matches this gid's current
                // high-water mark; only a fresh clamp at the new count can
                // re-establish it.
                _endProven.erase(gid);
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
// D1: id mirror of gActive — the UI enqueues netq jobs per site id.
SiteId gActiveId = SITE_EHENTAI;

} // namespace

ISiteAdapter* adapterFor(SiteId id) {
    switch (id) {
        case SITE_NHENTAI: return &gNhAdapter;
        case SITE_EHENTAI: return &gEhAdapter;
        default:           return &gEhAdapter;
    }
}

ISiteAdapter* active() { return gActive; }

void setActive(SiteId id) { gActive = adapterFor(id); gActiveId = id; }

SiteId activeId() { return gActiveId; }

} // namespace site
// Device-side fetch plumbing — D1 (card t_1f847469) restructure.
//
// D1 split: ALL pure logic (URL builders, JSON mappers, response
// classification, display-header derivation) moved to the search_path
// module, which is host-unit-tested against recorded live API responses
// (tests/search_path_test.cpp). What stays here is the swurl/filesystem
// edge: issuing requests, classifying the transport result EXPLICITLY
// (RC-2: no more silent empty pages), pacing downloads and cache probes.
//
// D1 threading: every function here runs ONLY on the netq worker thread
// (the UI enqueues jobs and polls completions; see netq_device.cpp) —
// blocking swurl calls are fine there, and the UI/input/render thread
// never waits on the network (RC-1).
#include "web.hpp"
#include "site.hpp"
#include "site_eh.hpp"
#include "search_path.hpp"
#include "thumb_policy.hpp"

namespace web {
    // ------------------------------------------------------------------
    // Optional user-configurable API key (C11 design contract, change #5):
    // if sdmc:/switch/ComicNX/api_key.txt exists and is non-empty it is
    // sent as "Authorization: Key *** - the sanctioned header per
    // https://nhentai.net/api/v2/docs for when anonymous rate limits
    // tighten ("may get stricter still"). Read once per session, cached.
    // ------------------------------------------------------------------
    namespace {
        const std::string &apiKey() {
            static std::string key;
            static bool loaded = false;
            if(!loaded) {
                loaded = true;
                std::string path = "sdmc:/switch/ComicNX/api_key.txt";
                if(fs::fileExists(path)) {
                    FILE *file = fopen(path.c_str(), "rb");
                    if(file != nullptr) {
                        char buf[256];
                        size_t n = fread(buf, 1, sizeof(buf) - 1, file);
                        buf[n] = '\0';
                        fclose(file);
                        key = buf;
                        while(!key.empty() && (key[key.size()-1] == '\n' || key[key.size()-1] == '\r' || key[key.size()-1] == ' ' || key[key.size()-1] == '\t'))
                            key.pop_back();
                    }
                }
            }
            return key;
        }
        swurl::WebRequest *newApiRequest(const std::string &url) {
            swurl::WebRequest *request = new swurl::WebRequest(url);
            std::string key = apiKey();
            if(!key.empty()) request->headers["Authorization"] = "Key " + key;
            return request;
        }
        // per-site cache dir (C8 convention) so covers and pages of one comic
        // share comics/<site>/<id>/
        std::string comicCacheDir(model::comic comic) {
            // G3 (t_50b5ae3b): the keying rule lives in the pure, host-tested
            // thumbpolicy module: one cache scheme for both sites
            // (comics/<site>/<id>/ shared by every image slot).
            return thumbpolicy::comicCacheDir(comic);
        }
    }

    // D1 (RC-2): fetch a listing URL and classify the outcome EXPLICITLY.
    // Old behavior: any status != 200 returned a silently empty page — and
    // on a curl transport error the status was read UNINITIALIZED (garbage),
    // so a stalled connection was indistinguishable from "no results".
    model::page getComics(std::string url) {
        PRINTF("INFO: searching with url: %s\n", url.c_str());
        swurl::WebRequest *request = newApiRequest(url);
        swurl::SessionManager::makeRequest(request);
        model::page page;
        page.httpStatus = request->response.statusCode;
        bool transportOk = request->response.transportError.empty();
        page.status = searchpath::classifyFetch(transportOk, request->response.statusCode);
        if(page.status == model::fetchStatus::TRANSPORT_ERROR) {
            page.statusDetail = request->response.transportError;
            PRINTF("WARN: transport error fetching listing: %s\n", page.statusDetail.c_str());
        } else if(page.status == model::fetchStatus::RATE_LIMITED) {
            // Resilience (C11 contract change #5): a 429 (anonymous rate
            // limit / PoW challenge territory) degrades to "retry later" —
            // now an EXPLICIT state the UI can show, not a silent empty page.
            PRINTF("WARN: HTTP 429 rate-limited - retry later\n");
        } else if(page.status == model::fetchStatus::HTTP_ERROR) {
            PRINTF("WARN: listing fetch HTTP %ld\n", page.httpStatus);
        }
        if(transportOk && request->response.statusCode == 200) {
            // Parse through the host-tested pure module (the C11 mappers,
            // moved verbatim): sets OK / NO_RESULTS / PARSE_ERROR.
            page = searchpath::parseGalleryListBody(request->response.rawResponseBody);
            page.httpStatus = request->response.statusCode;
        }
        delete request; // makeRequest has returned; swurl keeps no ref past it
        PRINTF("INFO: returning page with %d comics (status %d)\n", (int)page.comics.size(), (int)page.status);
        return page;
    }
    // Lazy detail fetch on open (contract change #4): fills title.pretty,
    // upload_date, tags (language detection), per-page extensions and the
    // cover path - the only way to populate mediaFType[page+1] that
    // getPath() indexes for every reader page URL. Merges into the list-derived
    // comic; on failure the comic keeps its list data and the UI degrades.
    // D1: parse + merge delegate to the host-tested searchpath module.
    bool fetchComicDetail(model::comic &comic) {
        // nhentai-v2-only (C8-integrate merge): the eager detail endpoint is
        // /api/v2/galleries/<id>; e-hentai comics carry everything the lo-fi
        // listing gave them (token/thumb) and have no nhentai detail page, so
        // skip the fetch instead of firing a guaranteed-404 request.
        if(comic.site != (int)site::SITE_NHENTAI)
            return false;
        if(comic.id.empty()) {
            PRINTF("ERROR: fetchComicDetail: empty gallery id\n");
            return false;
        }
        std::string url = searchpath::FORMAT_GALLERIES + "/" + comic.id;
        PRINTF("INFO: fetching comic detail: %s\n", url.c_str());
        swurl::WebRequest *request = newApiRequest(url);
        swurl::SessionManager::makeRequest(request);
        bool transportOk = request->response.transportError.empty();
        long status = request->response.statusCode;
        bool ok = false;
        if(!transportOk) {
            PRINTF("WARN: detail fetch for %s failed: transport error %s\n",
                   comic.id.c_str(), request->response.transportError.c_str());
        } else if(status == 429) {
            PRINTF("WARN: detail fetch HTTP 429 rate-limited - retry later\n");
        } else if(status != 200) {
            PRINTF("WARN: detail fetch for %s failed: status %ld\n", comic.id.c_str(), status);
        } else {
            model::comic detail;
            if(searchpath::parseGalleryDetailBody(request->response.rawResponseBody, detail)) {
                // Detail wins where present; list-derived values remain the fallback.
                searchpath::mergeComicDetail(comic, detail);
                ok = true;
            } else {
                PRINTF("WARN: detail fetch for %s returned an error document\n", comic.id.c_str());
            }
        }
        delete request;
        return ok;
    }
    // ------------------------------------------------------------------
    // D1 pure cache probes (NO network) — the UI calls these on the render
    // thread to decide sync-load vs async-fetch, so the render thread never
    // blocks on I/O. Same cache-first strategy as getPath (C8-fix finding 2).
    // ------------------------------------------------------------------
    std::string findCachedThumb(model::comic comic) {
        std::string dir = comicCacheDir(comic);
        // listing thumbnails cache under the shared "1t" slot base
        // (thumbpolicy::LISTING_THUMB_BASE: the same rule getPath writes to)
        return site::eh::findCachedPath(dir, thumbpolicy::LISTING_THUMB_BASE, fs::imageCacheFilePresent);
    }
    std::string findCachedCover(model::comic comic) {
        if(comic.coverPath.empty())
            return "";
        std::string dir = comicCacheDir(comic);
        fs::mkpath(dir);
        // v2 detail covers are served by the THUMB CDN hosts — verified
        // 2026-12-08: t.nhentai.net/galleries/9/cover.jpg -> 206 image/jpeg,
        // while i.nhentai.net/galleries/9/cover.jpg drops the connection (3/3).
        std::string path = dir + "cover" + fs::getSuffix((int)searchpath::getFtype(comic.coverPath));
        if(fs::imageCacheFilePresent(path))
            return path;
        return "";
    }
    std::string findCachedPage(const model::comic& comic, int page) {
        if(page < 1 || comic.id.empty())
            return "";
        const std::string dir = comicCacheDir(comic);
        return site::eh::findCachedPath(dir, std::to_string(page), fs::imageCacheFilePresent);
    }
    bool hasAllCachedPages(const model::comic &comic) {
        if(comic.pages <= 0 || comic.id.empty())
            return false;
        const std::string dir = comicCacheDir(comic);
        for(int page = 1; page <= comic.pages; ++page) {
            if(site::eh::findCachedPath(dir, std::to_string(page), fs::fileExists).empty())
                return false;
        }
        return true;
    }
    // LEGACY (pre-D1 synchronous cover resolve+download, old blocking path).
    std::string getCoverPath(model::comic comic) {
        if(comic.coverPath.empty())
            return getPath(comic, 1, false); // fallback: first page as cover (legacy behavior)
        std::string cached = findCachedCover(comic);
        if(!cached.empty())
            return cached;
        std::string dir = comicCacheDir(comic);
        fs::mkpath(dir);
        std::string path = dir + "cover" + fs::getSuffix((int)searchpath::getFtype(comic.coverPath));
        web::downloadFile(searchpath::nhentaiThumbUrl(comic.coverPath), path, (site::SiteId)comic.site);
        return fs::imageCacheFilePresent(path) ? path : std::string();
    }
    // Resolve (and download if needed) the local file path for one comic page.
    // CACHE-FIRST (C8-fix review finding 2): the per-site cache is probed
    // BEFORE any remote URL resolution. For e-hentai a page URL is expensive
    // to resolve (a gallery-grid GET plus a show-page GET), and a previously
    // cached page must come back with zero network requests so it stays
    // usable offline. The cached file's extension is only known after URL
    // resolution, so the probe tries every image extension the app
    // recognizes for the slot's filename base (site::eh::cacheCandidates).
    // Routing otherwise still goes through the comic's site adapter (C8
    // seam): the adapter produces the remote URL — for e-hentai that may be
    // a short-TTL signed URL, so it is downloaded immediately (and paced by
    // the adapter's throttle — see downloadFile) — and the file lands in a
    // per-site cache dir. page is 1-based; thumb selects the listing
    // thumbnail variant.
    // D1: called ONLY from the netq worker thread (IMG_RESOLVE jobs).
    std::string getPath(model::comic comic, int page, bool thumb){
        site::ISiteAdapter *adapter = site::adapterFor((site::SiteId)comic.site);
        std::string dir = comicCacheDir(comic);
        fs::mkpath(dir);
        // cache hit -> return without touching the network at all
        // G3: the slot-base rule comes from the pure module (page slots
        // "<page>", page-thumb jobs "<page>t"; listing thumbs are page 1)
        std::string base = thumbpolicy::cacheSlotBase(page, thumb);
        std::string cached = site::eh::findCachedPath(dir, base, fs::imageCacheFilePresent);
        if(!cached.empty())
            return cached;
        std::string url;
        bool ok = thumb ? adapter->thumbnailUrl(comic, url)
                        : adapter->pageImageUrl(comic, page, url);
        if(!ok || url.empty()){
            PRINTF("ERROR: %s: could not resolve %s URL for comic %s page %d\n",
                   adapter->name(), thumb ? "thumb" : "page", comic.id.c_str(), page);
            return "";
        }
        std::string path = dir + base + site::eh::extFromUrl(url);
        web::downloadFile(url, path, (site::SiteId)comic.site);
        return fs::imageCacheFilePresent(path) ? path : std::string();
    }
    bool downloadFile(std::string url, std::string fileName, site::SiteId siteId){
        if(fs::imageCacheFilePresent(fileName)){
            return false;
        }
        // C8-fix review finding 1: pace the image GET with the site adapter's
        // throttle BEFORE issuing it. The throttle state is per-adapter and
        // shared with the adapter's own httpGet(), so a signed e-hentai image
        // URL downloaded right after show-page resolution waits out the
        // remainder of minRequestIntervalSeconds() instead of firing
        // back-to-back. The wait is far below the signed-URL TTL, so
        // resolve-then-download-immediately semantics are preserved.
        // D1: this runs on the netq worker thread, so the pacing sleep no
        // longer stalls input/render/exit.
        site::adapterFor(siteId)->pace();
        PRINTF("INFO: downloading %s to %s...\n", url.c_str(), fileName.c_str());
        swurl::WebRequest * request = new swurl::WebRequest(url.c_str());
        swurl::SessionManager::makeRequest(request);
        bool accepted = thumbpolicy::imageResponseAccepted(
            request->response.transportError.empty(), request->response.statusCode,
            request->response.rawResponseBody);
        if(!accepted) {
            PRINTF("WARN: image download rejected: transport=%d status=%ld bytes=%zu\n",
                   (int)request->response.transportError.empty(), request->response.statusCode,
                   request->response.rawResponseBody.size());
            delete request;
            return false;
        }
        bool wrote = fs::writeFile(fileName, request->response.rawResponseBody);
        delete request;
        return wrote && fs::imageCacheFilePresent(fileName);
    }
    // G5 (t_41a1cfee): full-gallery download page job - the STREAMING path
    // (the swurl file sink; see include/web.hpp for the full contract).
    pageDownload downloadPage(model::comic comic, int page) {
        pageDownload out;
        site::ISiteAdapter *adapter = site::adapterFor((site::SiteId)comic.site);
        std::string dir = comicCacheDir(comic);
        fs::mkpath(dir);
        // cache-first: a completed page costs zero network (the resume
        // replay and the reader's offline open both rely on this)
        std::string base = std::to_string(page);
        std::string cached = site::eh::findCachedPath(dir, base, fs::imageCacheFilePresent);
        if(!cached.empty()) {
            out.path = cached;
            return out;
        }
        std::string url;
        if(!adapter->pageImageUrl(comic, page, url) || url.empty()) {
            // Resolve failed: no image request was issued, so there is no
            // transport outcome to report - transportOk stays true and
            // httpStatus stays 0 (the pure module formats that as its
            // server-error note). G5-rework (t_78b5136b): the adapter says
            // whether THIS failure carries explicit end-of-gallery proof
            // BOUND TO AN EXACT COUNT (a parsed grid-chain clamp) or is
            // just a fetch/parse failure the scheduler must retry, not
            // settle on. 0 = no proof.
            out.endProofCount = adapter->endOfGalleryProvenCount(comic);
            PRINTF("ERROR: %s: downloadPage: could not resolve page %d URL for comic %s (endProof %d)\n",
                   adapter->name(), page, comic.id.c_str(), out.endProofCount);
            return out;
        }
        std::string ext = site::eh::extFromUrl(url);
        std::string partPath = dir + base + ".part";
        std::string finalPath = dir + base + ext;
        // C8-fix rule: the image GET is paced by the adapter's throttle
        // (shared state with the resolution chain that just ran), same as
        // downloadFile - applied to the streaming sink path here.
        adapter->pace();
        PRINTF("INFO: streaming %s to %s...\n", url.c_str(), partPath.c_str());
        swurl::WebRequest *request = new swurl::WebRequest(url.c_str());
        request->outputFile = partPath;
        swurl::SessionManager::makeRequest(request);
        out.transportOk = request->response.transportError.empty();
        out.httpStatus = request->response.statusCode;
        out.transportError = request->response.transportError;
        delete request; // makeRequest has returned; swurl keeps no ref past it
        if(out.transportOk && out.httpStatus == 200 && fs::imageCacheFilePresent(partPath)) {
            if(fs::renameFile(partPath, finalPath)) {
                out.path = finalPath;
                return out;
            }
            PRINTF("ERROR: downloadPage: rename failed %s -> %s\n",
                   partPath.c_str(), finalPath.c_str());
        } else if(!out.transportOk) {
            PRINTF("WARN: downloadPage: transport error on page %d: %s\n",
                   page, out.transportError.c_str());
        } else {
            PRINTF("WARN: downloadPage: page %d HTTP %ld\n", page, out.httpStatus);
        }
        // any non-success: the partial (or an error body) never survives -
        // a partial must never masquerade as a cached page
        fs::deleteFile(partPath);
        return out;
    }
    void onProgressChanged(swurl::WebRequest * request, double progress) {
        PRINTF("INFO: progress=%g\n", progress);
    }
    void onCompleted(swurl::WebRequest * request) {
        PRINTF("INFO: Download Completed with status code %ld\n", request->response.statusCode);
    }
    void onError(swurl::WebRequest * request, std::string error) {
        PRINTF("ERROR:  %s\n", error.c_str());
    }
}
#include "web.hpp"
#include "site.hpp"
#include "site_eh.hpp"

namespace web {
    // ------------------------------------------------------------------
    // Guarded JSON access helpers.
    // The nhentai v2 API (FastAPI/OpenAPI 3.1) makes optionals genuinely
    // nullable and dropped several members the legacy parser read with
    // unguarded rapidjson operator[] (which asserts on missing members).
    // Every field access below goes through these helpers.
    // ------------------------------------------------------------------
    namespace {
        const Value *member(const Value &obj, const char *name) {
            if(!obj.IsObject()) return nullptr;
            if(!obj.HasMember(name)) return nullptr;
            return &obj[name];
        }
        // true + out set iff the member is a NON-EMPTY string
        bool getStr(const Value &obj, const char *name, std::string &out) {
            const Value *m = member(obj, name);
            if(m != nullptr && m->IsString()) {
                out = m->GetString();
                return !out.empty();
            }
            return false;
        }
        // accepts string or int members (legacy API sent some ids as numbers)
        bool getStrOrInt(const Value &obj, const char *name, std::string &out) {
            const Value *m = member(obj, name);
            if(m == nullptr) return false;
            if(m->IsString()) { out = m->GetString(); return !out.empty(); }
            if(m->IsInt()) { out = std::to_string(m->GetInt()); return true; }
            return false;
        }
        bool getInt(const Value &obj, const char *name, int &out) {
            const Value *m = member(obj, name);
            if(m != nullptr && m->IsInt()) { out = m->GetInt(); return true; }
            return false;
        }
        bool getUint64(const Value &obj, const char *name, uint64_t &out) {
            const Value *m = member(obj, name);
            if(m == nullptr) return false;
            if(m->IsUint64()) { out = m->GetUint64(); return true; }
            if(m->IsInt64() && m->GetInt64() >= 0) { out = (uint64_t)m->GetInt64(); return true; }
            return false;
        }
        // lowercase extension after the LAST dot of a CDN path, or "" when the
        // path has no extension. The last dot matters: observed v2 thumbnail
        // paths include double extensions like "galleries/4387977/thumb.jpg.webp".
        std::string pathExt(const std::string &p) {
            size_t dot = p.find_last_of('.');
            if(dot == std::string::npos) return "";
            size_t slash = p.find_last_of('/');
            if(slash != std::string::npos && dot < slash) return "";
            std::string ext = p.substr(dot);
            for(size_t i = 0; i < ext.size(); i++)
                if(ext[i] >= 'A' && ext[i] <= 'Z') ext[i] = (char)(ext[i] - 'A' + 'a');
            return ext;
        }
        // Optional user-configurable API key (C11 design contract, change #5):
        // if sdmc:/switch/ComicNX/api_key.txt exists and is non-empty it is
        // sent as "Authorization: Key *** - the sanctioned header per
        // https://nhentai.net/api/v2/docs for when anonymous rate limits
        // tighten ("may get stricter still"). Read once per session, cached.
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
    }

    model::CLang getLanguage(std::string langName) {
        if(langName == "japanese") return model::CLang::JP;
        if(langName == "chinese") return model::CLang::CN;
        if(langName == "english") return model::CLang::UK;
        return model::CLang::UNKNOWN;
    }
    // Derives the FType from a CDN path's extension. The v2 API dropped the
    // legacy single-letter "t" image-type field, so the extension of the
    // path string is the only source (contract change #2). WEBP is included:
    // ~60% of observed thumbnails are webp and Plutonium's renderer inits
    // SDL_image with IMG_INIT_WEBP, so decoding works unchanged.
    model::FType getFtype(const std::string &path) {
        std::string ext = pathExt(path);
        if(ext == ".jpg" || ext == ".jpeg") return model::JPG;
        if(ext == ".png") return model::PNG;
        if(ext == ".gif") return model::GIF;
        if(ext == ".webp") return model::WEBP;
        if(!ext.empty()) PRINTF("ERROR: %s is unsupported\n", ext.c_str());
        return model::FType::UNSUPPORTED;
    }
    model::tag getTag(const Value& tagJson) {
        model::tag tag = *new model::tag;
        // v2 TagResponse: {id,type,name,slug,url,count[,description,is_community]}
        getStr(tagJson, "name", tag.name);
        getStr(tagJson, "type", tag.type);
        int id = 0, count = 0;
        getInt(tagJson, "id", id);
        getInt(tagJson, "count", count);
        tag.id = id;
        tag.count = count;
        return tag;
    }
    // Lightweight mapper for v2 LIST items (GalleryListItem: /galleries,
    // /search, /galleries/tagged). The list shape dropped title/images/
    // upload_date/tags objects in favor of flat english_title, a thumbnail
    // PATH string and tag_ids; those arrive later with the lazy detail fetch
    // (fetchComicDetail -> getComic). Contract change #3: do not force the
    // old detail mapper onto this shape - keep them split.
    model::comic getComicListItem(const Value& itemJson) {
        model::comic *comic = new model::comic;
        getStrOrInt(itemJson, "id", comic->id);
        getStrOrInt(itemJson, "media_id", comic->mediaId);
        std::string title;
        if(!getStr(itemJson, "english_title", title) && !getStr(itemJson, "japanese_title", title))
            title = "";
        comic->name = title;
        getStr(itemJson, "thumbnail", comic->thumbnailPath);
        int numPages = 0, favorites = 0;
        getInt(itemJson, "num_pages", numPages);
        getInt(itemJson, "num_favorites", favorites);
        comic->pages = numPages;
        comic->favorites = favorites;
        comic->timestamp = 0; // upload_date is absent on list items; UI must tolerate
        // mediaFType stays size 1 (thumbnail only) for list data - getPath() is
        // bounds-checked against it; per-page extensions arrive with the detail.
        comic->mediaFType.push_back((int)getFtype(comic->thumbnailPath));
        // tags/language deferred: tag_ids carries no names; the grid must not
        // depend on language before the detail fetch (RichMenu guards UNKNOWN).
        return *comic;
    }
    // Detail mapper for the v2 gallery detail shape (GET /api/v2/galleries/{id}):
    // id(int), media_id(str), title.{english,japanese,pretty}, cover{path,...},
    // thumbnail{path,...}, scanlator, upload_date(int), tags[TagResponse],
    // num_pages, num_favorites, pages[{number,path,width,height,thumbnail,...}]
    // - pages are top-level now (no images wrapper, no per-image "t" letter).
    model::comic getComic(const Value& comicJson) {
        model::comic *comic = new model::comic;
        getStrOrInt(comicJson, "id", comic->id);
        getStrOrInt(comicJson, "media_id", comic->mediaId);
        const Value *title = member(comicJson, "title");
        if(title != nullptr) {
            std::string pretty, english, japanese;
            if(!getStr(*title, "pretty", pretty) && !getStr(*title, "english", english) && !getStr(*title, "japanese", japanese))
                pretty = "";
            comic->name = !pretty.empty() ? pretty : (!english.empty() ? english : japanese);
        }
        uint64_t ts = 0;
        getUint64(comicJson, "upload_date", ts);
        comic->timestamp = ts;
        int numPages = 0, favorites = 0;
        getInt(comicJson, "num_pages", numPages);
        getInt(comicJson, "num_favorites", favorites);
        comic->pages = numPages;
        comic->favorites = favorites;
        const Value *cover = member(comicJson, "cover");
        if(cover != nullptr) getStr(*cover, "path", comic->coverPath);
        const Value *thumb = member(comicJson, "thumbnail");
        if(thumb != nullptr) getStr(*thumb, "path", comic->thumbnailPath);
        // mediaFType layout is unchanged from the legacy parser:
        // [cover, thumbnail, page1..pageN] so getPath(comic, page, *) can
        // index mediaFType[page+1] for every reader page URL.
        comic->mediaFType.assign((size_t)numPages + 2, (int)model::FType::UNSUPPORTED);
        comic->mediaFType[0] = (int)getFtype(comic->coverPath);
        comic->mediaFType[1] = (int)getFtype(comic->thumbnailPath);
        const Value *pagesArr = member(comicJson, "pages");
        if(pagesArr != nullptr && pagesArr->IsArray()) {
            for(const Value& pageJson : pagesArr->GetArray()) {
                int number = 0;
                std::string path;
                if(getInt(pageJson, "number", number) && getStr(pageJson, "path", path)) {
                    if(number >= 1 && number <= numPages)
                        comic->mediaFType[(size_t)number + 1] = (int)getFtype(path);
                }
            }
        }
        const Value *tags = member(comicJson, "tags");
        if(tags != nullptr && tags->IsArray()) {
            for(const Value& tagJson : tags->GetArray()) {
                model::tag tag = getTag(tagJson);
                if((tag.type == "language") && ((tag.name == "japanese") || (tag.name == "chinese") || (tag.name == "english"))){
                    comic->language = getLanguage(tag.name);
                }
                comic->tags.push_back(tag);
            }
        }
        return *comic;
    }
    std::vector<model::comic> getComicsFromVal(const Value& resultJson){
        std::vector<model::comic> comics;
        if(resultJson.IsArray())
            for(const Value& comic : resultJson.GetArray())
                comics.push_back(getComicListItem(comic));

        return comics;
    }
    model::page getComics(std::string url) {
        model::page *page = new model::page();
        PRINTF("INFO: searching with url: %s\n", url.c_str());
        swurl::WebRequest *request = newApiRequest(url);
        swurl::SessionManager::makeRequest(request);
        long status = request->response.statusCode;
        // Resilience (contract change #5): a 429 (anonymous rate limit / PoW
        // challenge territory) must degrade to "retry later" - an empty page
        // the user can reload - not an infinite spinner or a crash.
        if(status == 429)
            PRINTF("WARN: HTTP 429 rate-limited - retry later\n");
        if(status != 200) return *page;
        Document d;
        d.Parse(request->response.rawResponseBody.c_str());
        if(!d.IsObject() || d.HasMember("error")) return *page;
        int numPages = 0;
        if(getInt(d, "num_pages", numPages)) page->maxPages = numPages;
        // NOTE: /api/v2/galleries/popular returns a BARE ARRAY (no result
        // wrapper) - the app keeps popular = search?sort=popular, and the
        // member() guard below makes a wrapper-less document harmless anyway.
        const Value *result = member(d, "result");
        if(result != nullptr) page->comics = getComicsFromVal(*result);
        PRINTF("INFO: returning page with %lx comics\n", page->comics.size());
        return *page;
    }
    // Lazy detail fetch on open (contract change #4): fills title.pretty,
    // upload_date, tags (language detection), per-page extensions and the
    // cover path - the only way to populate mediaFType[page+1] that
    // getPath() indexes for every reader page URL. Merges into the list-derived
    // comic; on failure the comic keeps its list data and the UI degrades.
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
        std::string url = FORMAT_GALLERIES + "/" + comic.id;
        PRINTF("INFO: fetching comic detail: %s\n", url.c_str());
        swurl::WebRequest *request = newApiRequest(url);
        swurl::SessionManager::makeRequest(request);
        long status = request->response.statusCode;
        if(status == 429)
            PRINTF("WARN: detail fetch HTTP 429 rate-limited - retry later\n");
        if(status != 200) {
            PRINTF("WARN: detail fetch for %s failed: status %ld\n", comic.id.c_str(), status);
            return false;
        }
        Document d;
        d.Parse(request->response.rawResponseBody.c_str());
        if(!d.IsObject() || d.HasMember("error")) {
            PRINTF("WARN: detail fetch for %s returned an error document\n", comic.id.c_str());
            return false;
        }
        model::comic detail = getComic(d);
        // Detail wins where present; list-derived values remain the fallback.
        if(!detail.name.empty()) comic.name = detail.name;
        if(!detail.mediaId.empty()) comic.mediaId = detail.mediaId;
        if(!detail.coverPath.empty()) comic.coverPath = detail.coverPath;
        if(!detail.thumbnailPath.empty()) comic.thumbnailPath = detail.thumbnailPath;
        if(detail.timestamp != 0) comic.timestamp = detail.timestamp;
        if(detail.pages > 0) comic.pages = detail.pages;
        if(detail.favorites > 0) comic.favorites = detail.favorites;
        if(detail.pages > 0 && detail.mediaFType.size() > 1) comic.mediaFType = detail.mediaFType;
        if(!detail.tags.empty()) {
            comic.tags = detail.tags;
            comic.language = detail.language;
        }
        return true;
    }
    std::string getCoverPath(model::comic comic) {
        if(comic.coverPath.empty())
            return getPath(comic, 1, false); // fallback: first page as cover (legacy behavior)
        // v2 detail covers are served by the THUMB CDN hosts - verified
        // 2026-12-08: t.nhentai.net/galleries/9/cover.jpg -> 206 image/jpeg,
        // while i.nhentai.net/galleries/9/cover.jpg drops the connection (3/3).
        // per-site cache dir (C8 convention) so covers and pages of one comic
        // share comics/<site>/<id>/
        std::string dir = std::string("sdmc:/switch/ComicNX/comics/") +
                          site::siteDir((site::SiteId)comic.site) + "/" + comic.id + "/";
        fs::mkpath(dir);
        std::string path = dir + "cover" + fs::getSuffix((int)getFtype(comic.coverPath));
        if(fs::fileExists(path))
            return path;
        web::downloadFile(FORMAT_THUMB + comic.coverPath, path, (site::SiteId)comic.site);
        return path;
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
    std::string getPath(model::comic comic, int page, bool thumb){
        site::ISiteAdapter *adapter = site::adapterFor((site::SiteId)comic.site);
        std::string dir = std::string("sdmc:/switch/ComicNX/comics/") +
                          site::siteDir((site::SiteId)comic.site) + "/" + comic.id + "/";
        fs::mkpath(dir);
        // cache hit -> return without touching the network at all
        std::string base = std::to_string(page) + (thumb ? "t" : "");
        std::string cached = site::eh::findCachedPath(dir, base, fs::fileExists);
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
        return path;
    }
    bool downloadFile(std::string url, std::string fileName, site::SiteId siteId){
        if(fs::fileExists(fileName)){
            return false;
        }
        // C8-fix review finding 1: pace the image GET with the site adapter's
        // throttle BEFORE issuing it. The throttle state is per-adapter and
        // shared with the adapter's own httpGet(), so a signed e-hentai image
        // URL downloaded right after show-page resolution waits out the
        // remainder of minRequestIntervalSeconds() instead of firing
        // back-to-back. The wait is far below the signed-URL TTL, so
        // resolve-then-download-immediately semantics are preserved.
        site::adapterFor(siteId)->pace();
        PRINTF("INFO: downloading %s to %s...\n", url.c_str(), fileName.c_str());
        swurl::WebRequest * request = new swurl::WebRequest(url.c_str());
        PRINTF("INFO: finished making response");
        swurl::SessionManager::makeRequest(request);
        return fs::writeFile(fileName, request->response.rawResponseBody);
    }
    void onProgressChanged(swurl::WebRequest * request, double progress) {
        PRINTF("INFO: progress=%g\n", progress);
    }
    void onCompleted(swurl::WebRequest * request) {
        PRINTF("INFO: Download Completed with status code %lx\n", request->response.statusCode);
    }
    void onError(swurl::WebRequest * request, std::string error) {
        PRINTF("ERROR:  %s\n", error.c_str());
    }
}
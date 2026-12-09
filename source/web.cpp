#include "web.hpp"
#include "site.hpp"
#include "site_eh.hpp"

namespace web {
    model::CLang getLanguage(std::string langName) {
        if(langName == "japanese") return model::CLang::JP;
        if(langName == "chinese") return model::CLang::CN;
        if(langName == "english") return model::CLang::UK;
        return model::CLang::UNKNOWN;
    }
    model::FType getFtype(const Value& imageJson) {
        std::string fTypeValue = imageJson["t"].GetString();
        if(fTypeValue == std::string("j")){
            return model::JPG;
        } else if(fTypeValue == std::string("p")){
            return model::PNG;
        } else if(fTypeValue == std::string("g")){
            return model::GIF;
        } else {
            PRINTF("ERROR: %s is unsupported\n", fTypeValue.c_str());
            return model::FType::UNSUPPORTED;
        }
    }
    model::tag getTag(const Value& tagJson) {
        model::tag tag = *new model::tag;
        tag.name = tagJson["name"].GetString();
        tag.type = tagJson["type"].GetString();
        tag.id = tagJson["id"].GetInt();
        tag.count = tagJson["count"].GetInt();
        return tag;
    }
    model::comic getComic(const Value& comicJson) {
        model::comic * comic = new model::comic;
        const Value& idValue = comicJson["id"];
        switch(idValue.GetType()){
            case kStringType:
                comic->id = idValue.GetString();
                break;
            case kNumberType:
                comic->id = std::to_string(idValue.GetInt());
                break;
            default:
                break;
        }
        const Value& mediaIdValue = comicJson["media_id"];
        switch(mediaIdValue.GetType()){
            case kStringType:
                comic->mediaId = mediaIdValue.GetString();
                break;
            case kNumberType:
                comic->mediaId = std::to_string(mediaIdValue.GetInt());
                break;
            default:
                break;
        }
        comic->name = comicJson["title"]["pretty"].GetString();
        comic->mediaFType.push_back(getFtype(comicJson["images"]["cover"]));
        comic->mediaFType.push_back(getFtype(comicJson["images"]["thumbnail"]));
        comic->timestamp = comicJson["upload_date"].GetUint64();
        comic->pages = comicJson["num_pages"].GetInt();
        comic->favorites = comicJson["num_favorites"].GetInt();

        const Value& images = comicJson["images"]["pages"];
        if(images.IsArray()){
            for(const Value& image : images.GetArray())
                comic->mediaFType.push_back(getFtype(image));
        }
        const Value& tags = comicJson["tags"];
        if(tags.IsArray()){
            for(const Value& tagJson : tags.GetArray()){
                model::tag tag = getTag(tagJson);
                if((tag.type == "language") && ((tag.name == "japanese") || (tag.name == "chinese") || (tag.name == "english"))){
                    comic->language = getLanguage(tag.name);
                }
                comic->tags.push_back(tag);
            }
        }
        return *comic;
    }
    std::vector<model::comic> getComics(Document pageDocument){
        std::vector<model::comic> comics;
        if(pageDocument.HasMember("result")){
            const Value& result = pageDocument["result"];
            if(result.IsArray())
                for(const Value& comic : result.GetArray())
                    comics.push_back(getComic(comic));
        }
        return comics;
    }
    std::vector<model::comic> getComicsFromVal(const Value& resultJson){
        std::vector<model::comic> comics;
        if(resultJson.IsArray())
            for(const Value& comic : resultJson.GetArray())
                comics.push_back(getComic(comic));

        return comics;
    }
    model::page getComics(std::string url) {
        model::page *page = new model::page();
        PRINTF("INFO: searching with url: %s\n", url.c_str());
        swurl::WebRequest *request = new swurl::WebRequest(url);
        swurl::SessionManager::makeRequest(request);
        if(request->response.statusCode != 200) return *page;
        Document d;
        d.Parse(request->response.rawResponseBody.c_str());
        if(d.HasMember("error")) return *page;
        page->maxPages = d["num_pages"].GetInt();
        page->comics = getComicsFromVal(d["result"]);
        PRINTF("INFO: returning page with %lx comics\n", page->comics.size());
        return *page;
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
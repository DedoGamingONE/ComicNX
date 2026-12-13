// Pure search/listing path — see include/search_path.hpp for the contract.
// The JSON mappers below are moved VERBATIM from web.cpp (C11's guarded
// access helpers included) so the exact shipping parse code is what the host
// tests exercise against recorded live API responses.
#include "search_path.hpp"
#include "comicnx.hpp"
#include "rapidjson/document.h"

#include <cctype>
#include <algorithm>

namespace searchpath {

    using namespace rapidjson;

    namespace {
        // ------------------------------------------------------------------
        // Guarded JSON access helpers (verbatim from web.cpp — C11).
        // The nhentai v2 API (FastAPI/OpenAPI 3.1) makes optionals genuinely
        // nullable and dropped several members the legacy parser read with
        // unguarded rapidjson operator[] (which asserts on missing members).
        // Every field access goes through these helpers.
        // ------------------------------------------------------------------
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
    }

    std::string nhentaiThumbUrl(const std::string& path) {
        size_t begin = 0;
        while (begin < path.size() && path[begin] == '/') begin++;
        if (begin == path.size()) return std::string();
        std::string relative = path.substr(begin);
        if (relative.compare(0, 10, "galleries/") != 0)
            relative = "galleries/" + relative;
        return FORMAT_THUMB + relative;
    }

    // ----------------------------------------------------------------------
    // Input normalization
    // ----------------------------------------------------------------------
    bool normalizeInput(const std::string &raw, std::string &out) {
        size_t b = 0, e = raw.size();
        while(b < e && isspace((unsigned char)raw[b])) b++;
        while(e > b && isspace((unsigned char)raw[e - 1])) e--;
        std::string s;
        s.reserve(e - b);
        for(size_t i = b; i < e; i++)
            s += (raw[i] == ' ') ? '+' : raw[i];
        if(s.empty()) return false;
        out = s;
        return true;
    }

    std::string manualTagQuery(const std::string &normalizedName) {
        return "tag:" + normalizedName;
    }

    // ----------------------------------------------------------------------
    // Listing request construction
    // ----------------------------------------------------------------------
    listingRequest listingRequestFor(model::searchMode mode,
                                     const std::string &searchString,
                                     const model::tag &searchTag) {
        listingRequest req;
        switch(mode) {
            case model::searchMode::ALL:    break;
            case model::searchMode::SEARCH: req.query = searchString; break;
            case model::searchMode::TAG:
                // picked tag (id >= 0): pass the name AND the id — nhentai uses
                // its v2 /galleries/tagged endpoint, e-hentai lo-fi searches the
                // name; manual tag (id < 0, issue #5): the search syntax
                // "tag:<name>" (verified live 2026-12-09, both sites).
                if(searchTag.id >= 0) { req.query = searchTag.name; req.tagId = searchTag.id; }
                else                  { req.query = manualTagQuery(searchTag.name); }
                break;
        }
        return req;
    }

    std::string nhentaiListingUrl(const listingRequest &req) {
        std::string url;
        int taggedId = req.tagId;
        if(taggedId < 0 && req.query.empty() && req.englishOnly)
            taggedId = kEnglishTagId;
        if(taggedId >= 0) {
            url = FORMAT_TAGGED;
            url += "?tag_id=";
            url += std::to_string(taggedId);
            url += "&page=";
            url += std::to_string(req.pageNo);
            url += "&per_page=25";
        } else if(req.query.empty()) {
            url = FORMAT_GALLERIES;
            url += "?page=";
            url += std::to_string(req.pageNo);
            url += "&per_page=25";
        } else {
            url = FORMAT_SEARCH;
            url += "?query=";
            url += req.query; // normalizeInput already '+'-encodes spaces
            url += "&page=";
            url += std::to_string(req.pageNo);
        }
        if(req.popular && !req.query.empty()) {
            // v2 sort enum: date|popular|popular-today|popular-week|
            // popular-month (OpenAPI spec re-checked 2026-12-13).
            // /galleries (the empty-query "all" browse) has no sort
            // parameter - live re-probe 2026-12-13: every sort variant
            // returns the identical sequence - and the ALL-mode toggle is
            // blocked in showOptions via searchpath::sortToggleFor, so
            // this only ever fires for search/tagged (both endpoints
            // honor the enum, live-verified the same day).
            url += "&sort=popular";
        }
        return url;
    }

    std::string ehListingUrl(const listingRequest &req, const std::string &cursor) {
        std::string url = FORMAT_EH_LOFI;
        // Compose the positive query, optional language term, then optional
        // AI exclusion in f_search. Empty-query browse can carry either
        // option alone or both together. Cursor replay keys off the completed
        // f_search value.
        std::string fsearch;
        if(!req.query.empty())
            fsearch = site::eh::encodeQuery(req.query);
        if(req.englishOnly)
            fsearch += (fsearch.empty() ? "" : "+") + site::eh::encodeQuery("language:english");
        if(req.aiExclude)
            fsearch += (fsearch.empty() ? "" : "+") + std::string("-ai_generated");
        if(!fsearch.empty())
            url += "?f_search=" + fsearch;
        if(req.pageNo > 1 && !cursor.empty())
            // the cursor joins the SAME query string: '&' whenever f_search
            // is present (including the aiExclude-only empty-query case),
            // '?' otherwise (the pre-G4 rule keyed on req.query.empty()).
            url += fsearch.empty() ? ("?next=" + cursor) : ("&next=" + cursor);
        return url;
    }

    // ----------------------------------------------------------------------
    // G4 hide-AI-generated filter (pure predicate seam)
    // ----------------------------------------------------------------------
    namespace {
        // trimmed, case-insensitive comparison against kAiGeneratedTagName
        // (lo-fi tag names are entity-decoded at parse time; the trim guards
        // exotic spacing, the case fold guards markup drift - the backstop's
        // whole job is catching what the server-side exclusion leaks).
        bool eqAiTagName(const std::string &s) {
            size_t b = 0, e = s.size();
            while(b < e && isspace((unsigned char)s[b])) b++;
            while(e > b && isspace((unsigned char)s[e - 1])) e--;
            const std::string &name = kAiGeneratedTagName;
            if(e - b != name.size()) return false;
            for(size_t i = 0; i < name.size(); i++) {
                char c = s[b + i];
                if(c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
                if(c != name[i]) return false;
            }
            return true;
        }
        bool eqEnglishTagName(const std::string &s) {
            size_t b = 0, e = s.size();
            while(b < e && isspace((unsigned char)s[b])) b++;
            while(e > b && isspace((unsigned char)s[e - 1])) e--;
            const std::string &name = kEnglishTagName;
            if(e - b != name.size()) return false;
            for(size_t i = 0; i < name.size(); i++) {
                char c = s[b + i];
                if(c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
                if(c != name[i]) return false;
            }
            return true;
        }
        // stable in-place drop: survivors keep their order, dropped count out
        template<bool (*Pred)(const model::comic &)>
        int filterWith(std::vector<model::comic> &comics) {
            auto newEnd = std::stable_partition(comics.begin(), comics.end(),
                [](const model::comic &c) { return !Pred(c); });
            int dropped = (int)(comics.end() - newEnd);
            comics.erase(newEnd, comics.end());
            return dropped;
        }
        template<bool (*Pred)(const model::comic &)>
        int filterKeeping(std::vector<model::comic> &comics) {
            auto newEnd = std::stable_partition(comics.begin(), comics.end(),
                [](const model::comic &c) { return Pred(c); });
            int dropped = (int)(comics.end() - newEnd);
            comics.erase(newEnd, comics.end());
            return dropped;
        }
    }

    bool hasAiTagByName(const model::comic &c) {
        for(size_t i = 0; i < c.tags.size(); i++)
            if(eqAiTagName(c.tags[i].name)) return true;
        return false;
    }

    bool hasAiTagById(const model::comic &c) {
        for(size_t i = 0; i < c.tagIds.size(); i++)
            if(c.tagIds[i] == kAiGeneratedTagId) return true;
        // enriched comics carry named tags with their real ids
        for(size_t i = 0; i < c.tags.size(); i++)
            if(c.tags[i].id == kAiGeneratedTagId) return true;
        return false;
    }

    bool isAiGenerated(const model::comic &c) {
        return hasAiTagByName(c) || hasAiTagById(c);
    }

    int filterAiGeneratedByName(std::vector<model::comic> &comics) {
        return filterWith<hasAiTagByName>(comics);
    }

    int filterAiGeneratedById(std::vector<model::comic> &comics) {
        return filterWith<hasAiTagById>(comics);
    }

    bool hasEnglishTagByName(const model::comic &c) {
        for(size_t i = 0; i < c.tags.size(); i++)
            if(c.tags[i].type == "language" && eqEnglishTagName(c.tags[i].name)) return true;
        return false;
    }

    bool hasEnglishTagById(const model::comic &c) {
        for(size_t i = 0; i < c.tagIds.size(); i++)
            if(c.tagIds[i] == kEnglishTagId) return true;
        for(size_t i = 0; i < c.tags.size(); i++)
            if(c.tags[i].id == kEnglishTagId) return true;
        return false;
    }

    bool isEnglish(const model::comic &c) {
        return hasEnglishTagByName(c) || hasEnglishTagById(c);
    }

    int filterEnglishByName(std::vector<model::comic> &comics) {
        return filterKeeping<hasEnglishTagByName>(comics);
    }

    int filterEnglishById(std::vector<model::comic> &comics) {
        return filterKeeping<hasEnglishTagById>(comics);
    }

    // ----------------------------------------------------------------------
    // Response classification
    // ----------------------------------------------------------------------
    model::fetchStatus classifyFetch(bool transportOk, long httpStatus) {
        if(!transportOk) return model::fetchStatus::TRANSPORT_ERROR;
        if(httpStatus == 200) return model::fetchStatus::OK;
        if(httpStatus == 429) return model::fetchStatus::RATE_LIMITED;
        return model::fetchStatus::HTTP_ERROR;
    }

    std::string statusMessage(model::fetchStatus st, long httpStatus) {
        switch(st) {
            case model::fetchStatus::OK:              return "";
            case model::fetchStatus::NO_RESULTS:      return "no results";
            case model::fetchStatus::RATE_LIMITED:    return "rate-limited (HTTP 429) - retry later";
            case model::fetchStatus::HTTP_ERROR:      return "server error (HTTP " + std::to_string(httpStatus) + ")";
            case model::fetchStatus::TRANSPORT_ERROR: return "network error - connection stalled or lost";
            case model::fetchStatus::PARSE_ERROR:     return "unexpected response";
        }
        return "error";
    }

    // ----------------------------------------------------------------------
    // FType derivation (verbatim from web.cpp)
    // ----------------------------------------------------------------------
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
        if(!ext.empty()) { PRINTF("ERROR: %s is unsupported\n", ext.c_str()); }
        return model::FType::UNSUPPORTED;
    }

    // ----------------------------------------------------------------------
    // JSON mappers (verbatim from web.cpp — C11)
    // ----------------------------------------------------------------------
    model::CLang getLanguage(const std::string &langName) {
        if(langName == "japanese") return model::CLang::JP;
        if(langName == "chinese") return model::CLang::CN;
        if(langName == "english") return model::CLang::UK;
        return model::CLang::UNKNOWN;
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
        // G4 (hide-AI): v2 LIST items carry "tag_ids" (bare ints, no names);
        // capture them for the client-side AI filter. Guarded like every
        // other member; non-int entries are skipped (the recorded live shape
        // is bare ints, G0 appendix C). Named tags stay deferred: the grid
        // and the detail tag menu must not depend on tag data before the
        // detail fetch (RichMenu guards UNKNOWN).
        const Value *tagIds = member(itemJson, "tag_ids");
        if(tagIds != nullptr && tagIds->IsArray()) {
            for(const Value &tagIdJson : tagIds->GetArray()) {
                if(tagIdJson.IsInt())
                    comic->tagIds.push_back(tagIdJson.GetInt());
            }
        }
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

    // ----------------------------------------------------------------------
    // Body-level entry points (what the device fetch path + tests call)
    // ----------------------------------------------------------------------
    model::page parseGalleryListBody(const std::string &jsonBody) {
        model::page page;
        Document d;
        d.Parse(jsonBody.c_str());
        if(d.HasParseError() || !d.IsObject()) {
            page.status = model::fetchStatus::PARSE_ERROR;
            return page;
        }
        // The legacy API signalled errors with an "error" member; the v2 API
        // uses HTTP statuses, but keep the guard (a 200 error document must
        // not masquerade as an empty result set).
        if(d.HasMember("error")) {
            page.status = model::fetchStatus::PARSE_ERROR;
            return page;
        }
        int numPages = 0;
        if(getInt(d, "num_pages", numPages)) page.maxPages = numPages;
        // NOTE: /api/v2/galleries/popular returns a BARE ARRAY (no result
        // wrapper) - the app keeps popular = search?sort=popular, and the
        // member() guard below makes a wrapper-less document harmless anyway.
        const Value *result = member(d, "result");
        if(result != nullptr) page.comics = getComicsFromVal(*result);
        if(page.comics.empty()) {
            // valid envelope, zero items -> explicit empty state (RC-2)
            page.status = model::fetchStatus::NO_RESULTS;
            page.maxPages = 1; // nothing to page through
        } else {
            page.status = model::fetchStatus::OK;
            if(page.maxPages < 1) page.maxPages = 1;
        }
        return page;
    }

    bool parseGalleryDetailBody(const std::string &jsonBody, model::comic &out) {
        Document d;
        d.Parse(jsonBody.c_str());
        if(d.HasParseError() || !d.IsObject()) return false;
        if(d.HasMember("error")) return false;
        out = getComic(d);
        return true;
    }

    void mergeComicDetail(model::comic &base, const model::comic &detail) {
        // Detail wins where present; list-derived values remain the fallback
        // (verbatim rule from fetchComicDetail, C11 change #4).
        if(!detail.name.empty()) base.name = detail.name;
        if(!detail.mediaId.empty()) base.mediaId = detail.mediaId;
        if(!detail.coverPath.empty()) base.coverPath = detail.coverPath;
        if(!detail.thumbnailPath.empty()) base.thumbnailPath = detail.thumbnailPath;
        if(detail.timestamp != 0) base.timestamp = detail.timestamp;
        if(detail.pages > 0) base.pages = detail.pages;
        if(detail.favorites > 0) base.favorites = detail.favorites;
        if(detail.pages > 0 && detail.mediaFType.size() > 1) base.mediaFType = detail.mediaFType;
        if(!detail.tags.empty()) {
            base.tags = detail.tags;
            base.language = detail.language;
        }
    }

    // ----------------------------------------------------------------------
    // Display header
    // ----------------------------------------------------------------------
    std::string listingHeader(model::searchMode mode,
                              const std::string &searchString,
                              const model::tag &searchTag,
                              bool popular, int page, int maxPage) {
        std::string topStr;
        switch(mode) {
            case model::searchMode::ALL:    topStr += "all";           break;
            case model::searchMode::SEARCH:{
                std::string tmpString = searchString;
                for(size_t i = 0; i < tmpString.size(); i++) {
                    if(tmpString[i] == '+')
                        tmpString[i] = ' ';
                }
                topStr += tmpString;
                break;
            }
            case model::searchMode::TAG:{
                topStr += searchTag.name;
                break;
            }
        }
        topStr += " sort by: ";
        if(mode != model::searchMode::ALL && popular) topStr += "popular";
        else topStr += "date";
        topStr += " (page: ";
        topStr += std::to_string(page);
        if(maxPage > 0) {
            topStr += "/";
            topStr += std::to_string(maxPage);
        }
        topStr += ")";
        return topStr;
    }

    // ----------------------------------------------------------------------
    // v2.1.0 global sort decision (card t_e6a4c12c). The probe evidence is
    // recorded on-card; the consolidated, re-runnable probe script is
    // tools/probe_sort_support.py. Summary: neither site's empty-query
    // browse honors sort (nhentai /api/v2/galleries ignores every sort
    // value and its OpenAPI spec lists only page/per_page; /api/v2/search
    // rejects an empty query; e-hentai lo-fi ignores orderby/sort and the
    // anonymous main site has no sort UI), while nhentai /search and
    // /galleries/tagged DO honor the documented sort enum (live reorders
    // verified 2026-12-13). So the ALL-mode toggle stays blocked with an
    // honest per-site statement instead of a client-side fake sort over
    // paginated results, and SEARCH/TAG pass through unchanged.
    // ----------------------------------------------------------------------
    sortToggleDecision sortToggleFor(model::searchMode mode, site::SiteId siteId) {
        sortToggleDecision d;
        if(mode != model::searchMode::ALL)
            return d; // SEARCH/TAG: the toggle proceeds exactly as shipped
        d.blocked = true;
        d.title = "not possible for all";
        d.body = (siteId == site::SITE_NHENTAI)
            ? "the 'all' browse has no sort parameter (re-probed 2026-12-13).\n"
              "/api/v2/galleries ignores sort; /search needs a query.\n"
              "sort still works inside searches and tag listings."
            : "the 'all' browse has no sort parameter (re-probed 2026-12-13).\n"
              "lo-fi ignores sort and orderby; listings are newest first.";
        return d;
    }
}
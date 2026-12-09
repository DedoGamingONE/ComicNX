#pragma once

#include "comicnx.hpp"
#include <Swurl.hpp>
#include "fs.hpp"
#include "site.hpp"
#include "rapidjson/rapidjson.h"
#include "rapidjson/document.h"
#include "rapidjson/stringbuffer.h"

using namespace rapidjson;
namespace web {
    // CDN hosts (verified 2026-12-08 still serving the v2 path formats, HTTP 206:
    // t.nhentai.net/galleries/<media_id>/thumb.webp, .../thumb.jpg.webp, .../cover.jpg;
    // i.nhentai.net/galleries/<media_id>/<n>.jpg). The sanctioned alternative is
    // GET /api/v2/config -> image_servers i1-i4 / thumb_servers t1-t4; the old
    // unnumbered hosts are kept per the C11 design contract (minimal change).
    // NOTE: cover.jpg is served by the THUMB hosts — i.nhentai.net drops the
    // connection on cover paths (3/3 probe failures), so covers use FORMAT_THUMB.
    static std::string FORMAT_THUMB = "https://t.nhentai.net/galleries/";
    static std::string FORMAT_IMG = "https://i.nhentai.net/galleries/";
    // nhentai v2 API (https://nhentai.net/api/v2/docs). The legacy /api/galleries/*
    // paths are dead: HTTP 403 "Use new API https://nhentai.net/api/v2/docs".
    // Query strings are appended by the caller (see MainLayout::loadPage).
    static std::string FORMAT_API_V2 = "https://nhentai.net/api/v2/";
    static std::string FORMAT_GALLERIES = "https://nhentai.net/api/v2/galleries";   // list; detail = FORMAT_GALLERIES + "/" + id
    static std::string FORMAT_SEARCH = "https://nhentai.net/api/v2/search";         // ?query=&page=&sort=date|popular|...
    static std::string FORMAT_TAGGED = "https://nhentai.net/api/v2/galleries/tagged"; // ?tag_id=&page=&per_page=
    model::page getComics(std::string url);
    std::string getPath(model::comic comic, int page, bool thumb);
    std::string getCoverPath(model::comic comic);
    bool fetchComicDetail(model::comic &comic);
    // Downloads url to fileName. `site` selects the adapter whose
    // minRequestIntervalSeconds() throttle paces this request — the signed
    // e-hentai image GET must be paced together with the show/grid-page
    // resolution that produced it (C8-fix review finding 1). Adapters with a
    // 0 interval (nhentai) are unaffected.
    bool downloadFile(std::string url, std::string path, site::SiteId siteId);
    void onProgressChanged(swurl::WebRequest * request, double progress);
    void onCompleted(swurl::WebRequest * request);
    void onError(swurl::WebRequest * request, std::string error);
}
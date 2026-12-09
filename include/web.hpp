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
    static std::string FORMAT_THUMB = "https://t.nhentai.net/galleries/";
    static std::string FORMAT_IMG = "https://i.nhentai.net/galleries/";
    static std::string FORMAT_API = "https://nhentai.net/api/galleries/";
    model::page getComics(std::string url);
    std::string getPath(model::comic comic, int page, bool thumb);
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
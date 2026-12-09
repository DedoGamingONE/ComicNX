#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <pu/ui/ui_Types.hpp>

namespace model{
    // WEBP added for E-Hentai (lo-fi full pages are webp; Plutonium's SDL2_image
    // build already decodes it via IMG_INIT_WEBP). UNSUPPORTED must stay last.
    enum FType {JPG, PNG, GIF, WEBP, UNSUPPORTED};
    static const std::string FTypeStrings[] = {".jpg", ".png", ".gif", ".webp", ".unsupported"};
    enum CLang {JP, CN, UK, US, UNKNOWN};
    static const std::string CLangStrings[] = {"Japan", "China", "UK", "US"};
    struct tag{
        std::string name;
        std::string type;
        int id;
        int count;
        inline bool operator==(tag a) {
            return (a.id == id);
        };
    };
    struct comic {
        std::string name, id, mediaId;
        // E-Hentai: gallery token (from the /lofi/g/{gid}/{token}/ link) and the
        // listing cover image URL (ehgt.org thumbnail, usable directly).
        // nhentai comics leave both empty (mediaId stays nhentai-only).
        std::string token, thumb;
        std::vector<int> mediaFType;
        std::vector<tag> tags;
        uint64_t timestamp = 0;
        int pages = 0, favorites = 0;
        int language = CLang::UNKNOWN;
        // site::SiteId this comic came from (0 = nhentai, 1 = e-hentai);
        // web::getPath uses it to pick the right adapter for URL resolution
        int site = 0;
    };
    struct page {
        std::vector<model::comic> comics;
        int maxPages = 1;
    };
    struct theme {
        pu::ui::Color textColor, hoverColor, background, tagBg;
    };
    enum searchMode {
        ALL, SEARCH, TAG
    };
}
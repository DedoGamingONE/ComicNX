#pragma once

#include <string>
#include <vector>
#include <pu/ui/ui_Types.hpp>

namespace model{
    // WEBP added for the nhentai v2 API: ~60% of observed thumbnails are webp
    // (paths like galleries/<media_id>/thumb.webp or even thumb.jpg.webp).
    // Plutonium's renderer already inits SDL_image with IMG_INIT_WEBP, so no
    // decoder change is needed (see include/pu/ui/render/render_Renderer.hpp ImgAllFlags).
    enum FType {JPG, PNG, GIF, WEBP, UNSUPPORTED};
    static const std::string FTypeStrings[] = {".jpg", ".png", ".gif", ".webp", ".unsupported"};
    enum CLang {JP, CN, UK, US, UNKNOWN};
    static const std::string CLangStrings[] = {"Japan", "China", "UK", "US"};
    struct tag{
        std::string name;
        std::string type;
        int id = 0;
        int count = 0;
        inline bool operator==(tag a) {
            return (a.id == id);
        };
    };
    struct comic {
        std::string name, id, mediaId;
        // CDN-relative paths from the v2 API ("galleries/<media_id>/..."), verbatim:
        // thumbnailPath comes from list items, coverPath from the detail endpoint.
        std::string thumbnailPath, coverPath;
        std::vector<int> mediaFType;
        std::vector<tag> tags;
        uint64_t timestamp = 0;
        int pages = 0, favorites = 0;
        int language = CLang::UNKNOWN;
    };
    struct page {
        std::vector<model::comic> comics;
        int maxPages;
    };
    struct theme {
        pu::ui::Color textColor, hoverColor, background, tagBg;
    };
    enum searchMode {
        ALL, SEARCH, TAG
    };
}
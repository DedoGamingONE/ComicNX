#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <pu/ui/ui_Types.hpp>

namespace model{
    // WEBP added for the nhentai v2 API: ~60% of observed thumbnails are webp
    // (paths like galleries/<media_id>/thumb.webp or even thumb.jpg.webp).
    // Plutonium's renderer already inits SDL_image with IMG_INIT_WEBP, so no
    // decoder change is needed (see include/pu/ui/render/render_Renderer.hpp ImgAllFlags).
    // E-Hentai lo-fi full pages are webp as well (same decoder path).
    // UNSUPPORTED must stay last.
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
        // E-Hentai: gallery token (from the /lofi/g/{gid}/{token}/ link) and the
        // listing cover image URL (ehgt.org thumbnail, usable directly).
        // nhentai comics leave both empty (mediaId stays nhentai-only).
        std::string token, thumb;
        std::vector<int> mediaFType;
        std::vector<tag> tags;
        // G4 (hide-AI, t_509ca024): the v2 LIST item "tag_ids" member (ids
        // only - the list shape carries no tag names). Kept SEPARATE from
        // `tags` so the detail tag menu (which renders tag.name) never sees
        // nameless entries: listing filters use tagIds, while the detail
        // mapper fills `tags` as before.
        std::vector<int> tagIds;
        uint64_t timestamp = 0;
        int pages = 0, favorites = 0;
        int language = CLang::UNKNOWN;
        // site::SiteId this comic came from (0 = nhentai, 1 = e-hentai);
        // web::getPath uses it to pick the right adapter for URL resolution
        int site = 0;
    };
    // D1 (t_1f847469): explicit listing-fetch outcome. RC-2 root cause: every
    // failure mode (transport error, 429/4xx/5xx, unparseable body) used to
    // collapse into a silently empty page, so a failed search was
    // indistinguishable from "no results". Producers MUST set status;
    // consumers branch on it (searchpath::classifyFetch).
    enum class fetchStatus {
        OK,               // 200 + parsed payload (comics non-empty)
        NO_RESULTS,       // 200 + valid but empty envelope
        RATE_LIMITED,     // HTTP 429
        HTTP_ERROR,       // other non-200 HTTP status
        TRANSPORT_ERROR,  // curl-level failure: timeout/DNS/reset/abort
        PARSE_ERROR       // 200 but body unparseable / error document
    };
    struct page {
        std::vector<model::comic> comics;
        int maxPages = 1;
        fetchStatus status = fetchStatus::OK;
        std::string statusDetail; // optional detail (e.g. curl error text), for logs/UI
        // D1: the HTTP status the page was fetched with (0 = no HTTP response,
        // i.e. transport failure). UI error lines use it via statusMessage().
        long httpStatus = 0;
    };
    struct theme {
        // v2.1 semantic palette tokens.
        pu::ui::Color surfaceBg, surfacePanel, surfacePanelDim;
        pu::ui::Color fillRow, fillRowSelected;
        pu::ui::Color textPrimary, textSecondary, accent, focusRing;
        pu::ui::Color statusOk, statusWarn, statusInfo, statusError;
        pu::ui::Color focusRing;
        bool accentVariant = false;
        bool lightVariant = false;
        // Legacy aliases kept during the visual migration.
        pu::ui::Color textColor, hoverColor, background, tagBg;
    };
    enum searchMode {
        ALL, SEARCH, TAG
    };
}
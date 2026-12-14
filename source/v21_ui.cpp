#include "v21_ui.hpp"

#include <algorithm>

namespace designui {
namespace {
    const unsigned int kButtonA = 0x21D3;
    const unsigned int kButtonB = 0x21D2;
    const unsigned int kButtonX = 0x21D0;
    const unsigned int kButtonY = 0x21D1;
    const unsigned int kUp = 0x219F;
    const unsigned int kDown = 0x21A1;
    const unsigned int kLeft = 0x219E;
    const unsigned int kRight = 0x21A0;
    const unsigned int kL = 0x219C;
    const unsigned int kR = 0x219D;
    const unsigned int kMinus = 0x21FD;
    const unsigned int kPlus = 0x21FE;

    std::string withoutPhaseTiming(const std::string &line) {
        const std::size_t left = line.rfind('[');
        if(left == std::string::npos) return line;
        const std::size_t right = line.find(']', left + 1);
        if(right == std::string::npos) return line;
        const std::string token = line.substr(left + 1, right - left - 1);
        if(token.find(',') == std::string::npos || token.find('#') == std::string::npos)
            return line;
        std::size_t eraseFrom = left;
        while(eraseFrom > 0 && line[eraseFrom - 1] == ' ') --eraseFrom;
        return line.substr(0, eraseFrom) + line.substr(right + 1);
    }
}

std::vector<HintAction> hintActions(HintSurface surface) {
    switch(surface) {
        case HintSurface::Browse:
            return {
                {{kButtonA}, "open", 0},
                {{kButtonX}, "options", 1},
                {{kL, kR}, "page", 2},
                {{kButtonB}, "exit", 3},
                {{kPlus, kMinus}, "quit", 4},
            };
        case HintSurface::Detail:
            return {
                {{kButtonA}, "tag search", 0},
                {{kButtonX, kR}, "read", 1},
                {{kL}, "read from end", 2},
                {{kButtonY}, "download", 3},
                {{kButtonB}, "back", 4},
            };
        case HintSurface::Reader:
            return {
                {{kUp, kDown, kL, kR}, "page", 0},
                {{kButtonX}, "rotate", 1},
                {{kButtonB}, "back", 2},
            };
        case HintSurface::Downloads:
            return {
                {{kUp, kDown}, "select", 0},
                {{kButtonA}, "open", 1},
                {{kButtonX}, "resume/pause", 2},
                {{kButtonY}, "remove", 3},
                {{kButtonB}, "back", 4},
            };
        case HintSurface::Library:
            return {
                {{kUp, kDown}, "select", 0},
                {{kButtonA}, "open", 1},
                {{kButtonB}, "back", 2},
            };
        case HintSurface::Credits:
            return {
                {{kButtonA}, "reveal", 0},
                {{kButtonY}, "explicit art", 1},
                {{kButtonB}, "back", 2},
                {{kPlus, kMinus}, "quit", 3},
            };
        case HintSurface::Recovery:
            return {
                {{kButtonX}, "retry", 0},
                {{kButtonB}, "quit", 1},
                {{kPlus, kMinus}, "quit", 2},
            };
    }
    return {};
}

std::vector<std::string> categoryOptions() {
    return {"all", "search", "popular-toggle", "hide-ai-toggle", "english-toggle",
            "tag-search", "theme", "site", "downloads", "history", "save-search",
            "saved-searches"};
}

std::vector<HintAction> fitHintActions(
    const std::vector<HintAction> &actions,
    int availableWidth,
    const std::function<int(const HintAction &)> &measure,
    int segmentGap) {
    if(availableWidth < 0) availableWidth = 0;
    std::vector<HintAction> fitted = actions;
    auto totalWidth = [&]() {
        int width = fitted.empty() ? 0 : (int)(fitted.size() - 1) * segmentGap;
        for(const HintAction &action : fitted) width += std::max(0, measure(action));
        return width;
    };
    while(!fitted.empty() && totalWidth() > availableWidth) {
        auto drop = std::max_element(fitted.begin(), fitted.end(),
            [](const HintAction &a, const HintAction &b) {
                return a.dropPriority < b.dropPriority;
            });
        fitted.erase(drop);
    }
    return fitted;
}

std::vector<Badge> rowBadges(bool offline, bool ai, bool crossSite,
                             int siteId, Variant variant) {
    std::vector<Badge> badges;
    if(offline) badges.push_back({0xF0A0, BadgeRole::StatusOk});
    if(ai) badges.push_back({0xF544, variant == Variant::Accent
        ? BadgeRole::Accent : BadgeRole::StatusWarn});
    if(crossSite && (siteId == 0 || siteId == 1)) {
        badges.push_back({siteId == 0 ? 0xF518u : 0xF0ACu, BadgeRole::TextSecondary});
    }
    return badges;
}

RowMetadataFit fitRowMetadata(
    int availableWidth,
    int languageWidth,
    int idNaturalWidth,
    const std::vector<Badge> &badges,
    const std::function<int(const Badge &)> &measureBadge,
    int languageIdGap,
    int badgeGap) {
    RowMetadataFit result;
    result.badges = badges;
    availableWidth = std::max(0, availableWidth);
    languageWidth = std::max(0, languageWidth);
    idNaturalWidth = std::max(0, idNaturalWidth);
    languageIdGap = std::max(0, languageIdGap);
    badgeGap = std::max(0, badgeGap);

    auto badgeWidth = [&]() {
        int width = 0;
        for(const Badge &badge : result.badges)
            width += std::max(0, measureBadge(badge));
        return width;
    };
    auto requiredWidth = [&]() {
        const int gaps = (languageWidth > 0 ? languageIdGap : 0) +
                         (int)result.badges.size() * badgeGap;
        return languageWidth + idNaturalWidth + badgeWidth() + gaps;
    };

    // Badges arrive in display priority order (offline, AI, site), so
    // dropping from the end preserves the highest-priority survivors.
    while(result.badges.size() > 1 && requiredWidth() > availableWidth)
        result.badges.pop_back();

    const int fixedWidth = languageWidth + badgeWidth();
    const int gaps = (languageWidth > 0 ? languageIdGap : 0) +
                     (int)result.badges.size() * badgeGap;
    result.idWidth = std::max(0, std::min(idNaturalWidth,
        availableWidth - fixedWidth - gaps));
    return result;
}

std::string galleryProgressText(unsigned int imagesDone, unsigned int imagesTotal, unsigned int queuePosition) {
    if(imagesTotal <= 1) return {};
    return "gallery " + std::to_string(imagesDone) + "/" + std::to_string(imagesTotal) +
        (queuePosition > 1 ? " (#" + std::to_string(queuePosition) + ")" : "");
}

std::vector<StatusSegment> statusSegments(const StatusInput &input) {
    std::vector<StatusSegment> segments;
    if(!input.context.empty()) segments.push_back({0, input.context, StatusRole::Primary, 0});
    if(input.cacheCount > 0)
        segments.push_back({0xF1C0, "cache " + std::to_string(input.cacheCount), StatusRole::Info, 1});
    if(input.queueCount > 0)
        segments.push_back({0xF252, "queue " + std::to_string(input.queueCount), StatusRole::Info, 2});
    if(input.downloadCount > 0)
        segments.push_back({0xF0ED, "dl " + std::to_string(input.downloadCount), StatusRole::Info, 3});
    if(!input.galleryProgress.empty())
        segments.push_back({0xF0ED, input.galleryProgress, StatusRole::Info, 4});
    if(input.networkDown)
        segments.push_back({0xE069, "net down", StatusRole::Warn, 5});
    if(!input.alert.empty()) {
        std::string alert = input.verbose ? input.alert : withoutPhaseTiming(input.alert);
        unsigned int glyph = 0xF057;
        StatusRole role = StatusRole::Error;
        if(input.alertKind == AlertKind::Warn) {
            glyph = 0xF06A;
            role = StatusRole::Warn;
        } else if(input.alertKind == AlertKind::Ok) {
            glyph = 0xF058;
            role = StatusRole::Ok;
        }
        segments.push_back({glyph, alert, role, 6});
    }
    return segments;
}

std::vector<StatusSegment> fitStatusSegments(
    const std::vector<StatusSegment> &segments,
    int availableWidth,
    const std::function<int(const StatusSegment &)> &measure,
    int segmentGap) {
    if(availableWidth < 0) availableWidth = 0;
    std::vector<StatusSegment> fitted = segments;
    auto totalWidth = [&]() {
        int width = fitted.empty() ? 0 : (int)(fitted.size() - 1) * segmentGap;
        for(const StatusSegment &segment : fitted)
            width += std::max(0, measure(segment));
        return width;
    };
    while(!fitted.empty() && totalWidth() > availableWidth) {
        auto drop = std::max_element(fitted.begin(), fitted.end(),
            [](const StatusSegment &a, const StatusSegment &b) {
                return a.priority < b.priority;
            });
        fitted.erase(drop);
    }
    return fitted;
}

std::string utf8(unsigned int cp) {
    std::string out;
    if(cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if(cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if(cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if(cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    return out;
}

} // namespace designui

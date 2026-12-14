#pragma once

#include <functional>
#include <string>
#include <vector>

namespace designui {

enum class Variant { Dark, Light, Accent };
enum class HintSurface { Browse, Detail, Reader, Downloads, Library, Credits, Recovery };
enum class BadgeRole { TextSecondary, Accent, StatusOk, StatusWarn };
enum class StatusRole { Primary, Info, Warn, Error, Ok };
enum class AlertKind { Error, Warn, Ok };

struct HintAction {
    std::vector<unsigned int> glyphs;
    std::string label;
    int dropPriority = 0; // larger values are removed first
};

struct Badge {
    unsigned int glyph = 0;
    BadgeRole role = BadgeRole::TextSecondary;
};

struct RowMetadataFit {
    std::vector<Badge> badges;
    int idWidth = 0;
};

struct StatusInput {
    std::string context;
    int cacheCount = 0;
    int queueCount = 0;
    int downloadCount = 0;
    std::string galleryProgress;
    bool networkDown = false;
    std::string alert;
    AlertKind alertKind = AlertKind::Error;
    bool verbose = false;
};

struct StatusSegment {
    unsigned int glyph = 0;
    std::string text;
    StatusRole role = StatusRole::Primary;
    int priority = 0; // lower values are kept before higher values on overflow
};

std::vector<HintAction> hintActions(HintSurface surface);
std::vector<std::string> categoryOptions();
std::vector<HintAction> fitHintActions(
    const std::vector<HintAction> &actions,
    int availableWidth,
    const std::function<int(const HintAction &)> &measure,
    int segmentGap = 16);
std::vector<Badge> rowBadges(bool offline, bool ai, bool crossSite,
                             int siteId, Variant variant);
RowMetadataFit fitRowMetadata(
    int availableWidth,
    int languageWidth,
    int idNaturalWidth,
    const std::vector<Badge> &badges,
    const std::function<int(const Badge &)> &measureBadge,
    int languageIdGap = 10,
    int badgeGap = 8);
std::string galleryProgressText(unsigned int imagesDone, unsigned int imagesTotal, unsigned int queuePosition);
std::vector<StatusSegment> statusSegments(const StatusInput &input);
std::vector<StatusSegment> fitStatusSegments(
    const std::vector<StatusSegment> &segments,
    int availableWidth,
    const std::function<int(const StatusSegment &)> &measure,
    int segmentGap = 16);
std::string utf8(unsigned int codepoint);

} // namespace designui

#include "v21_ui.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {
    int checks = 0;
    int failures = 0;
    void expect(bool condition, const std::string &name) {
        ++checks;
        if(!condition) {
            ++failures;
            std::cerr << "FAIL: " << name << '\n';
        }
    }
}

int main() {
    using namespace designui;
    const auto options = categoryOptions();
    expect(options.size() == 12, "category menu includes theme and English-only entries");
    expect(options[4] == "english-toggle" && options[5] == "tag-search",
           "English-only toggle sits before tag search");
    expect(options[6] == "theme" && options[7] == "site",
           "theme entry is last before site and cancel-capable entries");

    const auto mainHints = hintActions(HintSurface::Browse);
    expect(mainHints.size() == 5, "browse has five ordered segments");
    expect(mainHints[0].glyphs == std::vector<unsigned int>{0x21D3} && mainHints[0].label == "open", "browse begins with A open");
    expect(mainHints[1].glyphs == std::vector<unsigned int>{0x21D0} && mainHints[1].label == "options", "browse X options follows A");
    expect(mainHints[2].glyphs == std::vector<unsigned int>({0x219C, 0x219D}) && mainHints[2].label == "page", "browse L/R page is grouped");
    expect(mainHints[4].glyphs == std::vector<unsigned int>({0x21FE, 0x21FD}), "browse +/- quit is last");

    const auto detailHints = hintActions(HintSurface::Detail);
    expect(detailHints.size() == 5, "detail has five segments");
    expect(detailHints[0].label == "tag search" && detailHints[1].label == "read" && detailHints[2].label == "read from end", "detail follows canonical action order");
    expect(detailHints[4].label == "back", "detail ends with back");

    const auto libraryHints = hintActions(HintSurface::Library);
    expect(libraryHints.size() == 3 && libraryHints[0].label == "select" &&
           libraryHints[1].label == "open" && libraryHints[2].label == "back",
           "history and saved-search lists expose select, open and back");
    const auto creditsHints = hintActions(HintSurface::Credits);
    expect(creditsHints.size() == 4 && creditsHints[0].label == "reveal" &&
           creditsHints[1].label == "explicit art" && creditsHints[2].label == "back" &&
           creditsHints[3].label == "quit", "credits hints document A, Y, back and quit without exposing the trigger");
    expect(creditsHints[0].glyphs == std::vector<unsigned int>{0x21D3} &&
           creditsHints[1].glyphs == std::vector<unsigned int>{0x21D1},
           "credits A reveal and Y explicit-variant bindings use their button glyphs");

    auto fitted = fitHintActions(mainHints, 180, [](const HintAction &action) {
        return (int)action.glyphs.size() * 27 + (int)action.label.size() * 10 + 4;
    }, 8);
    expect(fitted.size() < mainHints.size(), "hint fitter drops low-priority segments when necessary");
    expect(fitted.back().label != "quit", "quit is the first segment dropped");
    int fittedWidth = 0;
    for(const auto &action : fitted) fittedWidth += (int)action.glyphs.size() * 27 + (int)action.label.size() * 10 + 4;
    if(!fitted.empty()) fittedWidth += (int)(fitted.size() - 1) * 8;
    expect(fittedWidth <= 180, "fitted hint line stays within measured width");

    const auto badges = rowBadges(true, true, true, 0, Variant::Accent);
    expect(badges.size() == 3, "cross-site row has offline, AI and site badges");
    expect(badges[0].glyph == 0xF0A0 && badges[0].role == BadgeRole::StatusOk, "offline badge is first and uses success role");
    expect(badges[1].glyph == 0xF544 && badges[1].role == BadgeRole::Accent, "accent theme gives AI badge accent role");
    expect(badges[2].glyph == 0xF518 && badges[2].role == BadgeRole::TextSecondary, "nhentai cross-site badge uses book-open");
    expect(rowBadges(false, true, false, 0, Variant::Dark).size() == 1, "single-site row omits repeated site badge");
    const auto narrowMetadata = fitRowMetadata(130, 27, 100, badges,
        [](const Badge &badge) {
            if(badge.glyph == 0xF0A0) return 27;
            if(badge.glyph == 0xF544) return 34;
            return 30;
        });
    expect(narrowMetadata.badges.size() == 1 && narrowMetadata.badges[0].glyph == 0xF0A0,
           "metadata overflow drops site then AI before offline");
    expect(narrowMetadata.idWidth == 58,
           "metadata truncates id after preserving language and the offline badge");

    StatusInput status;
    status.context = "search: test";
    status.cacheCount = 2;
    status.queueCount = 1;
    status.downloadCount = 3;
    status.galleryProgress = "gallery 4/12 (#2)";
    status.networkDown = true;
    status.alert = "[network error]";
    status.verbose = true;
    const auto segments = statusSegments(status);
    expect(segments.size() == 7, "status includes context, cache, queue, downloads, gallery progress, network and alert");
    expect(segments[4].text == "gallery 4/12 (#2)", "gallery status renders image progress and queue position");
    expect(segments.front().text == "search: test" && segments.front().glyph == 0, "status context is first and has no glyph");
    expect(segments.back().text == "[network error]" && segments.back().glyph == 0xF057, "alert segment is last with error glyph");
    const auto fittedStatus = fitStatusSegments(segments, 180, [](const StatusSegment &segment) {
        if(segment.priority == 0) return 60;
        if(segment.priority == 1) return 50;
        if(segment.priority == 2) return 40;
        if(segment.priority == 3) return 30;
        if(segment.priority == 4) return 30;
        return 50;
    }, 10);
    expect(fittedStatus.size() == 3, "status fitter drops lowest priorities until the line fits");
    expect(fittedStatus[0].priority == 0 && fittedStatus[1].priority == 1 && fittedStatus[2].priority == 2,
           "status context, cache and queue survive before downloads, network and alert");
    int statusWidth = 20;
    for(const auto &segment : fittedStatus) statusWidth += segment.priority == 0 ? 60 : (segment.priority == 1 ? 50 : 40);
    expect(statusWidth <= 180, "fitted status line stays within its measured width");
    status.alert = "fetch failed [d1,c2,t3,f4,T5,#6]";
    status.verbose = false;
    const auto quietSegments = statusSegments(status);
    expect(quietSegments.back().text == "fetch failed", "non-verbose status omits the phase timing bracket");
    status.galleryProgress.clear();
    const auto noGallerySegments = statusSegments(status);
    expect(noGallerySegments.size() == 6, "single-file progress stays absent when gallery progress is empty");

    expect(galleryProgressText(4, 12, 2) == "gallery 4/12 (#2)", "gallery event formats live counts and queue position");
    expect(galleryProgressText(1, 1, 1).empty(), "single-file event is filtered before status rendering");
    StatusInput liveStatus;
    liveStatus.galleryProgress = galleryProgressText(2, 9, 1);
    expect(statusSegments(liveStatus).back().text == "gallery 2/9", "first gallery snapshot appears in status");
    liveStatus.galleryProgress = galleryProgressText(3, 9, 1);
    expect(statusSegments(liveStatus).back().text == "gallery 3/9", "subsequent gallery snapshot updates status");

    std::cout << "v21_ui_test: " << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

#pragma once

#include <pu/Plutonium>
#include <string>

namespace ui {
    // Height in pixels reserved at the bottom of every layout for the on-screen
    // button hint bar. Implements original issue HookedBehemoth/ComicNX#6
    // ("TODO: Show buttons for easier navigation"): since Plutonium's fonts
    // cannot render the Switch's private-use-area button glyphs, the hints use
    // plain ASCII button labels (A, B, X, L/R, +/-) instead.
    constexpr s32 HINT_BAR_HEIGHT = 44;

    // Adds a full-width bar at the bottom of the layout showing which buttons
    // the user can press on the current screen. Call it last so the bar (and
    // anything placed over it, like the reader's page counter) renders on top.
    void AddHintBar(pu::ui::Layout &layout, const std::string &hints);
}
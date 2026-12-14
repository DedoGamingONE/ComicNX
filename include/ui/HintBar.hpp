#pragma once

#include <pu/Plutonium>
#include <string>
#include "v21_ui.hpp"

namespace ui {
    // Height in pixels reserved at the bottom of every layout for the on-screen
    // button hint bar.
    constexpr s32 HINT_BAR_HEIGHT = 44;

    // Adds a full-width bar at the bottom of the layout showing which buttons
    // the user can press on the current screen. Call it last so the bar (and
    // anything placed over it, like the reader's page counter) renders on top.
    void AddHintBar(pu::ui::Layout &layout, designui::HintSurface surface);
    void ApplyHintBarTheme();
}
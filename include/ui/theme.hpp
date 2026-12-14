#pragma once

#include <pu/Plutonium>
#include "theme_palette.hpp"

namespace ui {
void applyThemePalette(theming::Variant variant);
void prepareThemedDialog(pu::ui::Dialog::Ref &dialog);
}

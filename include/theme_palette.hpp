#pragma once

#include <string>

namespace theming {

enum class Variant { Dark, Light, Accent };

struct Rgb {
    unsigned char r;
    unsigned char g;
    unsigned char b;
};

struct Palette {
    Rgb surfaceBg;
    Rgb surfacePanel;
    Rgb surfacePanelDim;
    Rgb fillRow;
    Rgb fillRowSelected;
    Rgb textPrimary;
    Rgb textSecondary;
    Rgb accent;
    Rgb focusRing;
    Rgb statusOk;
    Rgb statusWarn;
    Rgb statusInfo;
    Rgb statusError;
};

const Palette &palette(Variant variant);
const char *variantName(Variant variant);
bool parseVariant(const std::string &name, Variant &out);
// WCAG 2.1 relative-luminance contrast ratio.
double contrastRatio(Rgb foreground, Rgb background);

} // namespace theming

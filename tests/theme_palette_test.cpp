#include "theme_palette.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {
int failures = 0;
int checks = 0;

void check(bool condition, const char *message) {
    ++checks;
    if(!condition) {
        ++failures;
        std::fprintf(stderr, "FAIL: %s\n", message);
    }
}

void checkRgb(theming::Rgb actual, int r, int g, int b, const char *message) {
    check(actual.r == r && actual.g == g && actual.b == b, message);
}

void testVariantNames() {
    theming::Variant variant = theming::Variant::Dark;
    check(theming::parseVariant("dark", variant) && variant == theming::Variant::Dark,
          "dark variant parses");
    check(theming::parseVariant("light", variant) && variant == theming::Variant::Light,
          "light variant parses");
    check(theming::parseVariant("accent", variant) && variant == theming::Variant::Accent,
          "accent variant parses");
    check(!theming::parseVariant("Dark", variant), "variant parsing is case-sensitive");
    check(!theming::parseVariant("unknown", variant), "unknown variant is rejected");
    check(std::string(theming::variantName(theming::Variant::Dark)) == "dark",
          "dark variant serializes");
    check(std::string(theming::variantName(theming::Variant::Light)) == "light",
          "light variant serializes");
    check(std::string(theming::variantName(theming::Variant::Accent)) == "accent",
          "accent variant serializes");
}

void testPaletteTokens() {
    const auto &dark = theming::palette(theming::Variant::Dark);
    checkRgb(dark.surfaceBg, 13, 13, 13, "dark background token");
    checkRgb(dark.surfacePanel, 31, 31, 31, "dark panel token");
    checkRgb(dark.surfacePanelDim, 102, 102, 102, "dark dim panel token");
    checkRgb(dark.fillRow, 0, 0, 0, "dark row token");
    checkRgb(dark.fillRowSelected, 31, 31, 31, "dark selected row token");
    checkRgb(dark.textPrimary, 217, 217, 217, "dark primary text token");
    checkRgb(dark.textSecondary, 154, 154, 154, "dark secondary text token");
    checkRgb(dark.accent, 127, 178, 229, "dark accent token");
    checkRgb(dark.focusRing, 168, 208, 240, "dark focus ring token");
    checkRgb(dark.statusOk, 125, 201, 127, "dark success token");
    checkRgb(dark.statusWarn, 224, 179, 65, "dark warning token");
    checkRgb(dark.statusInfo, 127, 178, 229, "dark info token");
    checkRgb(dark.statusError, 224, 108, 92, "dark error token");

    const auto &light = theming::palette(theming::Variant::Light);
    checkRgb(light.surfaceBg, 245, 245, 245, "light background token");
    checkRgb(light.surfacePanel, 217, 217, 217, "light panel token");
    checkRgb(light.surfacePanelDim, 184, 184, 184, "light dim panel token");
    checkRgb(light.fillRow, 255, 255, 255, "light row token");
    checkRgb(light.fillRowSelected, 195, 195, 195, "light selected row token");
    checkRgb(light.textPrimary, 20, 20, 20, "light primary text token");
    checkRgb(light.textSecondary, 74, 77, 82, "light secondary text token");
    checkRgb(light.accent, 24, 90, 188, "light accent token");
    checkRgb(light.focusRing, 24, 90, 188, "light focus ring token");
    checkRgb(light.statusOk, 15, 92, 34, "light success token");
    checkRgb(light.statusWarn, 110, 74, 0, "light warning token");
    checkRgb(light.statusInfo, 20, 78, 148, "light info token");
    checkRgb(light.statusError, 146, 31, 22, "light error token");

    const auto &accent = theming::palette(theming::Variant::Accent);
    checkRgb(accent.surfaceBg, 13, 13, 13, "accent background token");
    checkRgb(accent.surfacePanel, 31, 31, 31, "accent panel token");
    checkRgb(accent.surfacePanelDim, 102, 102, 102, "accent dim panel token");
    checkRgb(accent.fillRow, 0, 0, 0, "accent row token");
    checkRgb(accent.fillRowSelected, 23, 58, 88, "accent selected row token");
    checkRgb(accent.textPrimary, 217, 217, 217, "accent primary text token");
    checkRgb(accent.textSecondary, 182, 198, 216, "accent secondary text token");
    checkRgb(accent.accent, 127, 178, 229, "accent color token");
    checkRgb(accent.focusRing, 255, 209, 102, "accent focus ring token");
    checkRgb(accent.statusOk, 125, 201, 127, "accent success token");
    checkRgb(accent.statusWarn, 224, 179, 65, "accent warning token");
    checkRgb(accent.statusInfo, 127, 178, 229, "accent info token");
    checkRgb(accent.statusError, 224, 108, 92, "accent error token");

    checkRgb(dark.focusRing, 168, 208, 240, "dark focus ring token");
    checkRgb(light.focusRing, 24, 90, 188, "light focus ring token");
    checkRgb(accent.focusRing, 255, 209, 102, "accent focus ring token");
}

double worstContrast(theming::Rgb fg, const std::vector<theming::Rgb> &fills) {
    double worst = 100.0;
    for(const auto fill : fills)
        worst = std::fmin(worst, theming::contrastRatio(fg, fill));
    return worst;
}

void testWcagContrastTargets() {
    for(const auto variant : {theming::Variant::Dark, theming::Variant::Light,
                              theming::Variant::Accent}) {
        const auto &p = theming::palette(variant);
        // Text roles are measured on row fills; surface-panel roles are used
        // separately by status text below. panelDim is the tag-menu surface,
        // not a fill token in the WCAG matrix.
        const std::vector<theming::Rgb> textFills = {
            p.fillRow, p.fillRowSelected
        };
        check(worstContrast(p.textPrimary, textFills) >= 4.5,
              "primary text meets 4.5:1 across every fill");
        check(worstContrast(p.textSecondary, textFills) >= 4.5,
              "secondary text meets 4.5:1 across every fill");

        const std::vector<theming::Rgb> statusTextFills = {p.surfaceBg, p.surfacePanel};
        check(worstContrast(p.statusOk, statusTextFills) >= 4.5,
              "success status text meets 4.5:1 on background and panel");
        check(worstContrast(p.statusWarn, statusTextFills) >= 4.5,
              "warning status text meets 4.5:1 on background and panel");
        check(worstContrast(p.statusInfo, statusTextFills) >= 4.5,
              "info status text meets 4.5:1 on background and panel");
        check(worstContrast(p.statusError, statusTextFills) >= 4.5,
              "error status text meets 4.5:1 on background and panel");

        const std::vector<theming::Rgb> rowFills = {p.fillRow, p.fillRowSelected};
        check(worstContrast(p.statusOk, rowFills) >= 3.0,
              "success badge glyph meets 3:1 on row fills");
        check(worstContrast(p.statusWarn, rowFills) >= 3.0,
              "warning badge glyph meets 3:1 on row fills");
        check(worstContrast(p.statusInfo, rowFills) >= 3.0,
              "info badge glyph meets 3:1 on row fills");
        check(worstContrast(p.statusError, rowFills) >= 3.0,
              "error badge glyph meets 3:1 on row fills");

        check(worstContrast(p.accent, textFills) >= 3.0,
              "accent role meets 3:1 across every fill");
        const std::vector<theming::Rgb> focusFills = {
            p.surfaceBg, p.surfacePanel, p.surfacePanelDim, p.fillRow, p.fillRowSelected
        };
        check(worstContrast(p.focusRing, focusFills) >= 3.0,
              "focus ring meets 3:1 across every interactive fill");
    }
}
}

int main() {
    testVariantNames();
    testPaletteTokens();
    testWcagContrastTargets();
    if(failures) {
        std::fprintf(stderr, "FAIL: %d/%d theme palette checks failed\n", failures, checks);
        return 1;
    }
    std::printf("PASS: %d theme palette checks\n", checks);
    return 0;
}

#include "theme_runtime.hpp"

#include "model.hpp"
#include "v22_ui_contract.hpp"

extern model::theme theme;

namespace theming {
namespace {

pu::ui::Color toUiColor(Rgb color) {
    return pu::ui::Color(color.r, color.g, color.b, 255);
}

} // namespace

void applyUiPalette(Variant variant) {
    const auto contractTheme = static_cast<designv22::Theme>(variant);
    const auto &palette = theming::palette(variant);
    theme.surfaceBg = toUiColor(designv22::colorForToken(contractTheme, designv22::Token::SurfaceBg));
    theme.surfacePanel = toUiColor(designv22::colorForToken(contractTheme, designv22::Token::SurfacePanel));
    theme.surfacePanelDim = toUiColor(designv22::colorForToken(contractTheme, designv22::Token::SurfacePanelDim));
    theme.fillRow = toUiColor(designv22::colorForToken(contractTheme, designv22::Token::FillRow));
    theme.fillRowSelected = toUiColor(designv22::colorForToken(contractTheme, designv22::Token::FillRowSelected));
    theme.textPrimary = toUiColor(designv22::colorForToken(contractTheme, designv22::Token::TextPrimary));
    theme.textSecondary = toUiColor(designv22::colorForToken(contractTheme, designv22::Token::TextSecondary));
    theme.accent = toUiColor(designv22::colorForToken(contractTheme, designv22::Token::Accent));
    theme.focusRing = toUiColor(designv22::colorForToken(contractTheme, designv22::Token::FocusRing));
    theme.statusOk = toUiColor(palette.statusOk);
    theme.statusWarn = toUiColor(palette.statusWarn);
    theme.statusInfo = toUiColor(palette.statusInfo);
    theme.statusError = toUiColor(palette.statusError);
    theme.accentVariant = variant == Variant::Accent;
    theme.lightVariant = variant == Variant::Light;
    theme.background = theme.surfaceBg;
    theme.textColor = theme.textPrimary;
    theme.hoverColor = theme.surfacePanel;
    theme.tagBg = theme.surfacePanelDim;
}

} // namespace theming

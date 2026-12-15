#include "v22_ui_contract.hpp"

#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {
int checks = 0;
int failures = 0;

void expect(bool condition, const std::string &message) {
    ++checks;
    if(!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

bool sameColor(theming::Rgb color, int r, int g, int b) {
    return color.r == r && color.g == g && color.b == b;
}
}

int main() {
    using namespace designv22;

    expect(items(Tab::Browse) == std::vector<Item>{Item::All, Item::Search,
        Item::PopularToggle, Item::TagSearch, Item::Site},
        "Browse tab order is fixed");
    expect(items(Tab::Preferences) == std::vector<Item>{Item::HideAiToggle,
        Item::EnglishToggle, Item::Theme, Item::LeftHandedToggle}, "Preferences tab order is fixed");
    expect(items(Tab::Library) == std::vector<Item>{Item::Downloads, Item::History,
        Item::SaveSearch, Item::SavedSearches}, "Library tab order is fixed");
    const Item displayedItems[] = {Item::All, Item::Search, Item::PopularToggle,
        Item::TagSearch, Item::Site, Item::HideAiToggle, Item::EnglishToggle,
        Item::Theme, Item::Downloads, Item::History, Item::SaveSearch,
        Item::SavedSearches};
    const char *displayLabels[] = {"All", "Search", "Popular", "Tag search", "Site",
        "Hide AI-generated", "English-only", "Theme", "Downloads", "History",
        "Save current search", "Saved searches"};
    for(std::size_t i = 0; i < 12; ++i)
        expect(std::string(itemLabel(displayedItems[i])) == displayLabels[i],
            "options display label matches the committed category spec");
    expect(std::string(itemLabel(Item::All)) != "an option.",
        "the placeholder copy is not used as an action label");
    expect(itemValue(Item::PopularToggle, true, false, false, "dark") == "On" &&
           itemValue(Item::HideAiToggle, false, true, false, "dark") == "On" &&
           itemValue(Item::EnglishToggle, false, false, true, "dark") == "On" &&
           itemValue(Item::Theme, false, false, false, "accent") == "accent",
        "toggle state and current theme value are trailing row values");
    expect(itemValue(Item::Search, false, false, false, "dark").empty(),
        "actions without persistent state have no trailing value");

    const auto geometry = panelGeometry();
    expect(geometry.surfaceWidth == 1280 && geometry.surfaceHeight == 720 &&
           geometry.panelX == 64 && geometry.panelY == 104 &&
           geometry.panelWidth == 1152 && geometry.panelHeight == 552,
        "Options panel geometry is pinned to the 1280x720 surface");
    expect(geometry.panelY + geometry.panelHeight + 20 == geometry.hintBarTop &&
           geometry.hintBarTop + geometry.hintBarHeight == geometry.surfaceHeight,
        "Options panel clears the 44 px hint bar with a 20 px gap");
    expect(geometry.tabWidth * 3 + geometry.tabGap * 2 == geometry.listWidth &&
           geometry.tabX == geometry.listX && geometry.tabY == 176 &&
           geometry.tabHeight == 52 && geometry.tabGap == 12,
        "three equal tabs exactly fill the content width");
    expect(geometry.listY == 248 && geometry.rowHeight == 56 &&
           geometry.rowGap == 8 && geometry.visibleRows == 5 &&
           geometry.listY + geometry.rowHeight * 5 + geometry.rowGap * 4 <=
               geometry.panelY + geometry.panelHeight,
        "five action rows fit within the Options panel");
    expect(geometry.focusInset == 4 && geometry.focusStroke == 3,
        "focus outline has the pinned 4 px inset and 3 px stroke");

    const Cursor initial = initialCursor();
    expect(initial.tab == Tab::Browse && initial.row == 0 && itemAt(initial) == Item::All,
        "options panel opens on Browse and focuses All");
    expect(moveCursor(initial, Direction::Up).row == 0,
        "up clamps at the first item instead of wrapping");
    const Cursor browseLast{Tab::Browse, 4};
    expect(moveCursor(browseLast, Direction::Down).row == 4,
        "down clamps at the last item instead of wrapping");
    expect(moveCursor(browseLast, Direction::Right).tab == Tab::Preferences &&
           moveCursor(browseLast, Direction::Right).row == 3 &&
                      itemAt(moveCursor(browseLast, Direction::Right)) == Item::LeftHandedToggle,
        "right changes tab and clamps the preserved row to its final item");
    expect(moveCursor(Cursor{Tab::Preferences, 1}, Direction::Left).tab == Tab::Browse &&
           moveCursor(Cursor{Tab::Preferences, 1}, Direction::Left).row == 1 &&
           itemAt(moveCursor(Cursor{Tab::Preferences, 1}, Direction::Left)) == Item::Search,
        "left changes tab and preserves the row when it exists");
    expect(moveCursor(Cursor{Tab::Browse, 0}, Direction::Left).tab == Tab::Browse &&
           moveCursor(Cursor{Tab::Library, 3}, Direction::Right).tab == Tab::Library,
        "horizontal tab navigation clamps at both ends");
    expect(moveCursor(Cursor{Tab::Preferences, 3}, Direction::Up).row == 2 &&
           moveCursor(Cursor{Tab::Preferences, 2}, Direction::Down).row == 3,
        "up and down navigate the action list on every tab");

    const Surface surfaces[] = {Surface::Lists, Surface::Rows, Surface::Dialogs,
        Surface::HintBar, Surface::OptionsModal, Surface::CreditsPage};
    const Role roles[] = {Role::Background, Role::Panel, Role::PrimaryText,
        Role::SecondaryText, Role::DefaultItemFill, Role::FocusedItemFill,
        Role::FocusStroke, Role::PrimaryActionFill, Role::PrimaryActionText,
        Role::ActiveTabMarker, Role::HintGlyph};
    const Token expected[6][11] = {
        {Token::SurfaceBg, Token::NotApplicable, Token::TextPrimary,
         Token::TextSecondary, Token::FillRow, Token::FillRowSelected,
         Token::FocusRing, Token::NotApplicable, Token::NotApplicable,
         Token::NotApplicable, Token::NotApplicable},
        {Token::NotApplicable, Token::SurfacePanelDim, Token::TextPrimary,
         Token::TextSecondary, Token::FillRow, Token::FillRowSelected,
         Token::FocusRing, Token::NotApplicable, Token::NotApplicable,
         Token::NotApplicable, Token::NotApplicable},
        {Token::SurfacePanel, Token::NotApplicable, Token::TextPrimary,
         Token::TextSecondary, Token::SurfacePanel, Token::FillRowSelected,
         Token::FocusRing, Token::FillRowSelected, Token::TextPrimary,
         Token::NotApplicable, Token::NotApplicable},
        {Token::SurfacePanel, Token::NotApplicable, Token::NotApplicable,
         Token::TextSecondary, Token::NotApplicable, Token::NotApplicable,
         Token::NotApplicable, Token::NotApplicable, Token::NotApplicable,
         Token::NotApplicable, Token::TextSecondary},
        {Token::SurfacePanel, Token::NotApplicable, Token::TextPrimary,
         Token::TextSecondary, Token::FillRow, Token::FillRowSelected,
         Token::FocusRing, Token::NotApplicable, Token::NotApplicable,
         Token::Accent, Token::NotApplicable},
        {Token::SurfaceBg, Token::SurfacePanel, Token::TextPrimary,
         Token::TextSecondary, Token::FillRow, Token::FillRowSelected,
         Token::FocusRing, Token::FillRowSelected, Token::TextPrimary,
         Token::NotApplicable, Token::NotApplicable}
    };
    for(int s = 0; s < 6; ++s) {
        for(int r = 0; r < 11; ++r) {
            expect(tokenFor(surfaces[s], roles[r]) == expected[s][r],
                "surface token matrix entry " + std::to_string(s) + "/" + std::to_string(r));
        }
    }

    const theming::Rgb tokenColors[3][9] = {
        {{13,13,13}, {31,31,31}, {102,102,102}, {0,0,0}, {31,31,31},
         {217,217,217}, {154,154,154}, {168,208,240}, {127,178,229}},
        {{245,245,245}, {217,217,217}, {184,184,184}, {255,255,255}, {195,195,195},
         {20,20,20}, {74,77,82}, {24,90,188}, {24,90,188}},
        {{13,13,13}, {31,31,31}, {102,102,102}, {0,0,0}, {23,58,88},
         {217,217,217}, {182,198,216}, {255,209,102}, {127,178,229}}
    };
    const Token colorTokens[] = {Token::SurfaceBg, Token::SurfacePanel,
        Token::SurfacePanelDim, Token::FillRow, Token::FillRowSelected,
        Token::TextPrimary, Token::TextSecondary, Token::FocusRing, Token::Accent};
    const Theme themes[] = {Theme::Dark, Theme::Light, Theme::Accent};
    for(int t = 0; t < 3; ++t) {
        for(int token = 0; token < 9; ++token) {
            expect(sameColor(colorForToken(themes[t], colorTokens[token]),
                             tokenColors[t][token].r, tokenColors[t][token].g,
                             tokenColors[t][token].b),
                "theme token resolves to its matrix RGB value " + std::to_string(t) + "/" + std::to_string(token));
        }
        for(int s = 0; s < 6; ++s) {
            for(int r = 0; r < 11; ++r) {
                const Token token = expected[s][r];
                if(token == Token::NotApplicable) continue;
                int tokenIndex = 0;
                while(colorTokens[tokenIndex] != token) ++tokenIndex;
                const auto actual = colorForToken(themes[t], token);
                expect(sameColor(actual, tokenColors[t][tokenIndex].r,
                                 tokenColors[t][tokenIndex].g, tokenColors[t][tokenIndex].b),
                    "surface matrix cell resolves to selected theme color " +
                    std::to_string(t) + "/" + std::to_string(s) + "/" + std::to_string(r));
            }
        }
    }

    const auto dark = focusRingColor(Theme::Dark);
    const auto light = focusRingColor(Theme::Light);
    const auto accent = focusRingColor(Theme::Accent);
    expect(sameColor(dark, 168, 208, 240), "dark focus.ring is #A8D0F0");
    expect(sameColor(light, 24, 90, 188), "light focus.ring is #185ABC");
    expect(sameColor(accent, 255, 209, 102), "accent focus.ring is #FFD166");
    for(const auto theme : {Theme::Dark, Theme::Light, Theme::Accent}) {
        const auto ring = focusRingColor(theme);
        const auto &palette = theming::palette(static_cast<theming::Variant>(theme));
        const theming::Rgb fills[] = {palette.surfaceBg, palette.surfacePanel,
            palette.surfacePanelDim, palette.fillRow, palette.fillRowSelected};
        for(const auto fill : fills)
            expect(theming::contrastRatio(ring, fill) >= 3.0,
                "focus ring meets 3:1 against every interactive surface fill");
    }

    expect(themeApplyMode() == ApplyMode::Live,
        "a confirmed theme change applies during the current session");
    expect(std::string(themeDialogCopy()) == "Theme changes apply immediately.",
        "theme dialog promises immediate application, not restart");

    const std::vector<Rect> hitTargets = {{10, 20, 100, 40}, {110, 20, 100, 40}};
    const int currentSelection = 0;
    const int touchedTarget = hitTest(hitTargets, 150, 30);
    expect(touchedTarget == 1 && touchedTarget != currentSelection,
        "touch hit-testing returns the pressed element, not current selection");
    expect(hitTest(hitTargets, 210, 30) == kNoTarget,
        "touch outside all elements does not fall back to current selection");
    const std::vector<Rect> overlap = {{10, 10, 80, 80}, {30, 30, 80, 80}};
    expect(hitTest(overlap, 40, 40) == 1,
        "overlapping hit targets resolve to the last drawn element");
    expect(classifyTouchMovement(7, 0) == TouchGesture::Tap &&
           classifyTouchMovement(0, -7) == TouchGesture::Tap,
        "movement below the drag threshold remains a tap");
    expect(classifyTouchMovement(8, 0) == TouchGesture::Scroll &&
           classifyTouchMovement(0, -8) == TouchGesture::Scroll,
        "movement at the drag threshold becomes a scroll and cancels activation");

    if(failures) {
        std::cerr << "FAIL: " << failures << "/" << checks << " v2.2 contract checks\n";
        return EXIT_FAILURE;
    }
    std::cout << "PASS: " << checks << " v2.2 contract checks\n";
    return EXIT_SUCCESS;
}

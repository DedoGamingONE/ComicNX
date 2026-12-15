#pragma once

#include "theme_palette.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace designv22 {

enum class Theme { Dark, Light, Accent };
enum class Tab { Browse, Preferences, Library };
enum class Direction { Up, Down, Left, Right };
enum class Item {
    All,
    Search,
    PopularToggle,
    TagSearch,
    Site,
    HideAiToggle,
    EnglishToggle,
    Theme,
    Downloads,
    History,
    SaveSearch,
    SavedSearches,
    LeftHandedToggle
};
enum class Surface { Lists, Rows, Dialogs, HintBar, OptionsModal, CreditsPage };
enum class Role {
    Background,
    Panel,
    PrimaryText,
    SecondaryText,
    DefaultItemFill,
    FocusedItemFill,
    FocusStroke,
    PrimaryActionFill,
    PrimaryActionText,
    ActiveTabMarker,
    HintGlyph
};
enum class Token {
    NotApplicable,
    SurfaceBg,
    SurfacePanel,
    SurfacePanelDim,
    FillRow,
    FillRowSelected,
    TextPrimary,
    TextSecondary,
    FocusRing,
    Accent
};
enum class ApplyMode { Live, Restart };
enum class TouchGesture { Tap, Scroll };

struct Cursor {
    Tab tab = Tab::Browse;
    std::size_t row = 0;
};

struct Rect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

struct PanelGeometry {
    int surfaceWidth;
    int surfaceHeight;
    int panelX;
    int panelY;
    int panelWidth;
    int panelHeight;
    int hintBarTop;
    int hintBarHeight;
    int titleX;
    int titleY;
    int tabX;
    int tabY;
    int tabWidth;
    int tabHeight;
    int tabGap;
    int listX;
    int listY;
    int listWidth;
    int rowHeight;
    int rowGap;
    int visibleRows;
    int focusInset;
    int focusStroke;
};

constexpr PanelGeometry panelGeometry() {
    return {1280, 720, 64, 104, 1152, 552, 676, 44, 88, 120,
            88, 176, 360, 52, 12, 88, 248, 1104, 56, 8, 5, 4, 3};
}

inline constexpr int kNoTarget = -1;
inline constexpr int kTouchScrollThreshold = 8;

const std::vector<Item> &items(Tab tab);
const char *itemLabel(Item item);
std::string itemValue(Item item, bool popular, bool hideAi, bool englishOnly,
                      const std::string &themeName);
Cursor initialCursor();
Cursor moveCursor(Cursor cursor, Direction direction);
Item itemAt(Cursor cursor);
Token tokenFor(Surface surface, Role role);
theming::Rgb colorForToken(Theme theme, Token token);
theming::Rgb focusRingColor(Theme theme);
ApplyMode themeApplyMode();
const char *themeDialogCopy();
int hitTest(const std::vector<Rect> &targets, int x, int y);
TouchGesture classifyTouchMovement(int deltaX, int deltaY);

} // namespace designv22

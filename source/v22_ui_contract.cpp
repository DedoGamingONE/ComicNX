#include "v22_ui_contract.hpp"

#include <cstdint>

namespace designv22 {
namespace {

const std::vector<Item> kBrowseItems = {
    Item::All, Item::Search, Item::PopularToggle, Item::TagSearch, Item::Site
};
const std::vector<Item> kPreferencesItems = {
    Item::HideAiToggle, Item::EnglishToggle, Item::Theme, Item::LeftHandedToggle
};
const std::vector<Item> kLibraryItems = {
    Item::Downloads, Item::History, Item::SaveSearch, Item::SavedSearches
};

std::size_t tabIndex(Tab tab) {
    switch(tab) {
        case Tab::Preferences: return 1;
        case Tab::Library: return 2;
        case Tab::Browse:
        default: return 0;
    }
}

Tab tabAt(std::size_t index) {
    switch(index) {
        case 1: return Tab::Preferences;
        case 2: return Tab::Library;
        case 0:
        default: return Tab::Browse;
    }
}

constexpr Token kSurfaceTokens[6][11] = {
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

} // namespace

const std::vector<Item> &items(Tab tab) {
    switch(tab) {
        case Tab::Preferences: return kPreferencesItems;
        case Tab::Library: return kLibraryItems;
        case Tab::Browse:
        default: return kBrowseItems;
    }
}

const char *itemLabel(Item item) {
    switch(item) {
        case Item::All: return "All";
        case Item::Search: return "Search";
        case Item::PopularToggle: return "Popular";
        case Item::TagSearch: return "Tag search";
        case Item::Site: return "Site";
        case Item::HideAiToggle: return "Hide AI-generated";
        case Item::EnglishToggle: return "English-only";
        case Item::Theme: return "Theme";
        case Item::Downloads: return "Downloads";
        case Item::History: return "History";
        case Item::SaveSearch: return "Save current search";
        case Item::SavedSearches: return "Saved searches";
        case Item::LeftHandedToggle: return "Left-handed controls";
    }
    return "";
}

std::string itemValue(Item item, bool popular, bool hideAi, bool englishOnly,
                      const std::string &themeName) {
    switch(item) {
        case Item::PopularToggle: return popular ? "On" : "Off";
        case Item::HideAiToggle: return hideAi ? "On" : "Off";
        case Item::EnglishToggle: return englishOnly ? "On" : "Off";
        case Item::Theme: return themeName;
        default: return "";
    }
}

Cursor initialCursor() {
    return {Tab::Browse, 0};
}

Cursor moveCursor(Cursor cursor, Direction direction) {
    const std::size_t currentTab = tabIndex(cursor.tab);
    const auto &currentItems = items(tabAt(currentTab));
    if(cursor.row >= currentItems.size()) cursor.row = currentItems.size() - 1;

    std::size_t nextTab = currentTab;
    switch(direction) {
        case Direction::Up:
            if(cursor.row > 0) --cursor.row;
            break;
        case Direction::Down:
            if(cursor.row + 1 < currentItems.size()) ++cursor.row;
            break;
        case Direction::Left:
            if(nextTab > 0) --nextTab;
            break;
        case Direction::Right:
            if(nextTab + 1 < 3) ++nextTab;
            break;
    }

    cursor.tab = tabAt(nextTab);
    const auto &nextItems = items(cursor.tab);
    if(cursor.row >= nextItems.size()) cursor.row = nextItems.size() - 1;
    return cursor;
}

Item itemAt(Cursor cursor) {
    const auto &entries = items(cursor.tab);
    if(cursor.row >= entries.size()) return Item::All;
    return entries[cursor.row];
}

Token tokenFor(Surface surface, Role role) {
    const int surfaceIndex = static_cast<int>(surface);
    const int roleIndex = static_cast<int>(role);
    if(surfaceIndex < 0 || surfaceIndex >= 6 || roleIndex < 0 || roleIndex >= 11)
        return Token::NotApplicable;
    return kSurfaceTokens[surfaceIndex][roleIndex];
}

theming::Rgb colorForToken(Theme theme, Token token) {
    const auto &palette = theming::palette(static_cast<theming::Variant>(theme));
    switch(token) {
        case Token::SurfaceBg: return palette.surfaceBg;
        case Token::SurfacePanel: return palette.surfacePanel;
        case Token::SurfacePanelDim: return palette.surfacePanelDim;
        case Token::FillRow: return palette.fillRow;
        case Token::FillRowSelected: return palette.fillRowSelected;
        case Token::TextPrimary: return palette.textPrimary;
        case Token::TextSecondary: return palette.textSecondary;
        case Token::FocusRing: return palette.focusRing;
        case Token::Accent: return palette.accent;
        case Token::NotApplicable:
        default: return {0, 0, 0};
    }
}

theming::Rgb focusRingColor(Theme theme) {
    return colorForToken(theme, Token::FocusRing);
}

ApplyMode themeApplyMode() {
    return ApplyMode::Live;
}

const char *themeDialogCopy() {
    return "Theme changes apply immediately.";
}

int hitTest(const std::vector<Rect> &targets, int x, int y) {
    for(std::size_t i = targets.size(); i > 0; --i) {
        const auto &target = targets[i - 1];
        if(target.width <= 0 || target.height <= 0) continue;
        const auto right = static_cast<std::int64_t>(target.x) + target.width;
        const auto bottom = static_cast<std::int64_t>(target.y) + target.height;
        if(x >= target.x && static_cast<std::int64_t>(x) < right &&
           y >= target.y && static_cast<std::int64_t>(y) < bottom)
            return static_cast<int>(i - 1);
    }
    return kNoTarget;
}

TouchGesture classifyTouchMovement(int deltaX, int deltaY) {
    if(deltaX >= kTouchScrollThreshold || deltaX <= -kTouchScrollThreshold ||
       deltaY >= kTouchScrollThreshold || deltaY <= -kTouchScrollThreshold)
        return TouchGesture::Scroll;
    return TouchGesture::Tap;
}

} // namespace designv22

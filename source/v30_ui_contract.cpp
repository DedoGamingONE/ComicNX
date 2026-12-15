#include "v30_ui_contract.hpp"
#include <algorithm>

namespace designv30 {
Layout layoutFor(int width, int height, int safeInset) {
    const int railWidth = 88;
    const int headerHeight = 96;
    const int chipHeight = 56;
    const int dockHeight = 88 + std::max(0, safeInset);
    Layout out;
    out.rail = {0, 0, railWidth, height};
    out.header = {railWidth, 0, std::max(0, width - railWidth), headerHeight};
    out.chips = {railWidth, headerHeight, std::max(0, width - railWidth), chipHeight};
    out.dock = {std::max(railWidth, width - 360), height - dockHeight, std::min(360, std::max(0, width - railWidth)), dockHeight};
    out.viewport = {railWidth, headerHeight + chipHeight,
                    std::max(0, width - railWidth),
                    std::max(0, height - headerHeight - chipHeight - dockHeight)};
    out.columns = width - railWidth < 720 ? 1 : 2;
    out.dockReservation = dockHeight;
    return out;
}
DockAction primaryAction(const Layout &layout, Hand hand, int safeInset) {
    const int size = 72;
    const int x = hand == Hand::Right ? layout.dock.x + layout.dock.width - 24 - size
                                      : layout.dock.x + 24;
    return {{x, layout.dock.y + 8, size, std::max(56, layout.dock.height - 16 - std::max(0, safeInset))}};
}
bool contains(const Rect &r, int x, int y) {
    return x >= r.x && y >= r.y && x < r.x + r.width && y < r.y + r.height;
}
Gesture classifyGesture(Context context, int dx, int dy, bool startedOnCard, int threshold) {
    if(context == Context::Dialog || context == Context::Options || context == Context::Reader)
        return Gesture::Consume;
    if(std::abs(dx) < threshold && std::abs(dy) < threshold) return Gesture::Tap;
    if(context == Context::Chips && std::abs(dx) > std::abs(dy)) return Gesture::ChipScroll;
    if(std::abs(dy) >= std::abs(dx)) return Gesture::VerticalScroll;
    if(context == Context::Feed && !startedOnCard) return Gesture::HorizontalPage;
    return Gesture::Consume;
}
Destination nextDestination(Destination current) {
    switch(current) {
        case Destination::Browse: return Destination::Saved;
        case Destination::Saved: return Destination::Downloads;
        case Destination::Downloads: return Destination::History;
        default: return Destination::Browse;
    }
}
const char *destinationLabel(Destination destination) {
    switch(destination) {
        case Destination::Browse: return "Browse";
        case Destination::Saved: return "Saved";
        case Destination::Downloads: return "Downloads";
        default: return "History";
    }
}
void appendPage(FeedState &state, const std::vector<std::string> &ids) {
    for(const auto &id : ids)
        if(std::find(state.ids.begin(), state.ids.end(), id) == state.ids.end()) state.ids.push_back(id);
    state.retry = false;
}
void pageFailed(FeedState &state) { state.retry = true; }
const char *appIconSource() { return "feature_02.png"; }
const char *splashSource() { return "Studio Shigeki Promotional_Art_01.png"; }
bool approvedLogoSource(const std::string &path) {
    return path == appIconSource() || path == splashSource();
}
bool logoFallbackRequired(bool sourceAvailable) { return !sourceAvailable; }
int clampChipIndex(int index, int count) {
    if(count <= 0) return -1;
    return std::max(0, std::min(count - 1, index));
}
int chipFocusX(int index, int scrollOffset) {
    return 92 + clampChipIndex(index) * 190 - std::max(0, scrollOffset);
}
Rect chipBounds(int index, int scrollOffset) {
    if(index < 0) return {};
    return {96 + index * 190 - std::max(0, scrollOffset), 104, 172, 40};
}
void focusChipStrip(ChipFocusState &state, int count) {
    state.selected = clampChipIndex(state.selected, count);
    state.focused = state.selected >= 0;
}
void blurChipStrip(ChipFocusState &state) { state.focused = false; }
int moveChipFocus(ChipFocusState &state, int delta, int count) {
    if(!state.focused || count <= 0) return -1;
    state.selected = clampChipIndex(state.selected + delta, count);
    return state.selected;
}
ChipAction activateFocusedChip(const ChipFocusState &state, int count) {
    if(!state.focused || state.selected < 0 || state.selected >= count)
        return ChipAction::None;
    switch(state.selected) {
        case 0: return ChipAction::Browse;
        case 1: return ChipAction::Tags;
        case 2: return ChipAction::SavedSearches;
        default: return ChipAction::None;
    }
}
int chipHitTest(int x, int scrollOffset, int count) {
    if(count <= 0) return -1;
    for(int index = 0; index < count; ++index) {
        const Rect bounds = chipBounds(index, scrollOffset);
        if(x >= bounds.x && x < bounds.x + bounds.width) return index;
    }
    return -1;
}
} // namespace designv30

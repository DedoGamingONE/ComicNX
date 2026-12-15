#include "v30_ui_contract.hpp"
#include "browse_feed.hpp"
#include <cassert>
#include <iostream>
using namespace designv30;
int main() {
    const auto wide = layoutFor(1280, 720, 16);
    assert(wide.columns == 2 && wide.rail.width == 88);
    assert(wide.viewport.y + wide.viewport.height <= wide.dock.y);
    assert(wide.dockReservation == 104);
    assert(wide.dock.y + wide.dock.height == 720);
    assert(std::string(destinationLabel(Destination::Browse)) == "Browse");
    assert(std::string(destinationLabel(Destination::Saved)) == "Saved");
    assert(std::string(destinationLabel(Destination::Downloads)) == "Downloads");
    assert(std::string(destinationLabel(Destination::History)) == "History");
    assert(nextDestination(Destination::History) == Destination::Browse);
    assert(dockSlotAt(250, false) == 0);
    assert(dockSlotAt(1151, false) == 3);
    assert(dockSlotAt(1152, false) == -1);
    assert(dockSlotAt(338, true) == 3);
    assert(dockSlotAt(1239, true) == 0);
    assert(dockSlotAt(337, true) == -1);
    assert(dockSlotAt(250, true) == -1);
    const auto rightAction = primaryAction(wide, Hand::Right, 16).bounds;
    const auto leftAction = primaryAction(wide, Hand::Left, 16).bounds;
    for(auto action : {rightAction, leftAction}) {
        assert(action.width >= 64 && action.height >= 56);
        assert((action.x >= 24 && 1280 - (action.x + action.width) >= 24) ||
               action.x >= wide.dock.x);
        assert(contains(action, action.x + action.width / 2,
                        action.y + action.height / 2));
    }
    assert(rightAction.x > leftAction.x);
    assert(clampChipIndex(-1) == 0);
    assert(clampChipIndex(0) == 0);
    assert(clampChipIndex(2) == 2);
    assert(clampChipIndex(3) == 2);
    assert(clampChipIndex(0, 0) == -1);
    assert(chipFocusX(2, 0) == 472);
    assert(chipFocusX(2, 218) == 254);
    const Rect firstChip = chipBounds(0, 0);
    assert(firstChip.x == 96 && firstChip.y == 104);
    assert(firstChip.width == 172 && firstChip.height == 40);
    const Rect scrolledChip = chipBounds(2, 218);
    assert(scrolledChip.x == 258 && scrolledChip.width == 172);
    ChipFocusState chipFocus;
    assert(chipFocus.selected == 0 && !chipFocus.focused);
    assert(moveChipFocus(chipFocus, 1) == -1); // card focus remains separate
    focusChipStrip(chipFocus);
    assert(chipFocus.focused && chipFocus.selected == 0);
    assert(activateFocusedChip(chipFocus) == ChipAction::Browse);
    assert(moveChipFocus(chipFocus, -1) == 0); // first chip clamps
    assert(moveChipFocus(chipFocus, 1) == 1);
    assert(activateFocusedChip(chipFocus) == ChipAction::Tags);
    assert(moveChipFocus(chipFocus, 1) == 2);
    assert(activateFocusedChip(chipFocus) == ChipAction::SavedSearches);
    assert(moveChipFocus(chipFocus, 1) == 2); // last chip clamps
    assert(chipHitTest(95, 0) == -1);
    assert(chipHitTest(96, 0) == 0);
    assert(chipHitTest(267, 0) == 0);
    assert(chipHitTest(268, 0) == -1); // gap is not a control
    assert(chipHitTest(286, 0) == 1);
    assert(chipHitTest(476, 0) == 2);
    assert(chipHitTest(96, 190) == 1); // scrolled hit target
    assert(chipHitTest(648, 0) == -1);
    assert(chipHitTest(96, 0, 0) == -1);
    blurChipStrip(chipFocus);
    assert(!chipFocus.focused);
    assert(activateFocusedChip(chipFocus) == ChipAction::None);
    assert(moveChipFocus(chipFocus, 1) == -1);
    browsefeed::Interaction cardFocus;
    cardFocus.select(0, 3);
    assert(cardFocus.selected() == 0 && chipFocus.selected == 2);
    assert(layoutFor(700, 720, 0).columns == 1);
    assert(classifyGesture(Context::Feed, 1, 1, false) == Gesture::Tap);
    assert(classifyGesture(Context::Feed, 0, 40, true) == Gesture::VerticalScroll);
    assert(classifyGesture(Context::Feed, 40, 0, false) == Gesture::HorizontalPage);
    assert(classifyGesture(Context::Feed, 40, 0, true) == Gesture::Consume);
    assert(classifyGesture(Context::Chips, 40, 0, false) == Gesture::ChipScroll);
    for(auto context : {Context::Dialog, Context::Options, Context::Reader})
        assert(classifyGesture(context, 40, 0, false) == Gesture::Consume);
    FeedState feed{{"a", "b"}, "b", 123, false};
    appendPage(feed, {"b", "c"});
    assert((feed.ids == std::vector<std::string>{"a", "b", "c"}));
    assert(feed.selected == "b" && feed.offset == 123);
    pageFailed(feed); assert(feed.retry);
    appendPage(feed, {"d"}); assert(!feed.retry);
    assert(std::string(destinationLabel(nextDestination(Destination::Browse))) == "Saved");
    assert(std::string(appIconSource()) == "feature_02.png");
    assert(std::string(splashSource()) == "Studio Shigeki Promotional_Art_01.png");
    assert(approvedLogoSource(appIconSource()) && approvedLogoSource(splashSource()));
    assert(!approvedLogoSource("Zelda_AFK-nude_3840x2160.png"));
    assert(logoFallbackRequired(false) && !logoFallbackRequired(true));
    std::cout << "v3.0 UI policy contracts passed\n";
}

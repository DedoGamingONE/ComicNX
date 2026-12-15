#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace designv30 {
enum class Destination { Browse, Saved, Downloads, History };
enum class Hand { Right, Left };
enum class Context { Feed, Card, Chips, Dialog, Options, Reader };
enum class Gesture { Tap, VerticalScroll, HorizontalPage, ChipScroll, Consume };
struct Rect { int x = 0, y = 0, width = 0, height = 0; };

// Resolve a touch within the four destination cells, excluding the
// reserved primary-action cell. This is shared by MainLayout and host tests.
inline int dockSlotAt(int x, bool leftHanded) {
    const int start = leftHanded ? 338 : 250;
    const int end = leftHanded ? 1240 : 1152;
    if(x < start || x >= end) return -1;
    const int count = 4;
    const int slot = (x - start) * count / (end - start);
    return leftHanded ? count - 1 - slot : slot;
}
struct Layout {
    Rect rail, header, chips, viewport, dock;
    int columns = 1;
    int dockReservation = 0;
};
struct DockAction { Rect bounds; };
Layout layoutFor(int width, int height, int safeInset);
DockAction primaryAction(const Layout &layout, Hand hand, int safeInset);
bool contains(const Rect &rect, int x, int y);
Gesture classifyGesture(Context context, int dx, int dy, bool startedOnCard,
                        int threshold = 12);
Destination nextDestination(Destination current);
const char *destinationLabel(Destination destination);
struct FeedState { std::vector<std::string> ids; std::string selected; int offset = 0; bool retry = false; };
void appendPage(FeedState &state, const std::vector<std::string> &ids);
void pageFailed(FeedState &state);
const char *appIconSource();
const char *splashSource();
bool approvedLogoSource(const std::string &path);
bool logoFallbackRequired(bool sourceAvailable);
int clampChipIndex(int index, int count = 3);
int chipFocusX(int index, int scrollOffset);
Rect chipBounds(int index, int scrollOffset = 0);
enum class ChipAction { None, Browse, Tags, SavedSearches };
struct ChipFocusState { int selected = 0; bool focused = false; };
void focusChipStrip(ChipFocusState &state, int count = 3);
void blurChipStrip(ChipFocusState &state);
int moveChipFocus(ChipFocusState &state, int delta, int count = 3);
ChipAction activateFocusedChip(const ChipFocusState &state, int count = 3);
int chipHitTest(int x, int scrollOffset, int count = 3);
} // namespace designv30

// Host-side regression tests for Plutonium touch dispatch and list gestures.
#include <pu/ui/ui_TouchInput.hpp>

#include <cstdio>

static int failures = 0;

#define CHECK(expr, expected) do { \
    const auto got = (expr); \
    if(got != (expected)) { \
        std::printf("FAIL %s:%d: %s -> got %d, want %d\n", __FILE__, __LINE__, #expr, (int)got, (int)(expected)); \
        ++failures; \
    } else { \
        std::printf("ok   %s\n", #expr); \
    } \
} while(0)

int main() {
    using namespace pu::ui::touch;

    constexpr unsigned long long touchKey = 1ull << 29;
    constexpr unsigned long long activateKey = 1ull << 0;
    CHECK(CallbackMatches(touchKey, activateKey, touchKey, activateKey), true);
    CHECK(CallbackMatches(activateKey, activateKey, touchKey, activateKey), true);
    CHECK(CallbackMatches(touchKey, 1ull << 1, touchKey, activateKey), false);
    CHECK(IsTouchPressed(false, true), true);
    CHECK(IsTouchPressed(true, true), false);
    CHECK(IsTouchPressed(false, false), false);
    CHECK(ObserveHardwareTouch(false, 1), true);
    CHECK(ObserveHardwareTouch(true, 1), false);
    CHECK(ObserveHardwareTouch(true, 0), false);

    // The pressed coordinate chooses the row, regardless of current selection.
    CHECK(HitTestRow(700, 151, 640, 130, 590, 44, 5, 10, 30), 5);
    CHECK(HitTestRow(700, 195, 640, 130, 590, 44, 5, 10, 30), 6);
    CHECK(HitTestRow(639, 151, 640, 130, 590, 44, 5, 10, 30), -1);
    CHECK(HitTestRow(700, 570, 640, 130, 590, 44, 5, 10, 30), -1);
    CHECK(ScrollFirstItem(5, 1, 30, 10), 6);
    CHECK(ScrollFirstItem(19, 5, 30, 10), 20);
    CHECK(ScrollFirstItem(2, -5, 30, 10), 0);
    CHECK(KeepVisibleSelection(4, 6, 30, 10), 6);
    CHECK(KeepVisibleSelection(29, 6, 30, 10), 15);

    // Dialog option hit regions remain coordinate-driven, not focus-driven.
    CHECK(HitsRegion(895, 520, 880, 500, 100, 52), true);
    CHECK(HitsRegion(895, 520, 990, 500, 100, 52), false);

    VerticalDrag drag;
    drag.Begin(300);
    CHECK(drag.Move(250, 44), 1);
    CHECK(drag.IsDragging(), true);
    CHECK(drag.End(), false);

    VerticalDrag tap;
    tap.Begin(151);
    CHECK(tap.Move(147, 44), 0);
    CHECK(tap.IsDragging(), false);
    CHECK(tap.End(), true);

    if(failures == 0) {
        std::puts("touch input tests: ALL PASS");
        return 0;
    }
    std::printf("touch input tests: %d FAILURE(S)\n", failures);
    return 1;
}

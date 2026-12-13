// Host unit tests for the pure stale-frame guard module
// (source/image_slot.cpp). Card t_036c9bb4 (v2.1.0): the owner device test
// observed that opening a nhentai detail briefly shows the previously viewed
// image before the new one loads - a recycled texture slot not cleared
// before the new load lands. The module pins, at the application boundary,
// what every image-owning screen must do when a load starts, when it
// succeeds and when it fails, so the decision table is host-proven before
// device time. The module is pure std C++ by design (no libnx/swurl/
// Plutonium), so these tests run on a host toolchain against the exact code
// that ships on the Switch.
//
// Build & run (host toolchain, from the repo root):
//   g++ -std=c++17 -Wall -Wextra -I include tests/image_slot_test.cpp source/image_slot.cpp -o build/image_slot_test
//   ./build/image_slot_test
//
// Exit code 0 = all checks passed.
#include "image_slot.hpp"

#include <cstdio>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond, ...) do { \
    g_checks++; \
    if (!(cond)) { g_failures++; printf("FAIL (%s:%d): ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

static const imageslot::Screen kScreens[] = {
    imageslot::Screen::LISTING,
    imageslot::Screen::DETAIL,
    imageslot::Screen::READER
};
static const imageslot::Event kEvents[] = {
    imageslot::Event::LOAD_START_NEW,
    imageslot::Event::LOAD_START_NEXT,
    imageslot::Event::RESULT_OK,
    imageslot::Event::RESULT_FAIL
};
static const int kScreenCount = (int)(sizeof(kScreens) / sizeof(kScreens[0]));
static const int kEventCount = (int)(sizeof(kEvents) / sizeof(kEvents[0]));

int main() {
    // 1. The core guarantee (card t_036c9bb4): a load start for a NEW
    //    target BLANKs the slot, so a stale frame from a previously viewed
    //    target is never visible while the new image is in flight. This
    //    covers every image-owning screen: the listing grid (MainLayout /
    //    RichMenu icon slots), the detail cover (DetailLayout) and the
    //    reader page slot (ImageLayout - the slot that produced the owner's
    //    stale-frame report).
    for (int i = 0; i < kScreenCount; i++) {
        CHECK(imageslot::decide(kScreens[i], imageslot::Event::LOAD_START_NEW) == imageslot::SlotOp::BLANK,
              "screen %d: a new-target load start must BLANK the slot (stale frame guard)", (int)kScreens[i]);
    }

    // 2. The one KEEP exception: a sequential load inside the SAME target
    //    (a reader page turn) keeps the current page up while the next one
    //    resolves - the documented D1 reader behavior. Every other screen
    //    has no such load; those pairs fall to the safe BLANK default.
    CHECK(imageslot::decide(imageslot::Screen::READER, imageslot::Event::LOAD_START_NEXT) == imageslot::SlotOp::KEEP,
          "a reader page turn must KEEP the current page up (D1 behavior)");
    CHECK(imageslot::decide(imageslot::Screen::LISTING, imageslot::Event::LOAD_START_NEXT) == imageslot::SlotOp::BLANK,
          "listing LOAD_START_NEXT has no such load; it must fall to the safe BLANK default");
    CHECK(imageslot::decide(imageslot::Screen::DETAIL, imageslot::Event::LOAD_START_NEXT) == imageslot::SlotOp::BLANK,
          "detail LOAD_START_NEXT has no such load; it must fall to the safe BLANK default");

    // 3. Success path: the loaded image is applied ONLY on a successful
    //    load (card: "apply only on a successful load"). Every screen's
    //    completion entry already seq-matches and checks res.ok before
    //    installing; the decision pins that contract.
    for (int i = 0; i < kScreenCount; i++) {
        CHECK(imageslot::decide(kScreens[i], imageslot::Event::RESULT_OK) == imageslot::SlotOp::APPLY,
              "screen %d: a successful load must APPLY the image", (int)kScreens[i]);
    }

    // 4. Failure path: the slot STAYS blank (HOLD_BLANK); the screen's
    //    failure UI covers the empty slot instead of resurrecting a stale
    //    frame - the D1 null-icon guard (listing), the placeholder +
    //    degraded list data (detail), the RC-2 retry hint (reader). The
    //    guards themselves stay intact (card: "keep the D1 null-icon guard
    //    intact for failures"); only the slot state is pinned here.
    for (int i = 0; i < kScreenCount; i++) {
        CHECK(imageslot::decide(kScreens[i], imageslot::Event::RESULT_FAIL) == imageslot::SlotOp::HOLD_BLANK,
              "screen %d: a failed load must HOLD_BLANK (the failure UI covers the empty slot)", (int)kScreens[i]);
    }

    // 5. Totality + purity: decide() is a total function - every
    //    (screen, event) pair maps to a defined op (no fall-through, no UB)
    //    - and repeated calls return the same op (a pure decision, no
    //    hidden state the layouts could drift against).
    for (int i = 0; i < kScreenCount; i++) {
        for (int j = 0; j < kEventCount; j++) {
            imageslot::SlotOp op = imageslot::decide(kScreens[i], kEvents[j]);
            CHECK(op >= imageslot::SlotOp::BLANK && op <= imageslot::SlotOp::HOLD_BLANK,
                  "screen %d event %d: decide() must return a defined op (totality)",
                  (int)kScreens[i], (int)kEvents[j]);
            CHECK(imageslot::decide(kScreens[i], kEvents[j]) == op,
                  "screen %d event %d: decide() must be stable across calls (purity)",
                  (int)kScreens[i], (int)kEvents[j]);
        }
    }

    printf("image_slot_test: %d checks, %d failures\n", g_checks, g_failures);
    return (g_failures == 0) ? 0 : 1;
}
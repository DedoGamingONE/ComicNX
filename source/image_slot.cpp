#include "image_slot.hpp"

// Card t_036c9bb4 (v2.1.0): the pinned stale-frame decision table. See
// include/image_slot.hpp for the full contract; the short version:
//   - a load start for a NEW target BLANKs the slot (a stale frame is never
//     visible while the new image is in flight),
//   - a sequential load inside the SAME target (the reader page turn, the
//     one documented exception) KEEPs the current content up (D1 behavior),
//   - a successful load APPLYs the image, and ONLY a successful one,
//   - a failed load HOLD_BLANKs: the screen's failure UI (the D1 null-icon
//     guard, the detail placeholder, the reader retry hint) covers the empty
//     slot instead of a stale frame.
// Pairs without a documented exception fall to the safe BLANK default.
namespace imageslot {

    SlotOp decide(Screen screen, Event event) {
        switch (event) {
            case Event::LOAD_START_NEW:
                // Every screen's new-target load starts from a cleared slot:
                // the listing grid (RichMenu::ClearItems), the detail cover
                // (the romfs placeholder reset) and the reader page slot
                // (the null-handle blank). The stale-frame fix.
                return SlotOp::BLANK;
            case Event::LOAD_START_NEXT:
                // The one KEEP exception: a reader page turn keeps the
                // current page up while the next one resolves (the
                // documented D1 behavior). No other screen has a sequential
                // in-target load, so those pairs take the safe BLANK default.
                if (screen == Screen::READER)
                    return SlotOp::KEEP;
                return SlotOp::BLANK;
            case Event::RESULT_OK:
                // "Apply only on a successful load": every completion entry
                // seq-matches and checks the result before installing.
                return SlotOp::APPLY;
            case Event::RESULT_FAIL:
            default:
                // Stay blank on failure; the failure UI covers the empty
                // slot and the D1 null-icon guard stays intact. The default
                // arm keeps decide() total for any future event value.
                return SlotOp::HOLD_BLANK;
        }
    }
}
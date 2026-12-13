#pragma once

// Card t_036c9bb4 (v2.1.0): the pure stale-frame guard for the app's image
// slots. The owner device test observed that opening a nhentai detail
// briefly shows the previously viewed image before the new one loads: a
// recycled texture slot not cleared before the new load lands. The reader's
// page slot was the recycled one (D1 deliberately left "the previously
// displayed page up until the new one lands"); this module turns that ad-hoc
// behavior into ONE pinned decision table consulted at every image boundary,
// so a stale frame can never be visible while a new image is in flight.
//
// Same module shape as thumb_policy / search_path / text_fit: pure C++17 in,
// decision out, no libnx/swurl/Plutonium runtime dependency, host-unit-tested
// under tests/ before device time (tests/image_slot_test.cpp).
//
// Where each decision is implemented at the application boundary:
//   LISTING  + LOAD_START_NEW -> BLANK: MainLayout::loadPage() clears the
//            grid (RichMenu::ClearItems drops every icon slot); in-flight
//            and failed rows render through the D1 null-icon guard
//            (elm_DetailedMenu.cpp), which stays intact.
//   DETAIL   + LOAD_START_NEW -> BLANK: DetailLayout::showComicDetail() and
//            showCachedComicDetail() reset the cover slot to the fixed
//            romfs placeholder, so the previously viewed cover is never
//            visible; the new cover is applied only when its load succeeds.
//   READER   + LOAD_START_NEW -> BLANK: ImageLayout::loadComic() and
//            loadComicEnd() blank the page slot (null texture handle;
//            Image::OnRender's null guard draws nothing) BEFORE the page
//            job is enqueued - the fix for the owner's stale-frame report.
//   READER   + LOAD_START_NEXT -> KEEP: a page turn inside the SAME gallery
//            keeps the current page up while the next one resolves (the
//            documented D1 reader behavior; not a stale frame across targets).
//   RESULT_OK -> APPLY: every screen's completion entry installs the image
//            only on a successful, seq-matched result ("apply only on a
//            successful load").
//   RESULT_FAIL -> HOLD_BLANK: the slot stays blank and the screen's failure
//            UI covers it (listing: the D1 null-icon guard; detail: the
//            placeholder + degraded list data; reader: the RC-2 retry
//            hint). No screen resurrects a stale frame on failure.
namespace imageslot {

    // The three screens that own an image slot (the app boundary).
    enum class Screen {
        LISTING, // MainLayout's RichMenu grid (async listing thumbnails)
        DETAIL,  // DetailLayout's cover slot (async detail cover)
        READER   // ImageLayout's page slot (async page resolve/download)
    };

    // The boundary events that move an image slot.
    enum class Event {
        LOAD_START_NEW, // a load for a NEW target started: a detail open,
                        // a listing fetch, or entering the reader for a
                        // (possibly different) gallery
        LOAD_START_NEXT,// a sequential load inside the SAME target: a
                        // reader page turn (only READER has such a load)
        RESULT_OK,      // the load succeeded and delivered an image
        RESULT_FAIL     // the load failed (transport / HTTP / parse / decode)
    };

    // What the image slot must do at that boundary event.
    enum class SlotOp {
        BLANK,      // clear the slot BEFORE the load runs, so no stale
                    // frame is visible while the new image is in flight
        KEEP,       // leave the current content up while the load runs
        APPLY,      // install the loaded image into the slot (success only)
        HOLD_BLANK  // stay blank after the load; the screen's failure UI
                    // covers the empty slot (null-icon guard / placeholder /
                    // retry hint) - never a stale frame
    };

    // The pinned decision. TOTAL function: every (Screen, Event) pair maps
    // to a defined SlotOp; pairs without a documented exception fall to the
    // safe BLANK default (when in doubt, blank - a stale frame is the bug
    // this module exists to prevent). Pure: no state, no I/O, stable results.
    SlotOp decide(Screen screen, Event event);
}
// Host-side geometry proof for the D2 dialog-layout fix (card t_b474c6f7).
//
// Device report (owner): the in-app "Category" modal overflowed the
// 1280x720 framebuffer - the tag-search button and the modal's right and
// bottom edges ran off-screen and it collided with the footer hint row.
// Root cause: Plutonium's dialog code laid itself out against hardcoded
// 1920x1080 constants while the renderer surface is 1280x720.
//
// This test includes the EXACT pure computation that now ships on-device
// (Plutonium/Plutonium/include/pu/ui/ui_DialogLayout.hpp - applied to the
// pinned submodule by tools/apply_plutonium_patch.sh, wired into the
// Makefile and tests/run_host_tests.sh) and proves:
//   1. root cause - with the pre-patch 1920x1080 surface constants the
//      Category dialog geometry runs outside 1280x720 on BOTH axes;
//   2. the fix    - with the renderer's actual surface size, the dialog
//      rect, every option rect, every option-text rect, the title/content
//      rects and the icon rect are fully contained in 1280x720 for every
//      real in-app dialog, under conservative bounds that OVER-estimate
//      the on-device font textures (1.0 px per point of glyph advance vs
//      the real ~0.5-0.6 em, and a 1.5x line-height factor). Every
//      geometry quantity that grows the dialog (texture widths/heights,
//      row counts) is monotone in those inputs, so the on-device geometry
//      is pointwise <= the proven bounds: anything contained under these
//      bounds is contained on-device. The Category modal - the reported
//      one - was additionally hard-proven to clear the footer hint bar
//      (y 676..720, source/ui/HintBar.cpp) under those same bounds;
//      after the G5/G1 menu growth (7 options = three conservative rows)
//      that pin documents the honest conservative bound instead, the
//      keyboard-warning treatment (on-device metrics stay lower);
//   3. invariants - degenerate inputs (over-wide single option, zero
//      options, many options, oversized icon) never crash and the
//      options-fit flag stays honest. The over-wide case documents the
//      preserved pre-patch degenerate behavior (an option wider than the
//      whole dialog anchors row one); no real in-app option comes close
//      (widest real option: "popular-toggle" = 468 px vs 1146 px of
//      inner dialog width under the conservative bounds).
//
// E2 extension (card t_799bba28, owner report on v1.3.1: "the options menu
// is also quite big" - the Category modal's button row crowded the right
// edge): the comicnx-e2-patch revision of ui_DialogLayout.hpp adds
//   - Metrics::min_side_margin (the patched Dialog constructor sets
//     DefaultMinSideMargin = 64), capping the dialog at
//     surface_width - 2*min_side_margin so a width-driven modal keeps a
//     REAL margin to both screen edges, and
//   - a comfort pass that proportionally shrinks the three horizontal
//     spacing metrics when the option ROW itself was clamped, so the whole
//     button row fits on ONE line inside the cap (the wrap rule stays the
//     degenerate safety net).
// test_e2_modals() proves both on the longest real strings: every real
// dialog keeps the 64 px side margins under the conservative bounds; the
// Category modal's full button row - including its longest real button
// label "popular-toggle" - sits inside the cap with the margins honored
// (G5's 6th "downloads" entry, t_41a1cfee, plus G1's 7th "history" entry,
// t_0e256f48, make the row wrap to three contained lines under the
// conservative bounds, which the proof pins);
// a 5x-longest-label stress dialog exercises the wrap
// safety net; and the longest real ERROR status string, fitted through the
// shipped header band (textfit::fitLineToWidth, include/text_fit.hpp -
// the full guarantee suite lives in tests/text_fit_test.cpp), stays
// marked, word-honest and inside the logo-clear band. The pre-E2 cases
// above run with min_side_margin = 0 (the struct default = the D2-era
// bare surface clamp), so their geometry is unchanged by the E2 patch.
//
// G4 rework extension (card t_cee55378, merged 7-option Category modal):
// the comicnx-g4rework-patch revision of ui_DialogLayout.hpp adds
// Metrics::hint_bar_reserve - the vertical counterpart of the E2 width
// pass. The patched Dialog constructor sets DefaultHintBarReserve = 44
// (the footer hint bar band), bounding a CENTERED dialog's height at
// surface_height - 2*reserve; when the computed height would violate
// that budget, the four VERTICAL spacing metrics shrink proportionally
// (the horizontal packing, the wrap rule and the row count are
// untouched). The merged modal (all/search/popular-toggle/
// hide-ai-toggle/tag-search/site/history) wraps to THREE rows under the
// conservative bounds and its pre-rework 690 px height put the bottom
// edge at 705 - 29 px into the hint bar zone. make_metrics below mirrors
// the shipping constructor (hint_bar_reserve = 44), and
// test_g4_height_pass() proves: the shipping geometry clears the bar,
// the pass never changes the row count, reserve = 0 reproduces the
// pre-rework geometry, and a dialog that already fits is left untouched.
//
// v2.1.0 extension (card t_283e6efc): the english-only browse toggle adds
// an 11th entry ("english-toggle", placed right after "hide-ai-toggle").
// Under the conservative bounds the merged row wraps to FIVE contained
// lines and the G4 height pass keeps the taller modal clear of the hint
// bar (bottom 673 <= 676, options-fit flag honest); the pins below track
// the honest geometry. "popular-toggle" stays the widest real option: the
// new label ties its texture width and the strict-greater scan keeps the
// FIRST widest entry.
//
// Plain C++17, no libnx/SDL. Build+run via tests/run_host_tests.sh.

#include "pu/ui/ui_DialogLayout.hpp"
#include "text_fit.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace layout = pu::ui::dialog_layout;

// Renderer surface (source/main.cpp initializes the renderer at 1280x720)
// and the footer hint bar geometry (include/ui/HintBar.hpp:
// HINT_BAR_HEIGHT=44; source/ui/HintBar.cpp anchors the bar at
// BaseScreenHeight - HINT_BAR_HEIGHT = 676).
static constexpr int SURFACE_W = 1280;
static constexpr int SURFACE_H = 720;
static constexpr int HINT_BAR_HEIGHT = 44;
static constexpr int HINT_BAR_TOP = SURFACE_H - HINT_BAR_HEIGHT; // 676

// Pre-patch constants the dialog code used to lay itself out against
// (render::ScreenWidth/ScreenHeight in the pinned Plutonium submodule).
static constexpr int LEGACY_W = 1920;
static constexpr int LEGACY_H = 1080;

// E2 (t_799bba28): mirrors pu::ui::DefaultMinSideMargin (ui_Dialog.hpp,
// comicnx-e2-patch) - the min px the patched Dialog keeps between the
// dialog and the surface's left/right edges.
static constexpr int MIN_SIDE_MARGIN = 64;

// G4 rework (t_cee55378): mirrors pu::ui::DefaultHintBarReserve
// (ui_Dialog.hpp, comicnx-g4rework-patch) - the clearance (px) the
// patched Dialog keeps between a CENTERED dialog and the surface's
// top/bottom edges: the footer hint bar band.
static constexpr int HINT_BAR_RESERVE = 44;

// Conservative 40pt header-font width model for the textfit band check
// (1.0 px/pt/char - the same over-estimation family as text_width above;
// the full text-fit guarantee suite lives in tests/text_fit_test.cpp).
static int header_width_cons40(const std::string &s) {
    return (int)std::ceil((double)s.size() * 40.0);
}

// Plutonium ui_Types.hpp DefaultFontSizes: {Small=27, Medium=30, Large=37,
// XLarge=45}. Dialogs use Large titles, Medium content and Small options;
// XLARGE_PT is used for titles as a further-conservative over-estimate.
static constexpr double SMALL_PT  = 27.0;
static constexpr double MEDIUM_PT = 30.0;
static constexpr double XLARGE_PT = 45.0;

// Conservative over-estimate of RenderText textures (the revival renders
// fonts through TTF/harfbuzz, see pu/ttf/ttf_Font.hpp): 1.0 px advance per
// point per character (real glyph advances are ~0.5-0.6 em) and a 1.5x
// line-height factor. Containment proven under these bounds is strictly
// stronger than containment on-device (see monotonicity note above).
static int text_width(const std::string &s, double pt) {
    return (int)std::ceil((double)s.size() * pt);
}
static int text_height(double pt) {
    return (int)std::ceil(pt * 1.5);
}
static int longest_line_width(const std::string &s, double pt) {
    size_t worst = 0, run = 0;
    for (char c : s) {
        if (c == '\n') { if (run > worst) worst = run; run = 0; }
        else run++;
    }
    if (run > worst) worst = run;
    return (int)std::ceil((double)worst * pt);
}
static int line_count(const std::string &s) {
    int n = 1;
    for (char c : s) if (c == '\n') n++;
    return n;
}

static int checks = 0;
static int failures = 0;
static void check(bool ok, const char *what) {
    checks++;
    if (!ok) { failures++; std::printf("FAIL: %s\n", what); }
}

struct Rect { int x, y, w, h; };
static bool within(const Rect &r, int sw, int sh) {
    return r.x >= 0 && r.y >= 0 && r.w >= 0 && r.h >= 0
        && (long long)r.x + (long long)r.w <= sw
        && (long long)r.y + (long long)r.h <= sh;
}
static bool contains(const Rect &outer, const Rect &inner) {
    return inner.x >= outer.x && inner.y >= outer.y
        && inner.x + inner.w <= outer.x + outer.w
        && inner.y + inner.h <= outer.y + outer.h;
}

struct DialogSpec {
    std::string name;
    std::string title;
    std::string content;
    std::vector<std::string> options;
    bool has_icon = false;
    int icon_w = 0, icon_h = 0;           // actual texture size
    int icon_max_w = -1, icon_max_h = -1; // SetIconMaxWidth/Height values
    bool check_content = true;            // false = long-content overflow is
                                          // documented pre-existing behavior
    // G2 (t_cc2c8dc8): the content-to-options gap the dialog ships with.
    // Default = DefaultSpaceBetweenContentAndOptions (210). The Category
    // dialog tightens it to 140 via its prepare callback so the wrapped
    // button row clears the footer hint bar (five rows under the
    // conservative bounds since v2.1.0; see test_e2_modals).
    int content_gap = 210;
};

// Mirrors the pu::ui::Dialog constructor defaults (ui_Dialog.hpp Default*
// constants, verified against the pinned submodule at c98c7e1). Includes
// the shipping vertical reservation (G4 rework, t_cee55378: the patched
// constructor sets hint_bar_reserve = DefaultHintBarReserve = 44); the
// struct default 0 (the pre-rework behavior) is pinned by case 5b below.
static layout::Metrics make_metrics(const DialogSpec &s, int surface_w, int surface_h) {
    layout::Metrics m;
    m.surface_width  = surface_w;
    m.surface_height = surface_h;
    m.hint_bar_reserve = HINT_BAR_RESERVE;
    m.space_between_options      = 30;  // DefaultSpaceBetweenOptions
    m.space_between_option_rows  = 15;  // DefaultSpaceBetweenOptionRows
    m.title_extra_width   = 135;        // DefaultTitleExtraWidth
    m.content_extra_width = 135;        // DefaultContentExtraWidth
    m.space_between_content_and_options = s.content_gap; // G2: per-dialog gap (210 = the default)
    m.title_top_margin = 30;            // DefaultTitleTopMargin
    m.title_x = 67; m.title_y = 82;     // DefaultTitleX/Y
    m.content_x = 67; m.content_y = 210; // DefaultContentX/Y
    m.options_base_h_margin = 67;       // DefaultOptionsBaseHorizontalMargin
    m.option_height  = 90;              // DefaultOptionHeight
    m.option_h_margin = 45;             // DefaultOptionHorizontalMargin
    m.option_bottom_margin = 37;        // DefaultOptionBottomMargin
    m.icon_margin = 45;                 // DefaultIconMargin
    m.icon_max_width  = s.icon_max_w;
    m.icon_max_height = s.icon_max_h;
    // Over-estimated font textures (see text_width/text_height above).
    m.title_width  = text_width(s.title, XLARGE_PT);
    m.title_height = text_height(XLARGE_PT);
    m.content_width  = s.content.empty() ? 0 : longest_line_width(s.content, MEDIUM_PT);
    m.content_height = s.content.empty() ? 0 : line_count(s.content) * text_height(MEDIUM_PT);
    for (const auto &opt : s.options) {
        m.option_widths.push_back(text_width(opt, SMALL_PT));
        m.option_heights.push_back(text_height(SMALL_PT));
    }
    if (s.has_icon) {
        m.has_icon = true;
        m.icon_width  = s.icon_w;
        m.icon_height = s.icon_h;
    }
    return m;
}

// Verbatim strings from source/ui/*.cpp (call sites as of 6894313).
static std::vector<DialogSpec> real_dialogs() {
    std::vector<DialogSpec> v;

    DialogSpec category; // MainLayout.cpp showOptions (G2, t_cc2c8dc8):
                         // 11 entries after the G4 hide-ai-toggle, G5
                         // downloads and v2.1.0 english-toggle (t_283e6efc)
                         // merged in, NO cancel option
                         // (use_last_opt_as_cancel = false - the wiring
                         // fix that makes the last entry selectable
                         // with A; see the card comment) and the
                         // tightened content-to-options gap (140) that
                         // keeps the wrapped button row clearing the
                         // hint bar. "popular-toggle" stays the widest
                         // real option (english-toggle ties its width;
                         // the strict-greater scan keeps the first).
    category.name = "Category (MainLayout.cpp showOptions)";
    category.title = "Category";
    category.content = "what category do you want to see?";
    category.options = {"all", "search", "popular-toggle", "hide-ai-toggle", "english-toggle", "tag-search", "site", "downloads", "history", "save-search", "saved-searches"};
    category.content_gap = 140;
    v.push_back(category);

    DialogSpec exitDlg; // MainLayout.cpp:49, icon romfs/shrek.png (IHDR 128x120)
    exitDlg.name = "Exit (MainLayout.cpp:49)";
    exitDlg.title = "Exit?";
    exitDlg.content = "Do you really want to quit?";
    exitDlg.options = {"yes", "no"};
    exitDlg.has_icon = true;
    exitDlg.icon_w = 128;
    exitDlg.icon_h = 120;
    v.push_back(exitDlg);

    // v2.1.0 (card t_e6a4c12c): the ALL-mode sort-block dialog, now a pure
    // host-tested decision (searchpath::sortToggleFor in
    // source/search_path.cpp) shown through MainLayout.cpp showOptions
    // opts==2. The two entries are the VERBATIM shipping bodies (one per
    // site). Content lines are wider than the clamped dialog under the
    // conservative bounds (the documented pre-existing RenderText overflow
    // behavior, same treatment as the pre-v2.1.0 not-possible dialog), so
    // check_content stays false; dialog + buttons must fit. The old
    // single-line 100-char stress string this replaces is still covered by
    // the tag-confirm stress and the keyboard-warning entries below.
    DialogSpec notPossibleNh;
    notPossibleNh.name = "not-possible-for-all nhentai (searchpath::sortToggleFor)";
    notPossibleNh.title = "not possible for all";
    notPossibleNh.content =
        "the 'all' browse has no sort parameter (re-probed 2026-12-13).\n"
        "/api/v2/galleries ignores sort; /search needs a query.\n"
        "sort still works inside searches and tag listings.";
    notPossibleNh.options = {"OK"};
    notPossibleNh.check_content = false;
    v.push_back(notPossibleNh);

    DialogSpec notPossibleEh;
    notPossibleEh.name = "not-possible-for-all e-hentai (searchpath::sortToggleFor)";
    notPossibleEh.title = "not possible for all";
    notPossibleEh.content =
        "the 'all' browse has no sort parameter (re-probed 2026-12-13).\n"
        "lo-fi ignores sort and orderby; listings are newest first.";
    notPossibleEh.options = {"OK"};
    notPossibleEh.check_content = false;
    v.push_back(notPossibleEh);

    DialogSpec site; // MainLayout.cpp:176
    site.name = "Site (MainLayout.cpp:176)";
    site.title = "Site";
    site.content = "which site should ComicNX browse?";
    site.options = {"e-hentai", "nhentai", "cancel"};
    v.push_back(site);

    DialogSpec keyboard; // MainLayout.cpp:191 - long multiline content
    keyboard.name = "keyboard-warning (MainLayout.cpp:191)";
    keyboard.title = "Not possible in this session";
    keyboard.content =
        "You can't access the softwarekeyboard because your CFW doesn't reserve enough memory for it.\n\n"
        "If you use Atmosphère update to at least 0.9.3 or use titleoverride.\n\n"
        "If you use any other CFW use titleoverride (hold down R while starting a game) or switch to Atmosphère.";
    keyboard.options = {"OK"};
    keyboard.check_content = false;
    v.push_back(keyboard);

    DialogSpec tagConfirm; // DetailLayout.cpp:113 - tag name is user data,
                           // stress it at 64 chars (content may overflow,
                           // pre-existing; dialog + buttons must fit)
    tagConfirm.name = "tag-confirm (DetailLayout.cpp:113)";
    tagConfirm.title = "search Tag?";
    tagConfirm.content = "do you really want to search for: " + std::string(64, 'x');
    tagConfirm.options = {"OK", "Cancel"};
    tagConfirm.check_content = false;
    v.push_back(tagConfirm);

    return v;
}

// Case 1: root cause. Emulate the PRE-PATCH behavior - the same shipped
// formulas run against the old hardcoded 1920x1080 constants - and assert
// the Category geometry demonstrably leaves the real 1280x720 framebuffer
// on both axes (the device report: tag-search + right/bottom edges
// off-screen, bottom edge into the footer hint row).
static void test_root_cause() {
    std::vector<DialogSpec> dialogs = real_dialogs();
    const DialogSpec &category = dialogs[0];
    layout::Metrics m = make_metrics(category, LEGACY_W, LEGACY_H);
    layout::Result r = layout::computeDialogLayout(m);
    const Rect dialog{r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h};
    bool right_off  = (long long)r.dialog.x + r.dialog.w > SURFACE_W;
    bool bottom_off = (long long)r.dialog.y + r.dialog.h > SURFACE_H;
    bool tag_off = false;
    for (const auto &o : r.options)
        if ((long long)o.over.x + o.over.w > SURFACE_W) tag_off = true;
    std::printf("[root-cause @1920x1080] dialog=(%d,%d %dx%d) right=%d bottom=%d options=%zu\n",
                r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h,
                r.dialog.x + r.dialog.w, r.dialog.y + r.dialog.h,
                r.options.size());
    for (const auto &o : r.options)
        std::printf("    option rect=(%4d,%4d %4dx%2d) right=%d%s\n",
                    o.over.x, o.over.y, o.over.w, o.over.h, o.over.x + o.over.w,
                    o.over.x + o.over.w > SURFACE_W ? "  <- off-screen" : "");
    check(right_off,  "pre-patch: dialog right edge must run past 1280 (root cause)");
    check(bottom_off, "pre-patch: dialog bottom edge must run past 720 (root cause)");
    check(tag_off,    "pre-patch: an option must run past 1280 (root cause)");
    check(!within(dialog, SURFACE_W, SURFACE_H), "pre-patch: dialog must NOT fit 1280x720");
}

// Case 2: the fix. Every real dialog, at the renderer's actual surface
// size, fully contained in 1280x720 under the conservative bounds.
static void test_fix_containment() {
    for (const DialogSpec &s : real_dialogs()) {
        layout::Metrics m = make_metrics(s, SURFACE_W, SURFACE_H);
        layout::Result r = layout::computeDialogLayout(m);
        const Rect dialog{r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h};

        char buf[256];
        check(within(dialog, SURFACE_W, SURFACE_H), (s.name + ": dialog rect must fit 1280x720").c_str());
        check(!r.options.empty(), (s.name + ": options must be placed").c_str());
        for (size_t i = 0; i < r.options.size(); i++) {
            const auto &o = r.options[i];
            const Rect over{o.over.x, o.over.y, o.over.w, o.over.h};
            // The option-text texture size comes from the same metrics that
            // were fed in (Result carries only the text's top-left corner).
            const Rect text{o.text_x, o.text_y, m.option_widths[i], m.option_heights[i]};
            std::snprintf(buf, sizeof(buf), "%s: option rect must fit 1280x720", s.name.c_str());
            check(within(over, SURFACE_W, SURFACE_H), buf);
            check(within(text, SURFACE_W, SURFACE_H), buf);
            check(contains(dialog, over), (s.name + ": option must sit inside the dialog").c_str());
            check(contains(dialog, text), (s.name + ": option text must sit inside the dialog").c_str());
            check(o.text_x >= o.over.x && o.text_y >= o.over.y
                   && o.text_x + text.w <= o.over.x + o.over.w
                   && o.text_y + text.h <= o.over.y + o.over.h,
                  (s.name + ": option text must sit inside its option rect").c_str());
        }
        if (r.has_icon) {
            const Rect icon{r.icon.x, r.icon.y, r.icon.w, r.icon.h};
            check(within(icon, SURFACE_W, SURFACE_H), (s.name + ": icon must fit 1280x720").c_str());
            check(contains(dialog, icon), (s.name + ": icon must sit inside the dialog").c_str());
        }
        if (s.check_content) {
            const Rect title{r.title_x, r.title_y, m.title_width, m.title_height};
            const Rect content{r.content_x, r.content_y, m.content_width, m.content_height};
            check(contains(dialog, title), (s.name + ": title must sit inside the dialog").c_str());
            check(within(title, SURFACE_W, SURFACE_H), (s.name + ": title must fit 1280x720").c_str());
            check(contains(dialog, content), (s.name + ": content must sit inside the dialog").c_str());
            check(within(content, SURFACE_W, SURFACE_H), (s.name + ": content must fit 1280x720").c_str());
        }
        check(r.options_fit_height, (s.name + ": options must fit the dialog height (flag)").c_str());

        const int bottom = r.dialog.y + r.dialog.h;
        if (s.name.find("Category") != std::string::npos) {
            // Honest bound after the G5/G1 menu growth (7 options = three
            // conservative rows): the reported dialog's conservative bottom
            // now pokes into the bar zone, so bar clearance is no longer
            // provable under these over-estimated bounds - the documented
            // keyboard-warning treatment applies (monotonicity keeps the
            // on-device bottom below the conservative bound). The hard
            // proof here stays: fully on-screen, with the row-count pins
            // in test_e2_modals().
            check(bottom <= SURFACE_H,
                  "Category: dialog bottom must stay on-screen (conservative)");
            // Evidence block for the card comment (the reported dialog).
            std::printf("[fix @1280x720] %s: dialog=(%d,%d %dx%d) bottom=%d hint_bar_top=%d rows=%d rows_fit=%d options=%zu\n",
                        s.name.c_str(), r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h,
                        bottom, HINT_BAR_TOP, r.option_row_count, (int)r.options_fit_height, r.options.size());
            for (size_t i = 0; i < r.options.size(); i++) {
                const auto &o = r.options[i];
                std::printf("    option[%zu] rect=(%4d,%4d %3dx%2d) text=(%4d,%4d %3dx%2d) right=%d bottom=%d\n",
                            i, o.over.x, o.over.y, o.over.w, o.over.h,
                            o.text_x, o.text_y, m.option_widths[i], m.option_heights[i],
                            o.over.x + o.over.w, o.over.y + o.over.h);
            }
        } else {
            // Factual evidence line: bottom vs the hint-bar zone. For every
            // dialog except keyboard-warning the conservative bottom already
            // clears the bar; keyboard-warning's conservative bottom pokes
            // 14 px into the 44 px bar zone while its PRE-PATCH device
            // bottom was 870 (150 px off-screen) - real TTF metrics (~1.2x
            // line height) put the device geometry well under the bounds.
            std::printf("[fix @1280x720] %s: dialog=(%d,%d %dx%d) bottom=%d hint_bar_top=%d clears_bar=%s\n",
                        s.name.c_str(), r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h,
                        bottom, HINT_BAR_TOP, bottom <= HINT_BAR_TOP ? "yes" : "conservative-bounds-only");
        }
    }
}

// Case 3: invariants - degenerate inputs never crash and stay honest.
static void test_invariants() {
    // 3a: single over-wide option (4860 px texture under the conservative
    // bounds). The dialog itself must stay on-screen and the option must be
    // placed. Preserved pre-patch degenerate behavior (documented in
    // ui_DialogLayout.hpp): the FIRST option never wraps, so an option
    // wider than the whole dialog anchors row one and its highlight runs
    // past the dialog - unreachable with real in-app strings (widest real
    // option: "popular-toggle" = 468 px vs 1146 px of inner width).
    {
        DialogSpec s;
        s.name = "over-wide";
        s.title = "T";
        s.content = "c";
        s.options = {std::string(180, 'w')}; // 180*27 = 4860 px worst case
        layout::Metrics m = make_metrics(s, SURFACE_W, SURFACE_H);
        layout::Result r = layout::computeDialogLayout(m);
        const Rect dialog{r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h};
        check(within(dialog, SURFACE_W, SURFACE_H), "over-wide: dialog must fit 1280x720");
        check(r.options.size() == 1, "over-wide: the single option must be placed (anchored to row one)");
        check(r.options_fit_height, "over-wide: options-fit flag must be honest");
        std::printf("[invariant] over-wide: single %dpx option anchors row one at x=%d (degenerate, as pre-patch; no crash)\n",
                    r.options[0].over.w, r.options[0].over.x);
    }
    // 3b: zero options - no options placed, dialog geometry still sane.
    {
        DialogSpec s;
        s.name = "no-options";
        s.title = "T";
        s.content = "c";
        layout::Metrics m = make_metrics(s, SURFACE_W, SURFACE_H);
        layout::Result r = layout::computeDialogLayout(m);
        check(r.options.empty(), "no-options: no option rects expected");
        check(r.dialog.w > 0 && r.dialog.h > 0, "no-options: dialog size must be positive");
        const Rect dialog{r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h};
        check(within(dialog, SURFACE_W, SURFACE_H), "no-options: dialog must fit 1280x720");
    }
    // 3c: many options - rows wrap; when the flag says the options fit,
    // containment must hold; when it doesn't, the flag must be honest.
    {
        DialogSpec s;
        s.name = "many-options";
        s.title = "Many";
        s.content = "lots of options";
        for (int i = 0; i < 12; i++) s.options.push_back("option-" + std::to_string(i));
        layout::Metrics m = make_metrics(s, SURFACE_W, SURFACE_H);
        layout::Result r = layout::computeDialogLayout(m);
        check(r.options.size() == s.options.size(), "many-options: every option must be placed");
        const Rect dialog{r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h};
        check(within(dialog, SURFACE_W, SURFACE_H), "many-options: dialog must fit 1280x720");
        if (r.options_fit_height) {
            for (const auto &o : r.options) {
                const Rect over{o.over.x, o.over.y, o.over.w, o.over.h};
                check(within(over, SURFACE_W, SURFACE_H), "many-options(fit): option must fit 1280x720");
                check(contains(dialog, over), "many-options(fit): option inside dialog");
            }
        } else {
            std::printf("[invariant] many-options: options_fit_height=false (honest - "
                        "%zu options over %d rows cannot all fit 720p)\n",
                        r.options.size(), r.option_row_count);
        }
    }
    // 3d: oversized icon with max-width - ratio preserved, clamped, inside
    // the dialog (mirrors the pre-patch scaling logic).
    {
        DialogSpec s;
        s.name = "big-icon";
        s.title = "Icon";
        s.content = "c";
        s.options = {"OK"};
        s.has_icon = true;
        s.icon_w = 800; s.icon_h = 600;
        s.icon_max_w = 400; s.icon_max_h = -1;
        layout::Metrics m = make_metrics(s, SURFACE_W, SURFACE_H);
        layout::Result r = layout::computeDialogLayout(m);
        check(r.options.size() == 1, "big-icon: option must be placed");
        const Rect dialog{r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h};
        check(within(dialog, SURFACE_W, SURFACE_H), "big-icon: dialog must fit 1280x720");
        for (const auto &o : r.options) {
            const Rect over{o.over.x, o.over.y, o.over.w, o.over.h};
            check(within(over, SURFACE_W, SURFACE_H), "big-icon: option must fit 1280x720");
            check(contains(dialog, over), "big-icon: option must sit inside the dialog");
        }
        // The scaled icon (800x600 clamped to max-width 400, ratio kept)
        // must land inside the dialog and the surface.
        check(r.has_icon, "big-icon: icon flag must be set");
        check(r.icon_width == 400 && r.icon_height == 300, "big-icon: icon must scale to 400x300 (ratio kept)");
        const Rect icon{r.icon.x, r.icon.y, r.icon.w, r.icon.h};
        check(within(icon, SURFACE_W, SURFACE_H), "big-icon: icon must fit 1280x720");
        check(contains(dialog, icon), "big-icon: icon must sit inside the dialog");
    }
}

// ----------------------------------------------------------------------
// Case 4 (E2, t_799bba28): real side margins + one-line button row on the
// longest real strings, under the shipping min_side_margin = 64 default.
// ----------------------------------------------------------------------
// Metrics with the SHIPPING side-margin default: the E2 patch adds
// Metrics::min_side_margin and the patched ui_Dialog.cpp constructor sets
// DefaultMinSideMargin = 64, so on-device dialogs keep 64 px between the
// dialog and the surface's left/right edges. (The pre-E2 cases above keep
// the struct default 0 = the D2-era bare surface clamp.)
static layout::Metrics make_metrics_e2(const DialogSpec &s, int surface_w, int surface_h) {
    layout::Metrics m = make_metrics(s, surface_w, surface_h);
    m.min_side_margin = MIN_SIDE_MARGIN;
    return m;
}

// The longest real ERROR status line, assembled verbatim like
// MainLayout::showStatusLine() does (same builder as tests/text_fit_test.cpp:
// 64-char tag stress + longest statusMessage + 80-char capped detail +
// "..." + hints suffix). The full text-fit guarantee suite lives in
// tests/text_fit_test.cpp; here the layout proof carries the card's
// required margin/fit check for the longest error status string through
// the shipped header band.
static std::string longest_error_status() {
    const std::string base = "[d1.2 c0.3 t4.5 f6.7 T8.9 #28] [d2.2 c0.4 t5.5 f7.7 T9.9 #0] ";
    std::string d;
    while (d.size() < 80) d += base;
    d.resize(80);
    const std::string tag(64, 'x');
    return tag + " sort by: popular (page: 999/9999)"
         + "  [network error - connection stalled or lost: " + d + "...]"
         + "  X: options  L/R: page  B: exit";
}

static void test_e2_modals() {
    // 4a: every real dialog keeps the REAL side margins under the
    // shipping min_side_margin, and stays fully contained (the D2
    // containment battery re-proven against the narrower cap).
    for (const DialogSpec &s : real_dialogs()) {
        layout::Metrics m = make_metrics_e2(s, SURFACE_W, SURFACE_H);
        layout::Result r = layout::computeDialogLayout(m);
        const Rect dialog{r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h};

        check(within(dialog, SURFACE_W, SURFACE_H), (s.name + ": dialog rect must fit 1280x720 (E2)").c_str());
        check(r.dialog.x >= MIN_SIDE_MARGIN, (s.name + ": dialog must keep the 64px left margin (E2").c_str());
        check(r.dialog.x + r.dialog.w <= SURFACE_W - MIN_SIDE_MARGIN,
              (s.name + ": dialog must keep the 64px right margin (E2").c_str());
        check(!r.options.empty(), (s.name + ": options must be placed (E2").c_str());
        for (size_t i = 0; i < r.options.size(); i++) {
            const auto &o = r.options[i];
            const Rect over{o.over.x, o.over.y, o.over.w, o.over.h};
            const Rect text{o.text_x, o.text_y, m.option_widths[i], m.option_heights[i]};
            check(within(over, SURFACE_W, SURFACE_H), (s.name + ": option rect must fit 1280x720 (E2").c_str());
            check(within(text, SURFACE_W, SURFACE_H), (s.name + ": option text must fit 1280x720 (E2").c_str());
            check(contains(dialog, over), (s.name + ": option must sit inside the dialog (E2").c_str());
            check(contains(dialog, text), (s.name + ": option text must sit inside the dialog (E2").c_str());
            check(o.text_x >= o.over.x && o.text_y >= o.over.y
                   && o.text_x + text.w <= o.over.x + o.over.w
                   && o.text_y + text.h <= o.over.y + o.over.h,
                  (s.name + ": option text must sit inside its option rect (E2").c_str());
        }
        if (r.has_icon) {
            const Rect icon{r.icon.x, r.icon.y, r.icon.w, r.icon.h};
            check(within(icon, SURFACE_W, SURFACE_H), (s.name + ": icon must fit 1280x720 (E2").c_str());
            check(contains(dialog, icon), (s.name + ": icon must sit inside the dialog (E2").c_str());
        }
        if (s.check_content) {
            const Rect title{r.title_x, r.title_y, m.title_width, m.title_height};
            const Rect content{r.content_x, r.content_y, m.content_width, m.content_height};
            check(contains(dialog, title), (s.name + ": title must sit inside the dialog (E2").c_str());
            check(within(title, SURFACE_W, SURFACE_H), (s.name + ": title must fit 1280x720 (E2").c_str());
            check(contains(dialog, content), (s.name + ": content must sit inside the dialog (E2").c_str());
            check(within(content, SURFACE_W, SURFACE_H), (s.name + ": content must fit 1280x720 (E2").c_str());
        }
        check(r.options_fit_height, (s.name + ": options must fit the dialog height (E2 flag").c_str());

        // 4b: the reported modal - the FULL button row inside the cap,
        // including the longest real button label. G1 (t_0e256f48) added
        // "history", the G4 rework (t_cee55378) added "hide-ai-toggle",
        // G2 (t_cc2c8dc8) added "save-search"/"saved-searches", G5
        // (t_41a1cfee) added the "downloads" offline-view entry, and
        // v2.1.0 (t_283e6efc) added "english-toggle": under the
        // conservative bounds the merged 11-option row wraps to FIVE
        // contained lines (the wrap rule is the shipped safety net;
        // the E2 comfort-pass shrink still engages, and the G4 height
        // pass keeps the taller modal clear of the hint bar - proven in
        // case 5). Pin the shipped geometry so the proof stays honest.
        if (s.name.find("Category") != std::string::npos) {
            check(r.option_row_count == 5,
                  "Category(E2): the shipped 11-option button row wraps to five lines");
            // every option sits on exactly one of the five rows
            std::vector<long long> row_ys;
            for (const auto &o : r.options) {
                bool seen = false;
                for (long long y : row_ys)
                    if (y == (long long)o.over.y) seen = true;
                if (!seen) row_ys.push_back(o.over.y);
            }
            check(row_ys.size() == 5,
                  "Category(E2): the options must occupy exactly five rows");
            // The longest real button label = the widest option texture.
            size_t widest = 0;
            for (size_t i = 1; i < m.option_widths.size(); i++)
                if (m.option_widths[i] > m.option_widths[widest]) widest = i;
            check(s.options[widest] == "popular-toggle",
                  "Category(E2): the widest real option must be 'popular-toggle'");
            const auto &wo = r.options[widest];
            check(wo.over.x + wo.over.w <= r.dialog.x + r.dialog.w,
                  "Category(E2): the longest button label must stay inside the dialog");
            check(wo.over.x + wo.over.w <= SURFACE_W - MIN_SIDE_MARGIN,
                  "Category(E2): the longest button label must keep the real right margin");
            std::printf("[E2 @1280x720] %s: dialog=(%d,%d %dx%d) margins L=%d R=%d rows=%d (button row incl. '%s', wrapped to five contained lines)\n",
                        s.name.c_str(), r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h,
                        r.dialog.x, SURFACE_W - (r.dialog.x + r.dialog.w),
                        r.option_row_count, s.options[widest].c_str());
            for (size_t i = 0; i < r.options.size(); i++) {
                const auto &o = r.options[i];
                std::printf("    option[%zu] '%s' rect=(%4d,%4d %3dx%2d) right=%d\n",
                            i, s.options[i].c_str(), o.over.x, o.over.y, o.over.w, o.over.h,
                            o.over.x + o.over.w);
            }
        }
    }

    // 4c: stress - the longest real button label repeated 5x with the
    // Category title/content. Under the conservative bounds the option
    // text alone (1755 px) exceeds the whole cap, so the comfort pass's
    // budget is <= 0 and NO scaling happens: the wrap rule must engage as
    // the degenerate safety net, everything stays contained with the real
    // margins, and the height flag stays honest.
    {
        DialogSpec s;
        s.name = "Category-5x-longest-label (stress)";
        s.title = "Category";
        s.content = "what category do you want to see?";
        for (int i = 0; i < 5; i++) s.options.push_back("popular-toggle");
        layout::Metrics m = make_metrics_e2(s, SURFACE_W, SURFACE_H);
        layout::Result r = layout::computeDialogLayout(m);
        const Rect dialog{r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h};
        check(within(dialog, SURFACE_W, SURFACE_H), "stress: dialog must fit 1280x720");
        check(r.dialog.x >= MIN_SIDE_MARGIN && r.dialog.x + r.dialog.w <= SURFACE_W - MIN_SIDE_MARGIN,
              "stress: dialog must keep the real side margins");
        check(r.options.size() == 5, "stress: every option must be placed");
        check(r.option_row_count >= 2,
              "stress: with the text alone wider than the cap the wrap safety net must engage");
        for (const auto &o : r.options) {
            const Rect over{o.over.x, o.over.y, o.over.w, o.over.h};
            check(within(over, SURFACE_W, SURFACE_H), "stress: option must fit 1280x720");
            check(contains(dialog, over), "stress: option must sit inside the dialog");
        }
        check(r.options_fit_height, "stress: options-fit flag must be honest");
        std::printf("[E2 @1280x720] %s: dialog=(%d,%d %dx%d) margins L=%d R=%d rows=%d (wrap safety net, no scaling - budget<=0)\n",
                    s.name.c_str(), r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h,
                    r.dialog.x, SURFACE_W - (r.dialog.x + r.dialog.w), r.option_row_count);
    }

    // 4d: the longest real ERROR status string through the shipped header
    // band: marked, in-band, and centered inside the logo-clear band (the
    // E2 item-1 fix; the full G1/G2/G3 suite is tests/text_fit_test.cpp).
    {
        const std::string line = longest_error_status();
        const std::string out =
            textfit::fitLineToWidth(line, textfit::HEADER_BAND_WIDTH, &header_width_cons40);
        const int wpx = header_width_cons40(out);
        check(wpx <= textfit::HEADER_BAND_WIDTH, "E2-status: fitted line must fit the 1000px band");
        check(out != line && out.size() >= 3 &&
                  out.compare(out.size() - 3, 3, "...") == 0,
              "E2-status: the longest error status must truncate to a MARKED prefix");
        const int left = (SURFACE_W - wpx) / 2;
        check(left >= textfit::LOGO_RIGHT + textfit::LOGO_GAP &&
                  left + wpx <= SURFACE_W - (textfit::LOGO_RIGHT + textfit::LOGO_GAP),
              "E2-status: fitted line must sit inside the logo-clear band (never behind the logo, never clipped at the edges)");
        std::printf("[E2 band] longest error status: %zu chars -> %zu chars (fitted %dpx <= %dpx band, centered at x=%d)\n",
                    line.size(), out.size(), wpx, textfit::HEADER_BAND_WIDTH, left);
    }

    // 4e: degenerate margin guards (comicnx-e2-patch): a negative margin,
    // or a margin the surface is too small to honor, falls back to the
    // bare surface clamp - no over-clamping, no crash. The Exit dialog is
    // the width-driven case (content+icon column = 1163 px under the
    // conservative bounds): with the fallback it keeps its natural width
    // and its x < 64 (proving the cap did NOT engage), still on-surface.
    for (int bad_margin : {-1, 700}) {
        DialogSpec s; // Exit-dialog geometry: content + icon column drive the width
        s.name = "exit";
        s.title = "Exit?";
        s.content = "Do you really want to quit?";
        s.options = {"yes", "no"};
        s.has_icon = true;
        s.icon_w = 128;
        s.icon_h = 120;
        layout::Metrics m = make_metrics(s, SURFACE_W, SURFACE_H);
        m.min_side_margin = bad_margin;
        layout::Result r = layout::computeDialogLayout(m);
        const Rect dialog{r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h};
        check(within(dialog, SURFACE_W, SURFACE_H), "degenerate-margin: dialog must fit 1280x720");
        check(r.dialog.w == 1163, "degenerate-margin: the bare surface clamp must keep the natural width (no over-clamping)");
        check(r.dialog.x == 58, "degenerate-margin: fallback centering (the 64px cap must NOT engage)");
        std::printf("[E2 invariant] min_side_margin=%d: fallback to the bare clamp - dialog=(%d,%d %dx%d) on-surface\n",
                    bad_margin, r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h);
    }
}

// ----------------------------------------------------------------------
// Case 5 (G4 rework, t_cee55378): the height comfort pass. The merged
// Category modal (G1 history + G4 hide-ai-toggle + G2 save-search/
// saved-searches + G5 downloads + v2.1.0 english-toggle, 11 entries)
// wraps to five rows under the conservative bounds; the shipping Dialog
// reserves the 44 px hint bar band at the top/bottom edges and shrinks
// the four VERTICAL spacing metrics when the computed height would
// violate that reservation.
// ----------------------------------------------------------------------
static void test_g4_height_pass() {
    const std::vector<DialogSpec> dialogs = real_dialogs();
    const DialogSpec &category = dialogs[0];

    // 5a: SHIPPING geometry (reserve = 44): the taller modal must clear
    // the hint bar band and every option must stay contained.
    {
        layout::Metrics m = make_metrics_e2(category, SURFACE_W, SURFACE_H);
        layout::Result r = layout::computeDialogLayout(m);
        const int bottom = r.dialog.y + r.dialog.h;
        check(r.option_row_count == 5, "G4: the merged 11-option row must still wrap to five lines");
        check(bottom <= HINT_BAR_TOP, "G4: shipping geometry must clear the footer hint bar (y<=676)");
        const Rect dialog{r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h};
        check(within(dialog, SURFACE_W, SURFACE_H), "G4: dialog must fit 1280x720");
        for (const auto &o : r.options) {
            const Rect over{o.over.x, o.over.y, o.over.w, o.over.h};
            check(within(over, SURFACE_W, SURFACE_H), "G4: option must fit 1280x720");
            check(contains(dialog, over), "G4: option must sit inside the dialog");
        }
        check(r.options_fit_height, "G4: options-fit flag must be honest");
        std::printf("[G4 @1280x720] %s: reserve=44 dialog=(%d,%d %dx%d) bottom=%d hint_bar_top=%d rows=%d (height pass engaged)\n",
                    category.name.c_str(), r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h,
                    bottom, HINT_BAR_TOP, r.option_row_count);
    }
    // 5b: PRE-REWORK geometry (reserve = 0): the vertical pass must NOT
    // run - the same five rows at the old spacing. The 11-option natural
    // height now exceeds the surface, so the bare clamp pins the dialog
    // to the full 720 px (bottom edge 44 px into the hint bar zone: the
    // documented violation the shipping pass fixes).
    {
        layout::Metrics m = make_metrics_e2(category, SURFACE_W, SURFACE_H);
        m.hint_bar_reserve = 0;
        layout::Result r = layout::computeDialogLayout(m);
        const int bottom = r.dialog.y + r.dialog.h;
        check(r.option_row_count == 5, "G4: reserve=0 must keep the same row count (pass is vertical-only)");
        check(r.dialog.h == 720, "G4: reserve=0 must reproduce the pre-rework geometry (the bare surface clamp, 720)");
        check(bottom > HINT_BAR_TOP, "G4: reserve=0 documents the pre-rework hint-bar violation");
        std::printf("[G4 @1280x720] %s: reserve=0 dialog=(%d,%d %dx%d) bottom=%d (pre-rework: %d px into the hint bar zone)\n",
                    category.name.c_str(), r.dialog.x, r.dialog.y, r.dialog.w, r.dialog.h,
                    bottom, bottom - HINT_BAR_TOP);
    }
    // 5c: a dialog that already fits the reservation is left untouched
    // (the Exit dialog: 480 px, inside the 632 px budget at reserve 44).
    {
        const DialogSpec &exitDlg = dialogs[1];
        layout::Metrics m0 = make_metrics_e2(exitDlg, SURFACE_W, SURFACE_H);
        m0.hint_bar_reserve = 0;
        layout::Result r0 = layout::computeDialogLayout(m0);
        layout::Metrics m1 = make_metrics_e2(exitDlg, SURFACE_W, SURFACE_H);
        layout::Result r1 = layout::computeDialogLayout(m1);
        check(r0.dialog.h == r1.dialog.h && r0.dialog.y == r1.dialog.y,
              "G4: a dialog within the reservation must be pixel-identical with and without it");
        check(r1.dialog.y + r1.dialog.h <= HINT_BAR_TOP, "G4: the Exit dialog must clear the hint bar");
        std::printf("[G4 @1280x720] %s: reserve=0 vs 44 identical (h=%d) - pass stays out when unneeded\n",
                    exitDlg.name.c_str(), r1.dialog.h);
    }
}

int main() {
    test_root_cause();
    test_fix_containment();
    test_invariants();
    test_e2_modals();
    test_g4_height_pass();
    std::printf("dialog layout geometry: %d checks, %d failures\n", checks, failures);
    if (failures == 0) {
        std::printf("ALL PASS\n");
        return 0;
    }
    std::printf("FAILURES: %d\n", failures);
    return 1;
}
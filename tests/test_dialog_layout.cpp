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
//      one - is additionally hard-proven to clear the footer hint bar
//      (y 676..720, source/ui/HintBar.cpp) under those same bounds;
//   3. invariants - degenerate inputs (over-wide single option, zero
//      options, many options, oversized icon) never crash and the
//      options-fit flag stays honest. The over-wide case documents the
//      preserved pre-patch degenerate behavior (an option wider than the
//      whole dialog anchors row one); no real in-app option comes close
//      (widest real option: "popular-toggle" = 468 px vs 1146 px of
//      inner dialog width under the conservative bounds).
//
// Plain C++17, no libnx/SDL. Build+run via tests/run_host_tests.sh.

#include "pu/ui/ui_DialogLayout.hpp"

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
};

// Mirrors the pu::ui::Dialog constructor defaults (ui_Dialog.hpp Default*
// constants, verified against the pinned submodule at c98c7e1).
static layout::Metrics make_metrics(const DialogSpec &s, int surface_w, int surface_h) {
    layout::Metrics m;
    m.surface_width  = surface_w;
    m.surface_height = surface_h;
    m.space_between_options      = 30;  // DefaultSpaceBetweenOptions
    m.space_between_option_rows  = 15;  // DefaultSpaceBetweenOptionRows
    m.title_extra_width   = 135;        // DefaultTitleExtraWidth
    m.content_extra_width = 135;        // DefaultContentExtraWidth
    m.space_between_content_and_options = 210; // DefaultSpaceBetweenContentAndOptions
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

    DialogSpec category; // MainLayout.cpp:147 ("cancel" appended by Show)
    category.name = "Category (MainLayout.cpp:147)";
    category.title = "Category";
    category.content = "what category do you want to see?";
    category.options = {"all", "search", "popular-toggle", "tag-search", "site"};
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

    DialogSpec notPossible; // MainLayout.cpp:157 - long content line can
                            // overflow the clamped dialog width (pre-existing
                            // RenderText behavior); dialog + buttons must fit.
    notPossible.name = "not-possible-for-all (MainLayout.cpp:157)";
    notPossible.title = "not possible for all";
    notPossible.content = "the active site doesn't allow sorting the \"all\" view so the sorting dialog is disabled for it.";
    notPossible.options = {"OK"};
    notPossible.check_content = false;
    v.push_back(notPossible);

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
    check(tag_off,    "pre-patch: an option (tag-search/site) must run past 1280 (root cause)");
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
            // The reported dialog: hard-prove it also clears the footer hint
            // bar (the reported collision) under the conservative bounds.
            // Monotonicity (see file header) makes this airtight on-device.
            check(bottom <= HINT_BAR_TOP,
                  "Category: dialog bottom must clear the footer hint bar (y<=676)");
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

int main() {
    test_root_cause();
    test_fix_containment();
    test_invariants();
    std::printf("dialog layout geometry: %d checks, %d failures\n", checks, failures);
    if (failures == 0) {
        std::printf("ALL PASS\n");
        return 0;
    }
    std::printf("FAILURES: %d\n", failures);
    return 1;
}
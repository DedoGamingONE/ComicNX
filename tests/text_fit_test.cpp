// Host-side proof for the E2 header/status text-fit fix (card t_799bba28).
//
// Device report (owner, v1.3.1, screenshots zfCB/bN9E/JrSG): the centered
// header/status TextBlock rendered an UNBOUNDED texture - the network-error
// status line (message + 80-char bounded detail + hints suffix) and long
// queries/tag names were clipped MID-WORD at both screen edges and ran
// behind the top-left logo ('...anal sort by: date (page: 1) loading...').
//
// What ships (the exact code tested here, include/text_fit.hpp): every
// header/status line (main-grid header via MainLayout::setHeaderText,
// detail title via DetailLayout::refreshTexts) goes through
// textfit::fitLineToWidth(line, HEADER_BAND_WIDTH, real-TTF-width-fn)
// before it is handed to the TextBlock. The device passes the REAL font
// metrics (pu::ui::render::GetTextWidth, the same TTF routine the renderer
// uses to draw the texture), so the on-device fit is exact. This suite
// proves the algorithmic guarantees on the host with conservative per-char
// width models (the same over-estimation family as
// tests/test_dialog_layout.cpp) over the longest real strings:
//   G1 width:     result == line (only when width_of(line) <= avail),
//                 else width_of(result) <= avail - UNCONDITIONALLY, for
//                 ANY width function (every candidate is width-checked
//                 before it is returned; monotonicity is never assumed).
//   G2 word-safe: result == line, or result == <prefix of line ending at
//                 a word boundary (space)> + "...". The degenerate
//                 single-token fallback (longest CHARACTER prefix + "...")
//                 is only reachable when no whole word + marker fits the
//                 band - verified as a precondition, never assumed.
//   G3 floor:     result == "" only when width_of("...") > avail (not even
//                 the marker fits - drawing nothing clips nothing), and the
//                 result is NEVER "" when the marker fits.
// Plus:
//   - band geometry: a centered text of width <= HEADER_BAND_WIDTH keeps
//     its left edge at/after the logo-clear boundary (never behind the
//     logo) and its right edge symmetric inside the surface (never
//     clipped at a screen edge) - checked for EVERY width 0..band.
//   - device-constant mirrors: the geometry constants in text_fit.hpp are
//     hard-checked against values mirrored from the device source
//     (MainLayout.cpp / DetailLayout.cpp), so a drift on either side
//     fails the suite.
//   - maximality witnesses (independent recomputation, any width fn): a
//     word-boundary cut keeps the LONGEST prefix that fits (no boundary
//     candidate strictly longer than the returned one fits); the degenerate
//     branch only fires when NO word-boundary candidate fits at all.
//
// Model bridging (host proof -> device truth): G1 is proved for the SAME
// width function that was passed in, so on-device (real TTF metrics,
// avail = 1000 px) the shipped result provably fits the band; the
// conservative host models additionally show the algorithm word-safely
// truncates long strings ~2x earlier than needed (never over-truncating
// real headers: the realistic-upper-bound model proves typical lines pass
// through UNCHANGED).
//
// Plain C++17, no libnx/SDL. Build+run via tests/run_host_tests.sh.

#include "text_fit.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <map>
#include <tuple>
#include <utility>
#include <vector>

// ----------------------------------------------------------------------
// check harness (same style as test_dialog_layout.cpp)
// ----------------------------------------------------------------------
static int checks = 0;
static int failures = 0;
static void check(bool ok, const std::string &what) {
    checks++;
    if (!ok) { failures++; std::printf("FAIL: %s\n", what.c_str()); }
}
static std::string tail(const std::string &s, size_t n) {
    return s.size() <= n ? s : s.substr(s.size() - n);
}

// ----------------------------------------------------------------------
// width models
// ----------------------------------------------------------------------
// Conservative over-estimate, same family as tests/test_dialog_layout.cpp:
// 1.0 px per point per character. The header font is 40pt
// (pu::ui::MakeDefaultFontName(40), source/ui/MainLayout.cpp:36 /
// DetailLayout.cpp:40), i.e. 40 px/char - roughly 1.7-2x the documented
// real glyph advance (~0.5-0.6 em), so fits proven under it are strictly
// stronger than on-device.
static int width_cons40(const std::string &s) {
    return (int)std::ceil((double)s.size() * 40.0);
}
// Realistic upper-bound model: 0.6 em at 40pt = 24 px/char (the TOP of the
// documented real advance range; digits/spaces are narrower). A string
// that fits under this model fits on-device with room to spare - used to
// prove the fix never over-truncates a normal header.
static int width_real24(const std::string &s) {
    return (int)std::ceil((double)s.size() * 24.0);
}
// Adversarial NON-monotone model: G1/G2/G3 must hold for ANY width
// function (text_fit.hpp promises this - every candidate is width-checked
// before it is returned). A width that goes DOWN as the string grows.
static int width_nonmono(const std::string &s) {
    return (int)((s.size() * 7u) % 13u);
}

// ----------------------------------------------------------------------
// device-geometry mirrors (hard-checked against text_fit.hpp constants)
// ----------------------------------------------------------------------
// Mirrored from the device source as of d8dc447:
//   source/ui/MainLayout.cpp:28    SetWidth(pu::ui::render::BaseScreenWidth) -> 1280
//   source/ui/MainLayout.cpp:31-32 Image::New(14, 26, ...) + SetWidth(111)
//   source/ui/DetailLayout.cpp:30,36-37  same logo geometry
static constexpr int DEV_SURFACE_W = 1280;
static constexpr int DEV_LOGO_X = 14;
static constexpr int DEV_LOGO_WIDTH = 111;
static constexpr int DEV_LOGO_GAP = 15; // the fit's own min clearance (design constant)

static void test_constants() {
    check(textfit::SURFACE_WIDTH == DEV_SURFACE_W,
          "mirror: SURFACE_WIDTH must be the renderer's 1280 (BaseScreenWidth)");
    check(textfit::LOGO_X == DEV_LOGO_X && textfit::LOGO_WIDTH == DEV_LOGO_WIDTH,
          "mirror: logo geometry must match Image::New(14,26)+SetWidth(111)");
    check(textfit::LOGO_RIGHT == textfit::LOGO_X + textfit::LOGO_WIDTH,
          "geometry: LOGO_RIGHT must be LOGO_X + LOGO_WIDTH");
    check(textfit::LOGO_GAP == DEV_LOGO_GAP, "mirror: logo gap constant");
    check(textfit::HEADER_BAND_WIDTH ==
              textfit::SURFACE_WIDTH - 2 * (textfit::LOGO_RIGHT + textfit::LOGO_GAP),
          "geometry: band must equal surface - 2*(logo_right+gap)");
    check(textfit::HEADER_BAND_WIDTH == 1000,
          "geometry: the shipped band is 1000 px (1280 - 2*140)");
    check(std::string(textfit::ELLIPSIS) == "...", "marker is '...'");
}

// ----------------------------------------------------------------------
// band geometry: centered text of width <= band never touches the logo
// zone nor a screen edge - for EVERY width, not a sample.
// ----------------------------------------------------------------------
static void test_band_geometry() {
    bool left_ok = true, right_ok = true;
    for (int w = 0; w <= textfit::HEADER_BAND_WIDTH; w++) {
        const int left = (textfit::SURFACE_WIDTH - w) / 2; // integer division rounds UP
        if (left < textfit::LOGO_RIGHT + textfit::LOGO_GAP) left_ok = false;
        if (left + w > textfit::SURFACE_WIDTH - (textfit::LOGO_RIGHT + textfit::LOGO_GAP))
            right_ok = false;
    }
    check(left_ok, "band geometry: a centered text of width <= band must clear the logo (left >= 140)");
    check(right_ok, "band geometry: a centered text of width <= band must stay inside the surface (right <= 1140)");
    // The boundary itself: width == band lands exactly on the clearances.
    const int left_at_band = (textfit::SURFACE_WIDTH - textfit::HEADER_BAND_WIDTH) / 2;
    check(left_at_band == textfit::LOGO_RIGHT + textfit::LOGO_GAP,
          "band geometry: width == band must land exactly at the logo clearance (140)");
}

// ----------------------------------------------------------------------
// corpus: the longest REAL strings (built verbatim from the shipping code)
// ----------------------------------------------------------------------
// Hints suffix every status line ends with (MainLayout.cpp showStatusLine).
static const char *const HINTS = "  X: options  L/R: page  B: exit";
// Longest real status message (search_path.cpp statusMessage): TRANSPORT_ERROR.
static const char *const MSG_TRANSPORT = "network error - connection stalled or lost"; // 42 chars
// Longest real detail the app can render: lastStatusDetail capped at 80
// chars + "..." (MainLayout.cpp:121), in the E1 phase-timing shape
// net_queue.cpp appends to transportError. Deterministic: padded to 80.
static std::string longest_detail80() {
    const std::string base = "[d1.2 c0.3 t4.5 f6.7 T8.9 #28] [d2.2 c0.4 t5.5 f7.7 T9.9 #0] ";
    std::string d;
    while (d.size() < 80) d += base;
    d.resize(80);
    return d;
}
// The longest real ERROR status line: TAG mode with a 64-char tag (the same
// user-data stress DetailLayout's tag-confirm dialog uses), popular sort,
// 4-digit pages, longest message, 80-char detail + "...", hints suffix -
// assembled exactly like showStatusLine() does.
static std::string longest_error_status() {
    const std::string tag(64, 'x');
    const std::string header = tag + " sort by: popular (page: 999/9999)";
    return header + "  [" + MSG_TRANSPORT + ": " + longest_detail80() + "...]" + HINTS;
}
// Same, but with a realistic MULTI-WORD long query (spaces inside the user
// data): the word-boundary cut must engage (whole words fit the band).
static std::string longest_error_status_multiform() {
    const std::string query = "a long multi word search query that the user typed on purpose to stress the header fit";
    const std::string header = query + " sort by: popular (page: 999/9999)";
    return header + "  [" + MSG_TRANSPORT + ": " + longest_detail80() + "...]" + HINTS;
}
// The device screenshot family: '...anal sort by: date (page: 1) loading...'
// - a SEARCH-mode header whose query ends in "anal" (the left screen edge
// cut that word mid-way in v1.3.1) while the loading state appends
// "  loading..." (MainLayout.cpp loadPage). Query stress: 60 chars + "anal".
static std::string device_loading_fragment() {
    std::string query(60, 'q');
    query += "anal";
    return query + " sort by: date (page: 1)" + "  loading...";
}
// Typical real headers that must pass through UNCHANGED on-device (the fix
// must not over-truncate normal operation). Under the realistic-upper-bound
// model (24 px/char) these fit the 1000 px band with room to spare. (Status
// lines with the full hints suffix - e.g. the 74-char no-results line - are
// genuinely wider than the band and belong to the truncation corpus above,
// not to this set.)
static std::vector<std::string> typical_headers() {
    return {
        "all sort by: date (page: 1)",
        "all sort by: date (page: 12/345)",
        "yuri sort by: popular (page: 7/100)",
        "all sort by: date (page: 1)  loading...",
    };
}

// ----------------------------------------------------------------------
// result classification + independent maximality witness
// ----------------------------------------------------------------------
struct FitWitness {
    bool identity = false;  // result == line
    bool word_cut = false;  // result == word-boundary prefix (or empty) + ELLIPSIS
    bool char_cut = false;  // result == non-empty character prefix + ELLIPSIS (degenerate)
    bool empty = false;     // result == ""
    std::string prefix;     // result minus the ELLIPSIS marker (when cut)
};

static FitWitness classify(const std::string &line, const std::string &out) {
    FitWitness w;
    const std::string ell(textfit::ELLIPSIS);
    w.identity = (out == line);
    w.empty = out.empty();
    if (!w.identity && !w.empty && out.size() >= ell.size() &&
        out.compare(out.size() - ell.size(), ell.size(), ell) == 0) {
        w.prefix = out.substr(0, out.size() - ell.size());
        const bool p_is_prefix =
            w.prefix.size() <= line.size() &&
            line.compare(0, w.prefix.size(), w.prefix) == 0;
        // A word-boundary cut ends exactly where a space follows in the
        // line (the cut point; trailing spaces before it were trimmed).
        // An empty prefix is the bare marker (boundary-honest in either
        // branch). A non-empty prefix NOT followed by a space is the
        // degenerate character cut.
        const bool ends_at_space =
            w.prefix.empty() ||
            (w.prefix.size() < line.size() && line[w.prefix.size()] == ' ');
        w.word_cut = p_is_prefix && (w.prefix.empty() || ends_at_space);
        w.char_cut = p_is_prefix && !w.prefix.empty() && !ends_at_space;
    }
    return w;
}

// Independent maximality witness (holds for ANY width function): no
// word-boundary candidate STRICTLY LONGER than `prefix` fits the band.
// Candidate prefixes only grow with the boundary position (trailing-space
// trimming never shrinks below an earlier boundary's), and the fit scans
// boundaries right-to-left, so this is exactly "the returned cut keeps the
// most text that fits". For the degenerate branch, call with prefix="" :
// it then proves NO word-boundary candidate fits at all.
static bool no_longer_word_candidate_fits(const std::string &line,
                                          const std::string &prefix,
                                          int avail, const textfit::WidthFn &width_of) {
    const std::string ell(textfit::ELLIPSIS);
    std::size_t pos = 0;
    while ((pos = line.find(' ', pos)) != std::string::npos) {
        std::string p = line.substr(0, pos);
        std::size_t end = p.size();
        while (end > 0 && p[end - 1] == ' ') end--;
        p.resize(end);
        if (width_of(p + ell) <= avail && p.size() > prefix.size()) return false;
        pos++;
    }
    return true;
}

// ----------------------------------------------------------------------
// property sweep: G1/G2/G3 + witnesses over corpus x models x bands
// ----------------------------------------------------------------------
static void sweep_line(const std::string &line, const std::string &line_what,
                       const textfit::WidthFn &width_of, const std::string &model_what,
                       bool monotone, int avail) {
    const std::string out = textfit::fitLineToWidth(line, avail, width_of);
    const int eff_avail = avail < 0 ? 0 : avail;
    const std::string ell(textfit::ELLIPSIS);
    const FitWitness w = classify(line, out);
    const std::string ctx = line_what + " @" + model_what + " avail=" + std::to_string(avail);

    // G1 width (identity when it fits; otherwise the result fits).
    if (width_of(line) <= eff_avail) {
        check(w.identity, "G1a identity must hold: " + ctx);
    } else {
        check(width_of(out) <= eff_avail, "G1b fitted result must fit: " + ctx);
        check(!w.empty || width_of(ell) > eff_avail, "G3 empty only below marker width: " + ctx);
    }
    // G3 converse: when the marker fits, the result is never "" (an EMPTY
    // LINE is the exception - "" is its G1a identity, not the G3 floor).
    if (width_of(ell) <= eff_avail && !line.empty()) {
        check(!out.empty(), "G3b marker fits => non-empty result: " + ctx);
    }
    // G2 shape + branch witnesses.
    if (!w.identity) {
        check(w.word_cut || w.char_cut || w.empty, "G2 result shape (word cut / degenerate / empty): " + ctx);
        if (w.word_cut) {
            check(no_longer_word_candidate_fits(line, w.prefix, eff_avail, width_of),
                  "G2-max no longer word-boundary candidate fits: " + ctx);
        } else if (w.char_cut) {
            // Degenerate branch precondition: no whole-word candidate fits
            // (model-agnostic: the word pass tried every boundary right-to-
            // left and fell through, so the character branch is legitimate).
            check(no_longer_word_candidate_fits(line, std::string(), eff_avail, width_of),
                  "G2-degenerate no word-boundary candidate fits at all: " + ctx);
            // And no LONGER character prefix + marker fits (the fallback
            // scans from the longest prefix down). MONOTONE models only:
            // with a non-monotone width a longer prefix can coincidentally
            // fit after the scan passed it (the header's maximality promise
            // is explicitly the monotone case).
            if (monotone) {
                bool longer_fits = false;
                for (std::size_t k = w.prefix.size() + 1; k <= line.size(); k++) {
                    std::string p = line.substr(0, k);
                    std::size_t end = p.size();
                    while (end > 0 && p[end - 1] == ' ') end--;
                    p.resize(end);
                    if (width_of(p + ell) <= eff_avail) { longer_fits = true; break; }
                }
                check(!longer_fits, "G2-char-max no longer character prefix fits: " + ctx);
            }
        }
    }
}

static void test_property_sweep() {
    const std::vector<std::pair<std::string, std::string>> corpus = {
        {"longest real ERROR status (64-char tag)", longest_error_status()},
        {"longest real ERROR status (multi-word query)", longest_error_status_multiform()},
        {"device screenshot family ('...anal ... loading...')", device_loading_fragment()},
        {"typical: all/date/page1", "all sort by: date (page: 1)"},
        {"typical: loading state", "all sort by: date (page: 1)  loading..."},
        {"typical: no-results + hints", std::string("all sort by: date (page: 3)  [no results]") + HINTS},
        {"empty line", ""},
        {"single word", "supercalifragilistic"},
        {"trailing spaces", "abc    "},
        {"leading spaces", "    abc def"},
        {"multiple spaces", "a  b   c"},
        {"exact band fit (25 chars @40px)", std::string(25, 'a')},
        {"one over band (26 chars @40px)", std::string(26, 'a')},
    };
    const std::vector<int> avails = {
        textfit::HEADER_BAND_WIDTH, 999, 500, 200, 123, 60, 24, 23, 5, 1, 0, -7,
    };
    for (const auto &c : corpus) {
        for (int a : avails) {
            sweep_line(c.second, c.first, &width_cons40, "cons40", true, a);
            sweep_line(c.second, c.first, &width_real24, "real24", true, a);
            sweep_line(c.second, c.first, &width_nonmono, "nonmono", false, a);
        }
    }
}

// ----------------------------------------------------------------------
// headline scenarios: the longest real strings at the shipped band
// ----------------------------------------------------------------------
static std::vector<std::pair<std::string, textfit::WidthFn>> models() {
    return {
        {"cons40", textfit::WidthFn(&width_cons40)},
        {"real24", textfit::WidthFn(&width_real24)},
    };
}

static void test_longest_error_status() {
    const std::string line = longest_error_status();
    std::printf("[corpus] longest real ERROR status: %zu chars (64-char tag token + 42-char message + 80-char detail + hints)\n",
                line.size());
    for (const auto &m : models()) {
        const std::string out = textfit::fitLineToWidth(line, textfit::HEADER_BAND_WIDTH, m.second);
        check((int)m.second(out) <= textfit::HEADER_BAND_WIDTH,
              "E2-error-status: fitted line must fit the band under " + m.first);
        check(out != line, "E2-error-status: the longest status must truncate under " + m.first);
        const FitWitness w = classify(line, out);
        check(w.word_cut || w.char_cut,
              "E2-error-status: cut must be boundary-honest under " + m.first);
        if (w.word_cut) {
            check(no_longer_word_candidate_fits(line, w.prefix, textfit::HEADER_BAND_WIDTH, m.second),
                  "E2-error-status: word cut must be maximal under " + m.first);
            std::printf("[fit @band/%s] word-boundary cut: %zu -> %zu chars, tail='...%s'\n",
                        m.first.c_str(), line.size(), out.size(), tail(out, 20).c_str());
        } else if (w.char_cut) {
            // Precondition: no whole word + marker fits (the 64-char tag
            // token alone is wider than the whole band) - the documented
            // degenerate branch, the honest behavior for single-token user
            // data that wide: marked, in-band, never off-screen.
            check(no_longer_word_candidate_fits(line, std::string(), textfit::HEADER_BAND_WIDTH, m.second),
                  "E2-error-status: degenerate precondition under " + m.first);
            std::printf("[fit @band/%s] degenerate char cut (no word fits the band): %zu -> %zu chars, tail='...%s'\n",
                        m.first.c_str(), line.size(), out.size(), tail(out, 20).c_str());
        }
        // The core device promise: centered, the fitted line never reaches
        // the logo zone nor a screen edge - whatever the cut branch.
        const int wpx = m.second(out);
        const int left = (textfit::SURFACE_WIDTH - wpx) / 2;
        check(left >= textfit::LOGO_RIGHT + textfit::LOGO_GAP &&
                  left + wpx <= textfit::SURFACE_WIDTH - (textfit::LOGO_RIGHT + textfit::LOGO_GAP),
              "E2-error-status: fitted line must sit inside the logo-clear band under " + m.first);
    }
}

static void test_device_fragment_family() {
    // The reconstructed device string ('...anal sort by: date (page: 1)
    // loading...'): the query is one 64-char token, wider than the band
    // under every model - the marked, in-band fallback is the honest
    // behavior; the multi-word sibling below proves the word-boundary cut
    // on realistic user data.
    const std::string line = device_loading_fragment();
    for (const auto &m : models()) {
        const std::string out = textfit::fitLineToWidth(line, textfit::HEADER_BAND_WIDTH, m.second);
        check((int)m.second(out) <= textfit::HEADER_BAND_WIDTH,
              "E2-fragment: fitted line must fit the band under " + m.first);
        check(out != line, "E2-fragment: the device-fragment family must truncate under " + m.first);
        const FitWitness w = classify(line, out);
        check(w.word_cut || w.char_cut, "E2-fragment: cut must be boundary-honest under " + m.first);
        const int wpx = m.second(out);
        const int left = (textfit::SURFACE_WIDTH - wpx) / 2;
        check(left >= textfit::LOGO_RIGHT + textfit::LOGO_GAP &&
                  left + wpx <= textfit::SURFACE_WIDTH - (textfit::LOGO_RIGHT + textfit::LOGO_GAP),
              "E2-fragment: no clip behind the logo / at the edges under " + m.first);
        std::printf("[fit @band/%s] device-fragment family: %zu -> %zu chars\n",
                    m.first.c_str(), line.size(), out.size());
    }
    // Multi-word sibling: the word-boundary cut MUST engage and keep the
    // longest fitting prefix (independent maximality witness).
    const std::string ml = longest_error_status_multiform();
    for (const auto &m : models()) {
        const std::string out = textfit::fitLineToWidth(ml, textfit::HEADER_BAND_WIDTH, m.second);
        const FitWitness w = classify(ml, out);
        check(w.word_cut, "E2-multiform: multi-word query must cut at a WORD boundary under " + m.first);
        check(no_longer_word_candidate_fits(ml, w.prefix, textfit::HEADER_BAND_WIDTH, m.second),
              "E2-multiform: the cut must be the longest fitting one under " + m.first);
        std::printf("[fit @band/%s] multiform query: word cut at %zu chars, tail='...%s'\n",
                    m.first.c_str(), w.prefix.size(), tail(out, 20).c_str());
    }
}

static void test_no_over_truncation() {
    // Typical real headers must pass through UNCHANGED under the realistic
    // upper-bound model (24 px/char) - the fix must not ellipsize normal
    // operation. (Under the deliberately-2x-conservative model they may
    // truncate; that is the model, not the fix.)
    for (const auto &h : typical_headers()) {
        check(width_real24(h) <= textfit::HEADER_BAND_WIDTH,
              "E2-no-over-truncation: typical header must fit the band under the realistic model");
        const std::string out = textfit::fitLineToWidth(h, textfit::HEADER_BAND_WIDTH, &width_real24);
        check(out == h, "E2-no-over-truncation: '" + tail(h, 30) + "' must pass through unchanged");
    }
}

// ----------------------------------------------------------------------
// degenerate edges
// ----------------------------------------------------------------------
static void test_degenerate_edges() {
    // Empty line: identity at any band (including negative -> clamped 0).
    check(textfit::fitLineToWidth("", 1000, &width_cons40) == "",
          "edge: empty line is the empty line");
    check(textfit::fitLineToWidth("", -5, &width_cons40) == "",
          "edge: empty line with negative band");
    check(textfit::fitLineToWidth("abc", -5, &width_cons40) == "",
          "edge: negative band behaves as 0 (not even the marker fits)");

    // A single space FITS any sane band -> identity (G1a), not a cut.
    check(textfit::fitLineToWidth(" ", 1000, &width_cons40) == " ",
          "edge: a fitting single-space line is the identity");
    // An all-spaces line that does NOT fit: the word pass trims to the
    // empty prefix -> the bare marker (boundary-honest, never a clip).
    check(textfit::fitLineToWidth(std::string(30, ' '), 1000, &width_cons40) == "...",
          "edge: an over-wide spaces-only line must degrade to the marker");

    // Exact-fit boundary under cons40: 25 chars = 1000 px = the band ->
    // identity; 26 chars -> the marked fallback (no word boundary exists).
    const std::string exact(25, 'a');
    check(textfit::fitLineToWidth(exact, 1000, &width_cons40) == exact,
          "edge: width == band must be the identity (G1 boundary)");
    const std::string over(26, 'a');
    const std::string o = textfit::fitLineToWidth(over, 1000, &width_cons40);
    check(o != over && width_cons40(o) <= 1000 && o.size() == 25 && o.substr(22) == "...",
          "edge: one char over the band must truncate to the longest fitting marked prefix");

    // Marker floor: avail below width("...") (120 px under cons40) -> the
    // result is "" (G3); at exactly 120 px the marker alone fits -> "...".
    check(textfit::fitLineToWidth("hello world", 119, &width_cons40) == "",
          "edge: band below the marker width must yield '' (G3)");
    check(textfit::fitLineToWidth("hello world", 120, &width_cons40) == "...",
          "edge: band exactly the marker width must yield the bare marker");
}

// ----------------------------------------------------------------------
// F1 (t_8ab9a1fa): composed header + protected phase-bracket survival
// ----------------------------------------------------------------------
// The COMBINED behavior neither E1 nor E2 covered alone: the ERROR status
// line composes header + '  [' + message + ': ' + detail + ']' + hints,
// and the detail carries swurl's phase-timing bracket — single-token
// (no internal spaces, comma-separated, whole seconds) since this card,
// so the fit can never cut inside it. The device reality (v1.3.2): the
// composed line is wider than the band on hardware, so the plain fit cut
// BEFORE the bracket could display ('...[network error -'). Guarantee now
// proved for the composed line = real sort/status strings + the worst
// realistic bracket (full budgets [d30,c30,t30,f300,T300,#28]) at the
// realistic-upper-bound model — and UNCONDITIONALLY for any width
// function whenever the bracket alone fits the band (true-TTF bridging:
// the device passes real TTF metrics as the width callback; the
// guarantee holds for ANY width function, so it holds for the real one).
static const char *const F1_BRACKET = "[d30,c30,t30,f300,T300,#28]";

static void f1_survival(const std::string &line, const std::string &expect_token,
                        const textfit::WidthFn &width_of, const std::string &model) {
    const std::string token = textfit::findProtectedToken(line);
    check(token == expect_token, "F1 detect: the phase bracket must be the protected token under " + model);
    if (width_of(token) > textfit::HEADER_BAND_WIDTH)
        return; // survival guarantee is vacuous under this model (bracket alone exceeds the band)
    const std::string out = textfit::fitLineWithProtected(line, textfit::HEADER_BAND_WIDTH, width_of);
    check((int)width_of(out) <= textfit::HEADER_BAND_WIDTH, "F1 width: the fitted line must fit the band under " + model);
    check(out.find(token) != std::string::npos, "F1 survival: the full bracket must appear in the fitted line under " + model);
}

static void test_f1_composed_survival() {
    const std::string msg = "network error - connection stalled or lost";
    const std::string detail = std::string("Timeout was reached ") + F1_BRACKET; // worst realistic detail
    // 1) the device screenshot line verbatim (all/date/page 1/1 + message + bracket)
    const std::string device_line = "all sort by: date (page: 1/1)  [" + msg + ": " + detail + "]" + HINTS;
    // 2) the longest real composed header (64-char tag stress) + bracketed detail
    const std::string longest = std::string(64, 'x') + " sort by: popular (page: 999/9999)  [" + msg + ": " + detail + "]" + HINTS;
    // 3) multi-word query variant
    const std::string multi = "a long multi word search query that the user typed on purpose to stress the header fit sort by: popular (page: 999/9999)  [" + msg + ": " + detail + "]" + HINTS;
    // 4) realistic mid-size guard-fired line (the boundary case the moved
    //    guard exists for: T just over 60 s of sub-32 B/s transfer)
    const std::string guard_tok = "[d1,c29,t29,f59,T60,#28]";
    const std::string guard = "yuri sort by: date (page: 3/50)  [network error - connection stalled or lost: Timeout was reached " + guard_tok + "]" + HINTS;
    const std::vector<std::pair<std::string, std::string>> corpus = {
        {"device screenshot line", device_line},
        {"longest real (64-char tag)", longest},
        {"multi-word query", multi},
        {"guard-fired boundary line", guard},
    };
    for (const auto &c : corpus) {
        for (const auto &m : models()) {
            f1_survival(c.second, c.first == "guard-fired boundary line" ? guard_tok : std::string(F1_BRACKET),
                        m.second, m.first);
        }
        f1_survival(c.second, c.first == "guard-fired boundary line" ? guard_tok : std::string(F1_BRACKET),
                    textfit::WidthFn(&width_nonmono), "nonmono");
    }
    // Determinism: a line WITHOUT a protected bracket behaves exactly like
    // the plain E2 fit (no behavior change for normal headers).
    for (const auto &h : typical_headers()) {
        for (const auto &m : models()) {
            check(textfit::fitLineWithProtected(h, textfit::HEADER_BAND_WIDTH, m.second) ==
                      textfit::fitLineToWidth(h, textfit::HEADER_BAND_WIDTH, m.second),
                  "F1 determinism: no-token line matches the plain fit under " + m.first);
        }
    }
    // Whole-line-fits identity (bracket inside, fits the band under this
    // width fn). NOTE: under the real-metric models a full realistic
    // bracket line NEVER fits the band on-device - the reorder branch is
    // the permanent state for the composed error line; the identity path
    // is only exercisable through the any-width-function clause.
    const std::string shortl = std::string("yuri sort by: date (page: 1) ") + F1_BRACKET;
    check(textfit::fitLineToWidth(shortl, textfit::HEADER_BAND_WIDTH, &width_nonmono) != shortl ||
          textfit::fitLineWithProtected(shortl, textfit::HEADER_BAND_WIDTH, &width_nonmono) == shortl,
          "F1 identity: whenever the plain fit says it fits, the protected fit is the identity");
    // Headline transcript: what the device line becomes under the realistic model.
    {
        const std::string out = textfit::fitLineWithProtected(device_line, textfit::HEADER_BAND_WIDTH, &width_real24);
        std::printf("[F1 @band/real24] device line %zu -> %zu chars, head='%s'\n",
                    device_line.size(), out.size(), out.substr(0, 42).c_str());
    }
}


// ----------------------------------------------------------------------
// F1-rework (t_356250aa, review finding 1): exact-renderer-TTF-path witness
// ----------------------------------------------------------------------
// t_63fd27a8 (gate correction): the LIVE measurement through the real
// renderer bridge now lives in tests/text_fit_bridge_test.cpp (real
// pu::ttf::Font + Plutonium's vendored SDL2_ttf layer + pinned FreeType on
// the pinned font binaries). This suite's fontTools tables are RETAINED as
// the conservative UPPER BOUNDS (and the bridge suite asserts its real
// measurements stay under them); the table-consuming witness below stays as
// the sha256-pinned, non-vacuous upper-bound half of the contract.
// The device measures the header through the EXACT renderer TTF path:
// GetTextWidth(MakeDefaultFontName(40), s) -> GetTextDimensions ->
// pu::ttf::Font (FreeType TTF metrics; source/pu/ttf/ttf_Font.cpp). The font
// registered in the DefaultFont@40 slot on-device is the Switch system
// shared font (main.cpp: AddDefaultAllSharedFonts + AddExtraDefaultFontSize
// (40)), whose binary lives on hardware; the reproducible host witness
// therefore measures the pinned TTF binaries below through the same metric
// (fontTools glyph advances at the same 40 px size; tools/f1_ttf_witness.py
// downloads the pinned archives, verifies their sha256, and prints the same
// numbers — tests/README.md carries both source URLs and archive sha256s):
//   - Roboto Regular — the closest public analogue of the shared font;
//   - DejaVu Sans    — decisively wider, cross-check bound.
// Table values are per-glyph UPPER BOUNDS (max(advance, outline right edge)
// scaled 40/upem, +1 px FreeType-rounding slack) — fits proven under them
// are at least as strong as under exact metrics. NON-VACUOUS proof (the
// review finding): for BOTH pinned fonts every witness token measures > 0
// (the metric is alive — no skipping), <= the 1000 px band, every composed
// corpus line measures OVER the band (the survival branch genuinely
// engages), and the exact fitLineWithProtected output through that measured
// callback RETAINS the whole token.
//
// t_d020d8f1 (exact-font criterion, documented exception): the on-device
// DefaultFont@40 slot is the Switch SYSTEM SHARED FONT, resolved at runtime
// through the pl service (renderer AddDefaultAllSharedFonts ->
// plGetSharedFontByType, render_Renderer.cpp:308); no binary for it exists
// in the repo or the devkitPro toolchain (both searched 2026-12-11), so it
// cannot be measured on this host. The honest ceiling — per the contract's
// fallback — is recorded here: the tables are conservative upper bounds
// from the closest public analogues (Roboto = closest match to the system
// font, DejaVu = decisively wider cross-check), now CONSUMED FROM THE
// COMMITTED GENERATOR FIXTURE (tests/fixtures/ttf_witness.json) with
// sha256 pins against the pinned archives instead of hand-embedded copies,
// and the device-run phase bracket remains the empirical verifier for the
// console-font case.

// t_d020d8f1 (review finding 1 follow-up): the pinned tables are no longer
// hand-embedded copies — the suite consumes the committed generator output
// tests/fixtures/ttf_witness.json (regenerate + verify with
// `uv run --with fontTools python tools/f1_ttf_witness.py`; the tool
// downloads the pinned archives and verifies their sha256 BEFORE emitting
// the tables). The pins below are asserted against the fixture, so what
// this test measures is byte-for-byte auditable generator output, and a
// fixture that drifted from the pinned archives FAILS the suite (no skip
// path). The fixtures dir is argv[1] (tests/run_host_tests.sh passes it).

struct PinnedWitness {
    const char *archive;   // key inside tests/fixtures/ttf_witness.json
    const char *sha256;    // pin — must match the generator's ARCHIVES pin
};
static const PinnedWitness PINNED_WITNESS[] = {
    {"roboto-v2.138.zip",
     "c825453253f590cfe62557733e7173f9a421fff103b00f57d33c4ad28ae53baf"},
    {"dejavu-fonts-ttf-2.37.tar.bz2",
     "fa9ca4d13871dd122f61258a80d01751d603b4d3ee14095d65453b4e846e17d7"},
};

// Minimal JSON subset reader for exactly the generator's shape: nested
// objects, strings (with \" and \\ escapes) and integers. Nothing else in
// the repo feeds this parser.
struct JsonNode {
    bool isObj = false;
    bool isStr = false;
    long long num = 0;
    std::string str;
    std::vector<std::pair<std::string, JsonNode>> members;
    const JsonNode *find(const std::string &key) const {
        for (std::size_t i = 0; i < members.size(); i++)
            if (members[i].first == key) return &members[i].second;
        return nullptr;
    }
};

struct JsonParser {
    const std::string *src;
    std::size_t pos = 0;
    bool bad = false;
    void ws() { // whitespace only (spaces/tabs/CRLF — the fixture is CRLF)
        while (pos < src->size() && ((*src)[pos] == ' ' || (*src)[pos] == '\t' ||
               (*src)[pos] == '\n' || (*src)[pos] == '\r'))
            pos++;
    }
    std::string str_lit() { // at opening quote
        pos++;
        std::string out;
        while (pos < src->size()) {
            char c = (*src)[pos++];
            if (c == '"') return out;
            if (c == '\\') {
                char e = (*src)[pos++];
                if (e == '"') out += '"';
                else if (e == '\\') out += '\\';
                else if (e == 'n') out += '\n';
                else if (e == 'r') out += '\r';
                else if (e == 't') out += '\t';
                else bad = true;
            } else out += c;
        }
        bad = true; return out;
    }
    JsonNode value() {
        JsonNode n;
        ws();
        char c = pos < src->size() ? (*src)[pos] : '\0';
        if (c == '{') {
            pos++; n.isObj = true;
            for (;;) {
                ws();
                if (pos >= src->size()) { bad = true; return n; }
                if ((*src)[pos] == '}') { pos++; return n; }
                std::string k = str_lit();
                ws();
                if (pos >= src->size() || (*src)[pos] != ':') { bad = true; return n; }
                pos++;
                n.members.push_back(std::make_pair(k, value()));
                ws();
                if (pos < src->size() && (*src)[pos] == ',') { pos++; continue; }
                if (pos < src->size() && (*src)[pos] == '}') { pos++; return n; }
                bad = true; return n;
            }
        }
        if (c == '"') { n.isStr = true; n.str = str_lit(); return n; }
        std::size_t start = pos;
        if ((*src)[pos] == '-') pos++;
        while (pos < src->size() && (*src)[pos] >= '0' && (*src)[pos] <= '9') pos++;
        if (pos == start) { bad = true; return n; }
        n.num = strtoll(src->substr(start, pos - start).c_str(), nullptr, 10);
        return n;
    }
};

static bool readFile(const std::string &path, std::string &out) {
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[4096];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}

static std::map<char, int> tableFromJson(const JsonNode *font) {
    std::map<char, int> tbl;
    const JsonNode *t = font ? font->find("table") : nullptr;
    if (!t || !t->isObj) return tbl;
    for (std::size_t i = 0; i < t->members.size(); i++) {
        const std::string &k = t->members[i].first;
        if (k.size() == 1) tbl[k[0]] = (int)t->members[i].second.num;
    }
    return tbl;
}

static textfit::WidthFn tableWidthFn(const std::map<char, int> &tbl) {
    return [&tbl](const std::string &s) {
        int w = 0;
        for (char c : s) {
            std::map<char, int>::const_iterator it = tbl.find(c);
            if (it == tbl.end()) return -1; // outside the pinned metric table
            w += it->second;
        }
        return w;
    };
}

static void test_f1_pinned_ttf_witness(const std::string &fixturesDir) {
    const std::string msg = "network error - connection stalled or lost";
    const std::string br = "[d30,c30,t30,f300,T300,#28]";   // worst realistic perform bracket
    const std::string guard = "[d1,c29,t29,f59,T60,#28]";   // guard-fired boundary token
    const std::string init = "[t/n,#2]";                    // curl_easy_init-failure token (t_356250aa)
    const std::vector<std::tuple<std::string, std::string, std::string>> corpus = {
        {"device screenshot line", "all sort by: date (page: 1/1)  [" + msg + ": Timeout was reached " + br + "]" + HINTS, br},
        {"longest real (64-char tag)", std::string(64, 'x') + " sort by: popular (page: 999/9999)  [" + msg + ": Timeout was reached " + br + "]" + HINTS, br},
        {"multi-word query", "a long multi word search query that the user typed on purpose to stress the header fit sort by: popular (page: 999/9999)  [" + msg + ": Timeout was reached " + br + "]" + HINTS, br},
        {"guard-fired boundary line", "yuri sort by: date (page: 3/50)  [" + msg + ": Timeout was reached " + guard + "]" + HINTS, guard},
        {"init-failure line (t_356250aa)", "all sort by: date (page: 1/1)  [" + msg + ": Unable to initialize CURL " + init + "]" + HINTS, init},
    };
    const std::string fixturePath = fixturesDir + "/ttf_witness.json";
    std::string raw;
    check(readFile(fixturePath, raw), "TTF witness: committed fixture must be readable: " + fixturePath);
    if (!raw.empty()) {
        JsonParser p; p.src = &raw;
        const JsonNode root = p.value();
        check(!p.bad && root.isObj, "TTF witness: fixture must parse as JSON");
    }
    std::map<std::string, std::map<char, int> > tables;
    {
        JsonParser p; p.src = &raw;
        const JsonNode root = p.value();
        if (!p.bad && root.isObj) {
            for (std::size_t wi = 0; wi < 2; wi++) {
                const char *key = PINNED_WITNESS[wi].archive;
                const JsonNode *font = root.find(key);
                std::string ctx = std::string("fixture[") + key + "]";
                check(font != nullptr, "TTF witness: fixture must contain the pinned font " + std::string(key));
                if (!font) continue;
                const JsonNode *sha = font->find("sha256");
                const JsonNode *px = font->find("pixel_size");
                check(sha && sha->isStr && sha->str == PINNED_WITNESS[wi].sha256,
                      "TTF witness: fixture sha256 must match the pin for " + std::string(key));
                check(px && px->num == 40, "TTF witness: fixture pixel_size must be 40 for " + std::string(key));
                tables[key] = tableFromJson(font);
            }
        }
    }
    const std::pair<const char *, const std::map<char, int> *> fonts[] = {
        {PINNED_WITNESS[0].archive, &tables[PINNED_WITNESS[0].archive]},
        {PINNED_WITNESS[1].archive, &tables[PINNED_WITNESS[1].archive]},
    };
    for (std::size_t fi = 0; fi < 2; fi++) {
        const std::string fname = fonts[fi].first;
        const std::map<char, int> &tbl = *fonts[fi].second;
        check(!tbl.empty(), "TTF witness: pinned table must be non-empty from fixture: " + fname);
        const textfit::WidthFn wf = tableWidthFn(tbl);
        bool nondegenerate = false;
        for (std::map<char, int>::const_iterator it = tbl.begin(); it != tbl.end(); ++it)
            if (it->second > 0) nondegenerate = true;
        check(nondegenerate, "TTF witness: pinned advance table must be non-degenerate (" + fname + ")");
        for (std::size_t ci = 0; ci < corpus.size(); ci++) {
            const std::string &name_ = std::get<0>(corpus[ci]);
            const std::string &line = std::get<1>(corpus[ci]);
            const std::string &token = std::get<2>(corpus[ci]);
            const std::string ctx = name_ + " @pinned-" + fname;
            // pinned tables cover printable ASCII fully (mirrors tool output)
            bool covered = true;
            for (char c : line)
                if (c != '\n' && tbl.find(c) == tbl.end()) covered = false;
            check(covered, "TTF witness: corpus fully covered by pinned table: " + ctx);
            const int tok_px = wf(token);
            const int line_px = wf(line);
            check(tok_px > 0 && line_px > 0, "TTF witness: measurements must be non-zero (non-vacuous): " + ctx);
            check(tok_px <= textfit::HEADER_BAND_WIDTH, "TTF witness: token must measure <= the 1000 px band: " + ctx);
            check(line_px > textfit::HEADER_BAND_WIDTH, "TTF witness: composed line must measure OVER the band (survival branch engaged): " + ctx);
            const std::string out = textfit::fitLineWithProtected(line, textfit::HEADER_BAND_WIDTH, wf);
            check((int)wf(out) <= textfit::HEADER_BAND_WIDTH, "TTF witness: fitted output must fit the band: " + ctx);
            check(out.find(token) != std::string::npos, "TTF witness: exact fitted output must retain the whole token: " + ctx);
            std::printf("[TTF witness/%s] %s: token %d px <= 1000, line %d px -> fitted %zu chars, token retained\n",
                        fname.c_str(), ctx.c_str(), tok_px, line_px, out.size());
        }
    }
}

int main(int argc, char **argv) {
    test_constants();
    test_band_geometry();
    test_property_sweep();
    test_longest_error_status();
    test_device_fragment_family();
    test_no_over_truncation();
    test_degenerate_edges();
    test_f1_composed_survival();
    test_f1_pinned_ttf_witness(argc > 1 ? argv[1] : "tests/fixtures");
    std::printf("text fit: %d checks, %d failures\n", checks, failures);
    if (failures == 0) {
        std::printf("ALL PASS\n");
        return 0;
    }
    std::printf("FAILURES: %d\n", failures);
    return 1;
}
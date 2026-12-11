#pragma once

// Pure, host-unit-testable text-fit logic for the header/status line
// (E2, card t_799bba28) — the exact code that ships on the Switch.
//
// Device report (owner, v1.3.1, screenshots zfCB/bN9E/JrSG): the centered
// header TextBlock texture is unbounded. Long strings — the ERROR/EMPTY
// status line with its bounded detail, long search queries, long tag names —
// were clipped MID-WORD at both screen edges, and their left end ran behind
// the top-left logo ('...anal sort by: date (page: 1) loading...').
//
// Fix: every header/status line is fitted to HEADER_BAND_WIDTH before it is
// handed to the TextBlock. A horizontally centered text of width <= band has
// its left edge at (SURFACE_WIDTH - width)/2 >= LOGO_RIGHT + LOGO_GAP and its
// right edge symmetric inside the surface, so it can never clip at a screen
// edge and never reaches behind the logo. When the line does not fit, the
// cut happens at a WORD boundary (never mid-word) and an ellipsis marks the
// truncation.
//
// The device passes the REAL font metrics (pu::ui::render::GetTextWidth, the
// same TTF measurement the renderer uses) as the width callback, so the fit
// is exact on-device. tests/text_fit_test.cpp proves the guarantees on the
// host with conservative per-char width models (the same over-estimation
// family as tests/test_dialog_layout.cpp) over the longest real strings.
//
// No libnx/SDL/Plutonium dependency — plain <string>/<functional> only.

#include <functional>
#include <string>

namespace textfit {

    // ------------------------------------------------------------------
    // Header-band geometry (mirrors the device constants)
    // ------------------------------------------------------------------
    // The logo Image in source/ui/MainLayout.cpp and source/ui/DetailLayout.cpp
    // sits at x=LOGO_X and is scaled to LOGO_WIDTH px wide (right edge
    // LOGO_RIGHT); the header TextBlock is horizontally centered inside the
    // SURFACE_WIDTH-wide layout (pu::ui::render::BaseScreenWidth).
    constexpr int SURFACE_WIDTH = 1280;
    constexpr int LOGO_X = 14;
    constexpr int LOGO_WIDTH = 111;
    constexpr int LOGO_GAP = 15;                    // min px between logo and text
    constexpr int LOGO_RIGHT = LOGO_X + LOGO_WIDTH; // 125

    // A centered text of width <= HEADER_BAND_WIDTH satisfies
    //   left  = (SURFACE_WIDTH - width) / 2  >=  LOGO_RIGHT + LOGO_GAP
    //   right = left + width                 <=  SURFACE_WIDTH - LOGO_RIGHT - LOGO_GAP
    // (integer division only rounds the left edge UP, so both bounds hold).
    constexpr int HEADER_BAND_WIDTH = SURFACE_WIDTH - 2 * (LOGO_RIGHT + LOGO_GAP); // 1000

    // Truncation marker appended to fitted lines.
    constexpr const char *ELLIPSIS = "...";

    // ------------------------------------------------------------------
    // The fit
    // ------------------------------------------------------------------
    // Pixels the string occupies in the target font. On-device this is the
    // real TTF measurement; host proofs feed conservative per-char models.
    // ANY width function is accepted: every returned string is width-checked
    // before it is returned, so the guarantees hold even for non-monotone
    // width functions (a monotone one — the realistic case — additionally
    // keeps the longest text that fits).
    using WidthFn = std::function<int(const std::string &)>;

    // Fit `line` into `available_px` pixels. Guarantees (all proved in
    // tests/text_fit_test.cpp):
    //  G1 width: result == line (only when width_of(line) <= available_px),
    //     else width_of(result) <= available_px — unconditionally.
    //  G2 word-safe: result == line, or result == <prefix of line ending at a
    //     word boundary (space)> + ELLIPSIS — the cut is never mid-word.
    //     (Degenerate single-token fallback: the longest CHARACTER prefix +
    //     ELLIPSIS that fits; only reachable when no whole word fits.)
    //  G3 degenerate floor: result == "" only when width_of(ELLIPSIS) >
    //     available_px (not even the marker fits — drawing nothing clips
    //     nothing). The real band (1000 px) always fits the marker.
    inline std::string fitLineToWidth(const std::string &line, int available_px, const WidthFn &width_of) {
        if (available_px < 0) {
            available_px = 0;
        }
        if (width_of(line) <= available_px) {
            return line; // G1: fits as-is
        }
        const std::string ellipsis(ELLIPSIS);
        // Word-boundary pass: try the prefixes that end at each space from
        // the right; the first one that fits keeps the most text. search_end
        // only moves left, so this terminates in at most line.size() steps.
        std::size_t search_end = line.size();
        while (search_end > 0) {
            const std::size_t sp = line.rfind(' ', search_end - 1);
            if (sp == std::string::npos) {
                break; // no space left — degenerate single-token fallback below
            }
            std::string prefix = line.substr(0, sp);
            // Trailing spaces before the marker are noise, not content.
            std::size_t end = prefix.size();
            while ((end > 0) && (prefix[end - 1] == ' ')) {
                end--;
            }
            prefix.resize(end);
            const std::string candidate = prefix + ellipsis;
            if (width_of(candidate) <= available_px) {
                return candidate; // G1 (checked) + G2 (cut at a space)
            }
            search_end = sp; // next boundary strictly left of this one
        }
        // Character fallback (degenerate: no whole word + ELLIPSIS fits,
        // e.g. a single token wider than the whole band). Linear scan from
        // the longest prefix down; every candidate is width-checked, so
        // correctness does not depend on monotonicity.
        for (std::size_t k = line.size(); k-- > 0;) {
            std::string prefix = line.substr(0, k);
            std::size_t end = prefix.size();
            while ((end > 0) && (prefix[end - 1] == ' ')) {
                end--;
            }
            prefix.resize(end);
            if (width_of(prefix + ellipsis) <= available_px) {
                return prefix + ellipsis; // G1 (checked); G2 degenerate branch
            }
        }
        // Not even ELLIPSIS alone fits: draw nothing rather than clip (G3).
        return std::string();
    }

    // ------------------------------------------------------------------
    // F1 (t_8ab9a1fa): diagnostic-survival fit
    // ------------------------------------------------------------------
    // Device truth (v1.3.2 hardware): the composed ERROR line (header +
    // '  [' + message + ': ' + detail + ']' + hints) is longer than the
    // band, and the plain fit cut it at a word boundary BEFORE the E1
    // phase-timing bracket could display - the one diagnostic that pins
    // which transport phase failed. Diagnostic survival now beats
    // decoration: the bracket must survive on-device.
    //
    // A protected token is an ATOMIC bracketed span with NO internal
    // spaces - the compact phase bracket swurl appends to transportError
    // (single-token since this card). Bracketed prose with spaces
    // ('[no results]', the message bracket) is decoration, never picked.
    inline std::string findProtectedToken(const std::string &line) {
        for (std::size_t lb = line.find('['); lb != std::string::npos; lb = line.find('[', lb + 1)) {
            const std::size_t rb = line.find(']', lb + 1);
            if (rb == std::string::npos) break;
            if (lb + 1 >= rb) continue;                  // empty bracket
            if (line.find(' ', lb + 1) < rb) continue;   // spaces inside: decoration
            return line.substr(lb, rb - lb + 1);         // atomic token
        }
        return std::string();
    }

    // Fit `line` into `available_px` with the token protected. Guarantee
    // (UNCONDITIONAL, any width function): whenever width_of(token) <=
    // available_px, the returned string contains `token` WHOLE - when the
    // whole line fits that is trivially true (identity); when it does not,
    // the token is placed first and the decoration is fitted behind it
    // with the plain word-boundary rules (G1/G2/G3 inherited). If even
    // the token alone does not fit, the plain fit runs (survival cannot
    // be promised for a token wider than the whole band). No protected
    // token => exactly fitLineToWidth (E2 behavior byte-identical).
    inline std::string fitLineWithProtected(const std::string &line, int available_px, const WidthFn &width_of) {
        const std::string token = findProtectedToken(line);
        if (token.empty()) {
            return fitLineToWidth(line, available_px, width_of);
        }
        if (available_px < 0) {
            available_px = 0;
        }
        if (width_of(line) <= available_px) {
            return line; // whole line fits: identity, order untouched
        }
        if (width_of(token) > available_px) {
            return fitLineToWidth(line, available_px, width_of);
        }
        // survival branch: token first, decoration behind.
        std::string rest = line;
        rest.erase(line.find(token), token.size());
        const std::string sep(" ");
        const int token_px = width_of(token + sep);
        if (token_px > available_px) {
            return token; // no room for the separator under this width fn
        }
        const std::string decorated = fitLineToWidth(rest, available_px - token_px, width_of);
        if (decorated.empty()) {
            return token;
        }
        const std::string out = token + sep + decorated;
        if (width_of(out) <= available_px) {
            return out;
        }
        return token; // non-monotone width fn: drop the decoration, keep the diagnostic
    }

} // namespace textfit

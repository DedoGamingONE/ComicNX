# ComicNX v2.1.0 feature design (H0)

Status: SCAFFOLD. Committed by card t_97346262 on branch t_fe0c2c3b, based
on 350910b (H0: pinned OFL icon-font subsets + real-bridge audit harness)
which sits on master 350b3b63 = tag v1.3.3. Sections marked PENDING await
researcher input: t_6cad7efa (icon font audit), t_db377ad5 (themes, rows,
hints, status), t_435aace6 (credits trigger + SD asset manifest). The
consolidation pass is t_ace4e475; publication is t_ef4d6a30. Parent card:
t_fe0c2c3b.

Conventions inherited from docs/feature_design_v2.md (G0 spec): no em dashes
in committed content or commit messages; spec-first (this document must not
contradict sections 0-5 of the G0 doc); commit early before long renderer
runs.

## 0. Baseline and G-wave spec refs

Canonical repo: github.com/DedoGamingONE/ComicNX (verified via git remote -v
before this scaffold was written).

### 0.1 v2.0.0 baseline

No v2.0.0 tag exists yet at scaffold time: the newest remote tag is v1.3.3
(350b3b63a22bc6fa5acaa46d60b9c263b837e311), which is also the tip of
origin/master. The v2.0.0 baseline is therefore the G-wave stack built on
that master, and the integrator card t_e66a64c6 (G-integrate: merge approved
branches, suite on combined tree, tag v2.0.0) creates the tag. v2.1.0 builds
on the G-wave specs, it does not fork them (rule from parent card
t_fe0c2c3b).

### 0.2 G-wave refs

| card | branch | SHA at scaffold time | scope |
|---|---|---|---|
| G0 design spec | t_5949d7b3 | 91332d74732e05a5dfe1e958bccc95cceaa5e4d8 | docs/feature_design_v2.md, shared schema source for v2.0.0 |
| G1 persistence + read history | t_0e256f48 | running, no remote branch yet | shared SD persistence layer |
| G2 saved searches | t_cc2c8dc8 | todo | saved searches on the storage layer |
| G3 thumbnails | t_50b5ae3b | 0cb4b8d2aedf93d54f88fbd52e0fc82a55c26aa0 | e-hentai list-view thumbnails |
| G4 hide-AI-generated | t_509ca024 | da72d32414c2444e80a7a95ac80388bd86bfa04d | options-dialog toggle |
| G5 full-gallery download | t_41a1cfee | b23d712678d394f12c2ba6f92a06e14e15bc0953 | download manager + My Downloads |

### 0.3 Storage spec refs (v2.1.0 builds on these)

- G0 section 0 (shared conventions): storage root sdmc:/switch/ComicNX/,
  vendored rapidjson, seam discipline (site-specific behavior behind
  site::ISiteAdapter, pure logic host-tested under tests/), pacing rules.
- G0 section 1 (persistence layer and shared JSON schema): 1.1 module shape
  (include/persist.hpp + source/persist.cpp + tests/persist_test.cpp, single
  writer persist::commit), 1.2 files and envelope (history.json for G1,
  searches.json for G2, settings.json for G4, downloads.json for G5; shared
  envelope {"schema": 1, "items": [...]}; corruption policy; caps; commit
  policy), 1.3 record shapes.
- G0 section 4 (full-gallery download manager, G5): download manifest and
  scheduler storage rules that the offline and My Downloads surfaces depend
  on.

### 0.4 Thumbnail spec refs (v2.1.0 builds on these)

- G0 section 2 (thumbnail pipeline): unifies the e-hentai list view with the
  nhentai cover-grid path. Eligibility helper
  resolveListThumbEligibility(const model::comic&), async fetch path
  unchanged (cache probe, miss enqueues netq IMG_RESOLVE, paced download),
  shared cache slots comics/<site>/<id>/1t.<ext> plus cover.<ext>, text-only
  graceful fallback (the D1 guard), detail cover priority order unchanged.
- G3 implementation on t_50b5ae3b: include/thumb_policy.hpp,
  source/thumb_policy.cpp, tests/thumb_policy_test.cpp, and the RichMenu gate
  change in source/ui/plutonium/elm_DetailedMenu.cpp.

## 1. Icons and button glyphs

Scope (parent card t_fe0c2c3b):

- Icon font selection with license audit. OFL subset preferred. Must render
  on the console renderer at the sizes used by row badges, button glyphs and
  the status bar. Measured through the existing tests/host_bridge
  real-renderer harness, no side tables.
- Real Switch button glyphs in the bottom hint bar. That bar is plain text
  today: AddHintBar in source/ui/HintBar.cpp renders strings such as
  "R/X: read  L: read from end  A: tag search  B: back".

Current state:

- H0 commit 350910b on this branch pins candidate OFL subsets:
  tests/fixtures/fonts/cni-button-font.ttf and cni-ui-icons.otf, with
  licenses tests/fixtures/fonts/LICENSE-Font-Awesome.txt and
  LICENSE-PromptFont.txt, plus the audit harness
  tests/h0_font_audit_test.cpp (measurements follow).

PENDING:

- Final icon font choice plus completed license audit (t_6cad7efa, blocked
  at scaffold time). DONE 2026-12-12, see Appendix A.
- Glyph inventory: Switch button set, row badges (site, language, offline,
  AI), status icons. DONE (locked inventory Appendix A.4; per-badge final
  picks remain with t_db377ad5).
- Real-bridge measurement results at the required sizes (harness output).
  DONE, Appendix A.5 plus committed evidence.
- Hint-bar glyph mapping table (A, B, X, Y, L, R, ZL, ZR, plus, minus, HOME,
  and any capture-style combos the UI needs). DONE, Appendix A.4.1a;
  L3/R3 subset extension stays open for t_ace4e475.

## 2. Themes

Scope: theme palette system, dark default plus light plus accent, covering
list, reader, options dialog and status bar.

PENDING:

- Palette token set and per-surface mapping (t_db377ad5, running at scaffold
  time).
- Persistence hook for the selected theme: must flow through the G0 section
  1 envelope. settings.json is the G4 toggles store, so whether the theme
  key extends settings.json or lands in a new store file is an open decision.
  Do not fork the layer.
- Interaction with the explicit-content variant (section 5) and the G4
  hide-AI state.
- Theme-aware thumbnail placeholder and tint policy: PENDING. Record the
  decision either way.

## 3. Unified rows

Scope: unified row and card design across both sites (nhentai and e-hentai)
using the G3 thumbnail pipeline plus icon-font badges (site, language,
offline, AI).

Refs: G0 section 2, thumb_policy on t_50b5ae3b, RichMenu
(source/ui/plutonium/elm_DetailedMenu.cpp).

PENDING:

- Row layout spec with badge slots and sizes (t_db377ad5).
- Badge glyph mapping to the font selected in section 1.
- AI badge semantics aligned with the G4 toggle state (settings.json).
- Offline badge tied to the G5 downloads.json state and the My Downloads
  surface.
- Whether unified rows extend to the detail view or stay list-only.

## 4. Status

Scope: formal status bar carrying network state, queue depth and cache
state. Verbose phase timings behind a setting.

Refs: E1 phase-timing diagnostics (bounded transport), the G5 download queue
(netq), the existing text-fit work (tests/text_fit_bridge_test.cpp, E2
header and status fit).

PENDING:

- Status bar layout, contents and priority (t_db377ad5).
- Setting name and default for verbose phase timings (settings.json store).
- Source of truth for network state given per-adapter pacing (G0 section 0).
- Queue-depth display for both the IMG_RESOLVE path and the download
  manager.

## 5. Hidden credits and assets

Scope (easter-egg mechanism, parent card):

- Hidden credits page with a documented trigger (t_435aace6, running at
  scaffold time).
- Asset manifest loaded from the SD assets folder if present, with
  repo-embedded fallback limited to owner-owned brand art.

Owner-owned assets (may commit):

- Studio Shigeki Promotional_Art_01.png (hidden splash, title-card
  composition)
- Zelda_AFK-nude_3840x2160.png (explicit variant)
- feature_02.png (backgroundless watermark)
- Patreon_banner.png (credits strip)

Third-party collection assets (SD folder only unless the owner rules
otherwise):

- "sono tiger pat" (anal-filter badge, reads cute at a glance, that is the
  point)
- "pokemon cam pat" (hidden reveal)

PENDING:

- Trigger definition and documentation (t_435aace6).
- Manifest schema and SD folder path. Candidate: under the G0 section 0
  storage root sdmc:/switch/ComicNX/ so nothing new is written outside the
  root. Decision pending.
- Fallback policy and license notes for third-party art (SD-only rule).

## 6. Pending decision register

Every decision below is PENDING at scaffold time.

| # | decision | owner card |
|---|---|---|
| 1 | icon font selection and license audit | t_6cad7efa |
| 2 | glyph inventory and hint-bar mapping | t_6cad7efa / t_db377ad5 |
| 3 | theme palette tokens and surface mapping | t_db377ad5 |
| 4 | theme persistence store shape | t_db377ad5 (constrained by G0 section 1) |
| 5 | unified row layout and badge set | t_db377ad5 |
| 6 | status bar layout and verbose-timing setting | t_db377ad5 |
| 7 | credits trigger and asset manifest schema | t_435aace6 |
| 8 | SD assets folder path and fallback policy | t_435aace6 |

DECIDED since scaffold (t_6cad7efa): row 1, and the font side of row 2
(inventory A.4 plus the hint-bar mapping table A.4.1); row-layout
assignments under row 2 remain with t_db377ad5.

## Appendix A. Icon-font audit and real-bridge measurements (t_6cad7efa)

Audit complete 2026-12-12 on this branch. fontTools used ONLY as the
semantic cmap/name precheck (selection step, evidence A.7); every
measurement below went through the real renderer metric bridge, no side
tables.

### A.0 Decision

- Button glyphs (bottom hint bar, real Switch button symbols):
  promptfont v1.10 (SIL OFL 1.1, upstream declares no RFN; family renamed
  ComicNX Button Font as a belt-and-braces rename), subset committed as
  tests/fixtures/fonts/cni-button-font.ttf, 17 pinned codepoints (A.4.1).
- UI badges (site, language, offline, AI, status): Font Awesome 6 Free
  6.7.2 (font binaries SIL OFL 1.1 with RFN "Font Awesome" -> renamed
  ComicNX UI Icons per the OFL Modified-Version clause; the SVG/JS packs
  are CC BY 4.0 but only font binaries are used), subset committed as
  tests/fixtures/fonts/cni-ui-icons.otf, 27 pinned codepoints (A.4.2).
- Both subsets render every pinned glyph through the real bridge at the
  two UI tiers, 27 px (Small, used by the hint bar) and 37 px
  (MediumLarge, used by buttons/toggles), per
  Plutonium/Plutonium/include/pu/ui/ui_Types.hpp DefaultFontSizes
  {27, 30, 37, 45}. 457 checks green, no glyph measures empty, no
  .notdef fallback (A.5). One clipping caveat (A.6).
- Candidates rejected: MDI / Material Symbols (Apache-2.0), Bootstrap
  Icons (MIT), Phosphor (MIT), Lucide (ISC), Game Icons (CC0): none is
  OFL (the preferred license class here), none carries a per-button
  Nintendo Switch glyph set. Desk review; fontTools verification ran on
  the two selected fonts only.

### A.1 Rights and obligations (both selected fonts, SIL OFL 1.1)

Permitted: use, private study, copying, modification (subsetting is a
Modified Version), merging, embedding, redistribution, sale bundled with
software. Obligations honoured by this repo: (1) Modified Versions stay
under the OFL; (2) no Reserved Font Name used as a Modified Version's
name: FA's RFN "Font Awesome" -> family/fullname/PS renamed (A.3);
promptfont declares no RFN so its rename is precautionary; the retained
upstream unique-identifier/version strings are provenance fields, not
family names; (3) no standalone sale of the font; (4) the license text
accompanies every distribution: LICENSE-PromptFont.txt and
LICENSE-Font-Awesome.txt sit with the fixtures, byte-identical to
upstream, and upstream originals are committed under
tests/fixtures/fonts/upstream/. Credits obligations feeding section 5:
promptfont requires the line 'PromptFont by Yukari "Shinmera" Hafner,
available at https://shinmera.com/promptfont' (font based on Xolonium by
Severin Meyer; both copyright lines are in its committed license); Font
Awesome asks for attribution to https://fontawesome.com/license/free.
Both lines belong on the section 5 credits page.

### A.2 Pins (authoritative)

| file | upstream (committed under tests/fixtures/fonts/upstream/) | upstream sha256 | committed sha256 |
|---|---|---|---|
| tests/fixtures/fonts/cni-button-font.ttf | PromptFont-1.10/promptfont.ttf | 742889883800bac0b4540113b42e65df72057dcddda204a6400d86f3b7745ed2 | 0f33305d97787f14e701b01748cfaa95ea9dd03f42d81d9f474be3b1f8a18967 |
| tests/fixtures/fonts/cni-ui-icons.otf | fontawesome-free-6.7.2-desktop/otfs/Font Awesome 6 Free-Solid-900.otf | d247dd2e4fb1d4b48c8b9af075037227f5441238e20320e0f222c093a107611c | ba24b61a4da6d3f84cab09829025c9a8b3135a3e3cd1de1b81c2534e79fec79a |

The cni-ui-icons.otf committed here was regenerated from the pinned
upstream at the finalized inventory (gear U+2699 added; the prior pinned
binary 52c1956a... lacked it). tools/h0_font_subset.py reproduces the
pipeline (fontTools 4.69.1 default subset options + nameID 1/4/6 rewrite,
platform 3/1/0x409) but is NOT byte-deterministic across runs on this
machine; the provenance chain is upstream sha pin -> semantic subset check
(cmap exactly equals the pinned set, names per A.1) -> committed bytes
frozen by the sha256 pin. Do not re-run the tool over committed fixtures
without refreshing the pins in tests/h0_font_audit_test.cpp.

### A.3 Bridge

tests/h0_font_audit_test.cpp on the established mirror-registry approach
(tests/text_fit_bridge_test.cpp precedent): real Plutonium
pu::ttf::Font AddFont/FindValidFontFor, its vendored sdl2_CustomTtf.c
layer, pinned vendored SDL2 2.28.5 (sha256
332cb37d0be20cb9541739c61f79bae5a477427d79ae85e352089afdaf6666e4) and
FreeType 2.13.3 (sha256
05503506666d427c74daeb85d5ac7bb353acba5f76956395995311a9c6f063289).
Per pinned codepoint the suite requires: real-chain lookup non-zero,
TTF_GlyphMetrics success, non-empty ink box, non-zero TTF_SizeUTF8
extent, and width distinct from the measured .notdef fallback (a real
glyph may coincidentally share the .notdef advance, so equality is noted,
not failed). Build: bash tests/host_bridge/build_bridge.sh OUT
tests/h0_font_audit_test.cpp; run through bash tests/run_host_tests.sh.

### A.4 Glyph inventory (pinned codepoints)

Roles for the button font from upstream pf/glyphs.json; roles for the
badge font are the intended ComicNX assignments (final per-badge choice
belongs to t_db377ad5; the inventory is locked here).

#### A.4.1 cni-button-font.ttf (17)

| cp | upstream name | tags | ComicNX role |
|---|---|---|---|
| U+21D3 | Button A | button,xbox,a | hint bar A |
| U+21D2 | Button B | button,xbox,b | hint bar B |
| U+21D0 | Button X | button,xbox,x | hint bar X |
| U+21D1 | Button Y | button,xbox,y | hint bar Y |
| U+21CE | Dpad | generic,dpad | dpad cross |
| U+219F | Dpad Up | generic,dpad,move-u | dpad up |
| U+21A1 | Dpad Down | generic,dpad,move-d | dpad down |
| U+219E | Dpad Left | generic,dpad,move-l | dpad left |
| U+21A0 | Dpad Right | generic,dpad,move-r | dpad right |
| U+219C | Left Shoulder (L) | button,nintendo,l1,wide-alternate | hint bar L |
| U+219D | Right Shoulder (R) | button,nintendo,r1,wide-alternate | hint bar R |
| U+219A | Left Trigger (ZL) | trigger,nintendo,l2 | hint bar ZL |
| U+219B | Right Trigger (ZR) | trigger,nintendo,r2 | hint bar ZR |
| U+21FD | Minus | button,nintendo,minus,switch | hint bar minus |
| U+21FE | Plus | button,nintendo,plus,switch | hint bar plus |
| U+21F9 | Home/Menu | button,generic,home,menu,wide-alternate | hint bar HOME |
| U+21FA | Share/Capture/View | button,xbox,share,capture,view | capture-style combos |

The lettered glyphs draw their letters (not positions), so they are
correct for Switch even where upstream tags them xbox-layout; the
nintendo/switch-tagged entries are the Switch-accurate ones. U+21FA is a
cross-console share glyph: promptfont has no Switch-specific capture
icon; if one is required it must come from elsewhere.

#### A.4.1a Hint-bar glyph mapping (section 1 requirement)

A->U+21D3, B->U+21D2, X->U+21D0, Y->U+21D1, L->U+219C, R->U+219D,
ZL->U+219A, ZR->U+219B, minus->U+21FD, plus->U+21FE, HOME->U+21F9,
capture-style->U+21FA, dpad->U+21CE (cross) or U+219F/U+21A1/U+219E/U+21A0
(directions). OPEN for t_ace4e475: t_435aace6's credits trigger is a
silent L3+R3 hold, so no displayed glyph is needed today; if the hint bar
ever shows it, U+21BA (l3) and U+21BB (r3) (plus generic U+21B8) exist
upstream and would join this subset with a pin refresh.

#### A.4.2 cni-ui-icons.otf (27)

| cp | upstream glyph | ComicNX role |
|---|---|---|
| U+F0AC | globe | site badge (e-hentai) |
| U+F518 | book-open | site badge alt / library |
| U+F1AB | language | language badge |
| U+F544 | robot | AI badge |
| U+F0A0 | hard-drive | offline/local |
| U+F0ED | cloud-arrow-down | offline (downloaded) |
| U+F019 | download | download |
| U+F0CA | list-ul | list |
| U+F3FD | gauge-high | status perf (see A.6 caveat) |
| U+F252 | hourglass-half | queue busy |
| U+F1C0 | database | cache |
| U+F07C | folder-open | SD/storage |
| U+F1EB | wifi | network |
| U+E069 | plane-slash | offline (airplane) |
| U+F127 | link-slash | network down |
| U+F012 | signal | signal strength |
| U+F06E | eye | visible |
| U+F070 | eye-slash | hidden |
| U+F0B0 | filter | filter |
| U+F058 | circle-check | ok |
| U+F06A | circle-exclamation | warn |
| U+F057 | circle-xmark | error |
| U+F05E | ban | blocked (see A.6 caveat) |
| U+2B50 | star | favorite |
| U+F02E | bookmark | saved |
| U+2699 | gear | settings |
| U+E2CA | wand-magic-sparkles | AI alt (explicit-variant easter egg, t_435aace6 SD slot badge_anal_filter is an SD asset, not this font) |

### A.5 Measurements through the real bridge

Baseline pairs reported by the bridge (TTF_FontAscent / TTF_FontDescent /
TTF_FontLineSkip) and the measured .notdef reference:

| font | size | ascent | descent | lineskip | .notdef width |
|---|---|---|---|---|---|
| cni-button-font.ttf | 27 | 26 | -7 | 33 | 10 px |
| cni-button-font.ttf | 37 | 35 | -9 | 45 | 13 px |
| cni-ui-icons.otf | 27 | 24 | -3 | 27 | 20 px |
| cni-ui-icons.otf | 37 | 33 | -4 | 37 | 28 px |

All 17 + 27 pinned codepoints pass real-chain coverage and measure
non-empty ink at both sizes with widths clearly above the .notdef
reference (no fallback rendering). Full per-glyph table (size, ink
bounds minx/maxx/miny/maxy, advance, per codepoint per size) is in
docs/evidence/t_6cad7efa/real_bridge_measurements.txt; suite result
457 checks, 0 failures.

### A.6 Clipping and legibility findings

- Button font: every pinned glyph's ink fits within the ascent/descent
  box at both sizes. At 37 px U+219E starts 1 px left of the pen origin
  and U+21A0 ends 1 px past the advance: kerning-level only for
  single-glyph badges, relevant if adjacent glyphs run together in
  composed hint strings.
- Badge font: the font's reported descent line is shallower than the ink
  of most glyphs (ink sits 1-2 px below the descent line; single-glyph
  blits keep it, see per-size cells), except U+F3FD (gauge-high) and
  U+F05E (ban) whose ink boxes exceed the reported cells by 1 px at
  27 px and 2 px at 37 px (maxy exceeds the ascent line): in a
  height-tight cell those extreme rows can drop. Recommend 2 px vertical
  padding for badge slots using these two glyphs, or a device eyeball
  pass before shipping them tight.
- Smallest ink at 27 px: U+F252 hourglass-half and U+F02E bookmark
  (21 px wide, 28 px cell). Legible but thin-featured at badge size;
  noted for the row-layout design (t_db377ad5).
- No pinned glyph failed through the bridge at either size; no untested
  pinned case remains.

### A.7 Repeatable commands

    # semantic precheck, selection step only (fontTools 4.69.1)
    <python-with-fontTools> tools/h0_font_subset.py
    # full host suites incl. this audit through the real bridge
    # (needs cmake+ninja+pkg-config and the pinned vendored builds in .bridge_vendor)
    bash tests/run_host_tests.sh

### A.8 Evidence (committed)

- docs/evidence/t_6cad7efa/run_host_tests_full.txt : full suite run on
  this machine, all suites green (pctl, dialog 266, text-fit 1586,
  site_eh 533, bridge witness 108, h0 audit 457).
- docs/evidence/t_6cad7efa/real_bridge_measurements.txt : audit-suite
  output section plus the box-model clip analysis.
- docs/evidence/t_6cad7efa/fonttools_cmap_precheck.txt : the fontTools
  semantic precheck (pins, cmap == pinned sets, name tables, .notdef
  absence, upstream roles).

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
  at scaffold time).
- Glyph inventory: Switch button set, row badges (site, language, offline,
  AI), status icons.
- Real-bridge measurement results at the required sizes (harness output).
- Hint-bar glyph mapping table (A, B, X, Y, L, R, ZL, ZR, plus, minus, HOME,
  and any capture-style combos the UI needs).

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

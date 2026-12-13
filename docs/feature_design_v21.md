# ComicNX v2.1.0 feature design (H0)

Status: CONSOLIDATED SPEC. Committed by consolidation card t_ace4e475 on
branch t_fe0c2c3b. This single document incorporates all upstream design
inputs for the v2.1.0 polish wave:

- the scaffold (t_97346262, commit 20115bd) that defined the scope and the
  G-wave ref rails;
- the icon-font audit and real-bridge measurements (t_6cad7efa, commit
  b88de8b), recorded in Appendix A plus docs/evidence/t_6cad7efa/;
- the visual design spec for themes, unified rows, hint bar and status bar
  (t_db377ad5, commit 0333366, source doc
  docs/feature_design_v21_themes_rows_hints_status.md, kept on the branch
  as provenance);
- the hidden credits page and SD asset manifest design (t_435aace6,
  workspace file design_t435aace6_credits_and_sd_assets.md plus card
  comment #66; that card committed nothing).

It is built on 350910b (H0: pinned OFL icon-font subsets + real-bridge
audit harness), which sits on master 350b3b63 = tag v1.3.3. Every scope
decision is now DECIDED (section 6). Requirements the committed evidence
does not yet close are listed as explicit open items and acceptance
blockers (section 7); nothing unsupported is claimed as passed.
Publication card: t_ef4d6a30. Parent card: t_fe0c2c3b.

Gates checked before this consolidation (per card body):
- explicit model/provider override present on card t_ace4e475
  (model_override qwen4-35b-uncen, provider_override litellm);
- verified ComicNX worktree: github.com/DedoGamingONE/ComicNX, branch
  t_fe0c2c3b at b88de8b, containing the parent commits 350910b, 20115bd,
  0333366; master 350b3b63 untouched;
- nothing pushed by this card.

Conventions inherited from docs/feature_design_v2.md (G0 spec): no em
dashes in committed content or commit messages; spec-first (this document
must not contradict sections 0-5 of the G0 doc); storage and thumbnail
mechanisms are REFERENCED, never re-defined; commit early before long
renderer runs.

### Scope coverage (parent card t_fe0c2c3b, six areas)

| # | scope area (parent card wording, compressed) | decided in |
|---|---|---|
| 1 | icon font selection with license audit; console-renderer measured via the tests/host_bridge real-renderer harness, no side tables | section 1.1 + Appendix A |
| 2 | theme palette system (dark default, light, accent) covering list, reader, options dialog, status bar | section 2 |
| 3 | unified row/card design across both sites using the G3 thumbnail pipeline + icon-font badges (site, language, offline, AI) | section 3 |
| 4 | real Switch button glyphs in the bottom hint bar | section 1.2 + A.4.1a |
| 5 | formal status bar (network state, queue depth, cache state; verbose phase timings behind a setting) | section 4 |
| 6 | easter-egg mechanism: hidden credits page with documented trigger + asset manifest loaded from the SD assets folder if present, repo-embedded fallback limited to owner-owned brand art | section 5 |

## 0. Baseline and G-wave spec refs

Canonical repo: github.com/DedoGamingONE/ComicNX (git remote -v verified
before the scaffold was written; re-verified by this consolidation pass).

### 0.1 v2.0.0 baseline

No v2.0.0 tag exists yet: the newest remote tag is v1.3.3
(350b3b63a22bc6fa5acaa46d60b9c263b837e311), which is also the tip of
origin/master (ls-remote read-back by this consolidation pass,
2026-12-12). The v2.0.0 baseline is therefore the G-wave stack built on
that master, and the integrator card t_e66a64c6 (G-integrate: merge
approved branches, suite on combined tree, tag v2.0.0) creates the tag.
v2.1.0 builds on the G-wave specs, it does not fork them (rule from parent
card t_fe0c2c3b).

### 0.2 G-wave refs

| card | branch | SHA | state at consolidation time | scope |
|---|---|---|---|---|
| G0 design spec | t_5949d7b3 | 91332d74732e05a5dfe1e958bccc95cceaa5e4d8 | pushed, ls-remote verified | docs/feature_design_v2.md, shared schema source for v2.0.0 |
| G1 persistence + read history | t_0e256f48 | 7a450c87a324ea8d4849009b00d963ef2ee941cd | pushed, ls-remote verified | shared SD persistence layer |
| G2 saved searches | t_cc2c8dc8 | none | todo (child of G1, not started) | saved searches on the storage layer |
| G3 thumbnails | t_50b5ae3b | 0cb4b8d2aedf93d54f88fbd52e0fc82a55c26aa0 | pushed, ls-remote verified | e-hentai list-view thumbnails |
| G4 hide-AI-generated | t_509ca024 | da72d32414c2444e80a7a95ac80388bd86bfa04d | pushed, ls-remote verified | options-dialog toggle |
| G5 full-gallery download | t_41a1cfee | b23d712678d394f12c2ba6f92a06e14e15bc0953 | pushed, ls-remote verified | download manager + My Downloads |

The five pushed SHAs above were re-read from the remote with git ls-remote
origin during this consolidation pass and match the values recorded on the
source cards. The G1 tip 7a450c8 is the G1 card handoff value (three commits
off G0 91332d7: a0bfc9f storage layer, db78d57 history store, 7a450c8 history
UI); G2 had no remote branch at consolidation time (todo, child of G1).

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
  on; the P3b segment in section 4 reads the G5 pending count, capped at 8
  by that scheduler.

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

Sections 3 and 5 of this doc reference these contracts only; they add no
storage and no pipeline of their own.

## 1. Icons and button glyphs (scope 1 + scope 4)

### 1.1 Font selection, license audit and inventory (scope 1): DECIDED

Decision (owner t_6cad7efa; full rights analysis in A.1, pins in A.2,
measurements in A.5, evidence index in A.8):

- Button glyphs (bottom hint bar, real Switch button symbols): promptfont
  v1.10 subset, family renamed ComicNX Button Font (precautionary rename;
  upstream declares no RFN), committed as
  tests/fixtures/fonts/cni-button-font.ttf, sha256
  0f33305d97787f14e701b01748cfaa95ea9dd03f42d81d9f474be3b1f8a18967, 17
  pinned codepoints (A.4.1).
- UI badges (site, language, offline, AI, status): Font Awesome 6 Free
  6.7.2 subset, family renamed ComicNX UI Icons (Required Font Name
  "Font Awesome" clause), committed as tests/fixtures/fonts/cni-ui-icons.otf,
  sha256
  ba24b61a4da6d3f84cab09829025c9a8b3135a3e3cd1de1b81c2534e79fec79a, 27
  pinned codepoints (A.4.2). The subset was regenerated to add gear
  U+2699 and re-pinned.
- License: both fonts SIL OFL 1.1; license texts committed
  byte-identical to upstream (tests/fixtures/fonts/LICENSE-PromptFont.txt
  and LICENSE-Font-Awesome.txt), upstream originals committed under
  tests/fixtures/fonts/upstream/. The credits obligations from A.1
  (promptfont + Font Awesome attribution lines) feed the section 5 credits
  page text block.
- Renderer sizing tie: both tiers measured through the real renderer metric
  bridge (tests/h0_font_audit_test.cpp on the Plutonium pu::ttf::Font
  chain, vendored SDL2 2.28.5 + FreeType 2.13.3): 27 px (Small; hint bar,
  row badges, status segments) and 37 px (MediumLarge; buttons/toggles),
  per Plutonium/Plutonium/include/pu/ui/ui_Types.hpp DefaultFontSizes
  {27, 30, 37, 45}. Every pinned codepoint passes real-chain coverage with
  non-empty ink and no .notdef fallback at both sizes: 457 checks, 0
  failures (A.5, A.8).
- Consequence for layout: every badge, hint and status glyph number quoted
  in sections 1.2, 1.3, 3 and 4 comes from the measured per-glyph ink and
  advance table (docs/evidence/t_6cad7efa/real_bridge_measurements.txt),
  not from estimates.
- Candidates rejected (A.0): MDI / Material Symbols (Apache-2.0),
  Bootstrap Icons (MIT), Phosphor (MIT), Lucide (ISC), Game Icons (CC0).

### 1.2 Bottom hint bar (scope 4): DECIDED

Source: t_db377ad5 spec section 4; glyph codepoints are the H0-pinned
button set (A.4.1, A.4.1a).

Layout: unchanged geometry (full width, height 44, anchored at
BaseScreenHeight - 44, filled surface.panel) with the reader's left-aligned
page counter kept. Composition moves from one plain-text string (today:
AddHintBar in source/ui/HintBar.cpp renders "R/X: read  L: read from end
 A: tag search  B: back") to ordered segments; each segment = button glyph
+ space + label, segments separated by two spaces, whole line centered
(vertical centering as today). Plutonium TextBlock is single-font, so
mixed-font composition is per-segment (glyph texture + label texture on a
shared baseline); labels render in the existing theme font system.

Hint-bar glyph mapping (button font, pinned codepoints):

| key | codepoint | key | codepoint |
|---|---|---|---|
| A | U+21D3 | B | U+21D2 |
| X | U+21D0 | Y | U+21D1 |
| d-pad | U+21CE (arrows U+219F U+21A1 U+219E U+21A0) | stick | same arrows |
| L | U+219C | R | U+219D |
| ZL | U+219A | ZR | U+219B |
| minus | U+21FD | plus | U+21FE |
| capture | U+21FA | home/menu | U+21F9 (reserved, unused v2.1.0) |

Canonical action order (every hint bar lists actions in this order, then B
(back/exit), then +/- (quit) last when both exist):
nav/select, A, X, Y, L/R, ZL/ZR, B, +/-.

Per-surface strings (bindings from the shipped code + G5; the ASCII column
is the canonical text, glyphs replace the key names per the table):

| surface | canonical order (glyph form) |
|---|---|
| main browse | A: open  X: options  L/R: page  B: exit  +/-: quit |
| detail | A: tag search  X or R: read  L: read from end  Y: download  B: back |
| reader | d-pad/stick up/down + L/R: page  X: rotate  B: back (+ page counter left) |
| my downloads | up/down: select  A: open  X: resume/pause  Y: remove  B: back |
| options dialog | on-screen list keeps the shipped entry order (G4); dialog rows get palette colors only |

Credits-chord note: the section 5 trigger is a silent L3+R3 hold, so no
hint surface displays stick-click glyphs in v2.1.0 and no subset extension
is required (open item O1 records the conditional path).

Fit rule: the composed line must fit 1280 minus 2x16px safety margins
(1248 px) using real harness metrics at the pinned sizes; when it does not,
drop the lowest-priority segment (leftmost of the canonical order is
highest) and record which one in the acceptance example. The +/- quit
segment on main browse is the documented drop candidate if the harness
shows overflow; this is why main browse also accepts the five-segment form.
The composed-line width verdict against the label font is acceptance item
A8 and open item O2: the glyph half is measured (section 1.3), the label
half is not part of the committed font-audit evidence, so the fit is NOT
claimed as passed here.

### 1.3 Badge and hint layout reconciled to measured glyphs: DECIDED

Consolidation-pass check. All widths are measured advances at 27 px from
A.5 unless noted; badge font cell: measured ink height 28 px, lineskip 27.

Vertical fit:
- Row badges draw at Small 27 px in the metadata band, the bottom third of
  the 111 px row (37 px band): a 27 px glyph cell fits with 10 px slack.
  Cell-overshoot glyphs U+F3FD and U+F05E exceed the reported cell by
  1-2 px (A.6); any slot using them carries 2 px vertical padding. Neither
  glyph is used by any v2.1.0 surface (sections 3-4); the constraint is
  recorded as open item O4.
- Hint-bar button glyphs draw at Small 27 px: measured ink height 34 px
  (e.g. U+21D3 27x34, lineskip 33) inside the 44 px bar, leaving 5 px
  top/bottom. At 37 px U+219E starts 1 px left of the pen origin and
  U+21A0 ends 1 px past the advance (A.6): kerning-level only for
  single-glyph blits, relevant only if adjacent glyphs run together in
  composed hint strings.

Horizontal budget, hint bar (button font advances are uniform 27 px at
Small): main browse composes the most button glyphs, 7 (A, X, L, R, B, +,
-) = 189 px of the 1248 px budget; the other surfaces compose 6-7
(162-189 px, 7 on detail only if both X and R render for its "X or R:
read" binding). The remaining width goes to labels and separator spaces in
the existing theme font (metrics not committed in the font audit; see O2).

Horizontal budget, row badges (badge font, 8 px spacing per section 3):
- single-site browse worst case = offline U+F0A0 (adv 27) + AI U+F544
  (adv 34) = 69 px (the site badge is hidden on single-site lists);
- cross-site worst case (My Downloads) = offline (27) + AI (34) + site
  book-open U+F518 (adv 30) = 91 px + 2x8 px gaps = 107 px, well inside
  the 1200 px menu width; the right-to-left drop rule (section 3) covers
  the remainder.
- Measured ink may exceed advance by 1 px (U+F518 ink 31 vs adv 30;
  U+F252/U+F02E ink 21 vs adv 20 at 27 px); the 8 px spacing absorbs it.
- Smallest ink at 27 px: U+F252 hourglass-half and U+F02E bookmark
  (21 px wide, 28 px cell): legible but thin-featured at badge size
  (A.6); U+F252 is used only by the P3 queue segment (section 4).

Status segments (Small 27 px): every glyph in the section 4 table is
pinned and measured non-empty; advances 20-34 px (P2 cache U+F1C0 adv 24
or U+F07C adv 30; P3 queue U+F0CA adv 27 / U+F252 adv 20; P3b U+F0ED
adv 34; P4 U+E069 adv 34; P5 U+F057/U+F06A/U+F058 adv 27). Line fit
follows the existing status-line discipline (E2 text-fit harness, F1
protected bracket), not new numbers.

## 2. Themes (scope 2): DECIDED

Source: t_db377ad5 spec sections 1, 2 and 6.

Mechanism: model::theme (include/model.hpp) grows from four ad-hoc fields
to the token set below; existing field names keep working as aliases
(background = surface.bg, textColor = text.primary, hoverColor =
surface.panel, tagBg = surface.panelDim) so no call site needs a behavior
change in the same commit that lands the tokens. The dark-variant values
reproduce the v1.3.3 look exactly (no visual regression on first boot
after upgrade).

Contrast targets (WCAG 2.1 relative-luminance formula, computed):
- text roles (primary, secondary): >= 4.5:1 on EVERY fill of their variant;
- status roles: >= 4.5:1 on bg and panel (the only surfaces status TEXT
  draws on) and >= 3:1 on row fills (where status-colored BADGE GLYPHS
  draw);
- accent role: >= 3:1 on every fill (glyph/edge usage only).

| token | dark (default) | light | accent | notes |
|---|---|---|---|---|
| surface.bg | #0d0d0d | #f5f5f5 | #0d0d0d | layout background |
| surface.panel | #1f1f1f | #d9d9d9 | #1f1f1f | top bar, hint bar, dialogs |
| surface.panelDim | #666666 | #b8b8b8 | #666666 | tag menu fill (legacy tagBg) |
| fill.row | #000000 | #ffffff | #000000 | unselected row |
| fill.rowSelected | #1f1f1f | #c3c3c3 | #173a58 | selected row |
| text.primary | #d9d9d9 | #141414 | #d9d9d9 | titles, dialog text |
| text.secondary | #9a9a9a | #4a4d52 | #b6c6d8 | metadata line, neutral glyphs, badge glyphs |
| accent | #7fb2e5 | #185abc | #7fb2e5 | see accent rule below |
| status.ok | #7dc97f | #0f5c22 | #7dc97f | offline-ready, success |
| status.warn | #e0b341 | #6e4a00 | #e0b341 | net down, AI badge |
| status.info | #7fb2e5 | #144e94 | #7fb2e5 | queue, cache |
| status.error | #e06c5c | #921f16 | #e06c5c | error alerts |

Measured minimum ratios per role (worst fill within the variant):
- dark: primary 11.68, secondary 5.86, ok 8.27, warn 8.39, info 7.38,
  error 5.08 (all on the >= 4.5 text bar).
- light: primary 10.45, secondary 4.81, ok 4.63, warn 4.51, info 4.68,
  error 4.90 (all pass).
- accent: primary 8.35, secondary 6.76, ok 5.91, warn 6.00, info 6.98,
  error 5.08 on bg/panel and 3.63 on the accent selection fill (glyph bar
  only; error text never renders on the selection fill).

Accent rule (what "accent behavior" changes vs dark default): selection
fill uses the accent family (#173a58 fill with unchanged text roles),
status.info and the AI-badge glyph take the accent role where listed, and
active toggles/selected dialog entries render their glyph in accent. Dark
default and light never tint selection with chroma; the accent variant is
the chroma choice.

Flag exception: language flags stay ROMFS PNGs (Japan/China/UK/US, the
existing fs::getFlagPath mechanism); they are content identity, never
recolored. The icon-font language glyph (U+F1AB) is only the fallback for
a future language value that has no flag asset.

Recorded sub-decisions:
- Theme persistence: extend the G4 settings.json document with pinned keys
  (table below); no new store file, no fork of the G0 section 1 layer.
  Theme change applies at next app start (layouts cache colors at
  construction; live re-theming is out of scope for v2.1.0).
- Theme-aware thumbnail placeholder/tint: NO placeholder box and NO tint.
  G0 section 2.4 already decided the fallback (rows whose fetch is pending
  or failed render text-only, the D1 guard) and v2.1.0 keeps it verbatim.
  Badge GLYPHS take theme colors; thumbnail pixels never do.
- Unified rows stay LIST-ONLY (browse list + cross-site list surfaces such
  as My Downloads and future history views). The detail view keeps its own
  layout; its surfaces (title, tag menu, dialog) inherit palette tokens
  only.
- Options dialog: the dialog itself becomes theme-driven; G4's entry list
  and behavior are unchanged. The new theme entry is appended last before
  the site/cancel entries, persists immediately, and states in its confirm
  dialog that it applies on restart.

### 2.1 Persistence: settings.json pinned keys (decision register rows 4 and 6)

One store, no forks (G0 section 1): settings.json keeps its single-writer
rule and corruption policy; v2.1.0 adds two pinned keys to the document it
already owns:

| key | type | default | read by | applies |
|---|---|---|---|---|
| theme | string ("dark" or "light" or "accent") | "dark" | theme init | next app start |
| verbose_phase_timing | bool | false | status assembly | immediately |

- Existing pinned key hide_ai_generated (G4) unchanged. Unknown keys keep
  surviving load/commit round-trips; these two become pinned so the pure
  document logic validates their types (bad value = normalize to default +
  DIRTY flag, the existing policy shape).
- No new store files; history.json/searches.json/downloads.json and the
  persist::commit envelope are untouched by this spec.

## 3. Unified rows (scope 3): DECIDED

Source: t_db377ad5 spec section 3.

Geometry is the shipped RichMenu contract unchanged (the G0 section 2 /
G3 pipeline reference point): menu at x=40 width 1200, item height 111,
5 visible rows, 20px scrollbar strip reserved at the right edge, icon slot
101x101 at row-local (25,5) with aspect-fit, text column at x=151 with an
icon present and x=25 without. Row bands: title band = top third,
metadata band = bottom third (existing three-row text layout; the middle
third is intentionally empty so titles keep full height for the fit).

Metadata band content (left to right, fixed order):

1. language flag icon (existing, drawn only when the model language is
   known; icon-font language glyph fallback per section 2);
2. id text (existing rich name) in text.secondary;
3. badges, each one icon-font glyph at the Small size with 8px spacing,
   appended in this fixed order when present: offline, AI, site.

Badge glyph widths for this band are the measured advances in section 1.3
(offline U+F0A0 27 px, AI U+F544 34 px, site U+F0AC 27 px / U+F518 30 px
at 27 px).

Badge rules (data sources are the G-wave stores; this spec adds no storage):

| badge | source of truth | shown when | hidden when | color |
|---|---|---|---|---|
| language | model language + existing flag assets | language known | UNKNOWN | flag art (exception) |
| offline | cache probe of the gallery dir (visible window only, event-driven) | ALL pages present on disk | partial or empty | status.ok |
| AI | e-hentai: parsed tag table name "ai generated"; nhentai: tag_ids contains 145703 (the G4 pinned id) | toggle off and row carries the tag | toggle on (G4 filters those rows out anyway) | status.warn |
| site | adapter/site field (globe = e-hentai, book-open = nhentai per H0 mapping) | cross-site lists only (My Downloads, history views) | single-site browse lists (every row would repeat the active site) | text.secondary |

Truncation and overflow (extend the existing pure fitters, real metrics
through the bridge harness; never clip mid-word when a word boundary
exists, per E2):
- title band: fit to text column right edge minus the scrollbar strip
  minus the width of the badges that will render in the metadata band;
  word-boundary + ellipsis, char-level fallback only for a single
  over-wide word;
- metadata band: drop badges right-to-left in inverse priority site > AI >
  offline (language flag is never dropped); the id text then truncates
  (word boundary, else char + ellipsis) to make room for whatever survives;
- a row whose only content is the id plus one badge always shows at least
  the offline badge (priority: offline > AI > site).

Thumbnail states (G3 reference, no new pipeline): TEXT_ONLY rows render
text-only (no placeholder, no tint, per the recorded sub-decision);
SHOW_CACHED loads from comics/<site>/<id>/1t.<ext>; FETCH rows stay
text-only until the async fill lands, and a failed fetch stays text-only
forever (the D1 null-icon guard, unchanged).

Focus and selection: keyboard/focus == selection (single-selection menu,
no separate focus ring; touch tap sets selection). Selection fill =
fill.rowSelected, unselected = fill.row, with the shipped
fade-in/fade-out animation unchanged (48-alpha steps). Text roles do not
change with selection state (every variant's text roles pass contrast on
both fills, section 2).

## 4. Status bar (scope 5): DECIDED

Source: t_db377ad5 spec section 5.

Surface: the existing top band (y 0..100, filled surface.panel, logo at
(14,26) size 111x48 on list surfaces; text row at y=30, Small font,
centered) is formalized as the status bar on main browse and My
Downloads. The reader gets the status line top-left ONLY when an
alert-level segment is active (immersive otherwise); the existing pageInfo
line inside the reader hint bar is unchanged.

Segments, composition priority (survival order when the line must fit;
lowest drops first):

| priority | segment | label (ASCII) | glyph (cni-ui-icons, H0 pin table) | color |
|---|---|---|---|---|
| P1 | context (listingHeader builder, unchanged) | the current query/tag/page line | none | text.primary |
| P2 | cache | cache N | database U+F1C0 (or folder-open U+F07C) | status.info |
| P3 | queue | queue N | list-ul U+F0CA (hourglass-half U+F252 when non-zero and steady) | status.info |
| P3b | download queue | dl N | cloud-arrow-down U+F0ED | status.info |
| P4 | network | net down | plane-slash U+E069 | status.warn |
| P5 | alert | [message][: detail] (bounded statusMessage; detail = phase bracket only when verbose) | circle-xmark U+F057 (warn: circle-exclamation U+F06A; ok: circle-check U+F058) | status.error |

Every glyph in this table is in the pinned 27-cp badge inventory (A.4.2)
and measured non-empty at 27 px (A.5); advances in section 1.3.

Contradiction check against the shipped fit rule (F1: a bracketed
single-token diagnostic inside the header line is protected and
decoration truncates): consistent. The P5 alert segment IS the protected
bracket content, and when verbose is on, the phase bracket stays atomic
inside it.

Segment rules:
- network: derived purely from results, not from a connectivity API:
  >= 3 consecutive TRANSPORT_ERROR results on any adapter set the flag
  (shown on ALL surfaces including reader); the first OK result anywhere
  clears it. No live-connectivity polling exists in the codebase; adding
  one is out of scope.
- queue: N = pending netq jobs (interactive + IMG_RESOLVE) at
  last-update; hidden when 0. The G5 download manager has its own
  segment P3b (its pending jobs are capped at 8 by the G0 section 4
  scheduler; the segment shows the raw pending count). Sources are the
  netq device-half pending counts (pure, host-testable accessor); no
  extra bookkeeping structures.
- cache: N = galleries with at least one cached file under the G0 storage
  root (directory probe, no full walk of page files needed for the count;
  My Downloads per-row done/total stays the G5 mechanism). Hidden when 0
  or when the persist layer reports nothing stored.
- alert: last fetch failure (per-surface, existing bounded statusMessage
  plus 80-char detail cap). Cleared by the next successful result on that
  surface.

Update rules: event-driven only. Status segments refresh on netq result
pump ticks, on persist commit points, and on view entry. Never on the
render thread; values are cached between events (the per-adapter pacing
from G0 section 0 means events are >= 1/s anyway).

Verbose phase timings: controlled by the settings.json key
verbose_phase_timing (section 2.1), default false. When false, the P5
alert segment shows message + detail WITHOUT the E1 phase-timing bracket
(the bracket is stripped from the UI line at assembly; the E1 log line
keeps full detail regardless). When true, the bracket is appended inside
the alert segment exactly as shipped. Applies immediately (pure string
assembly, UI-thread getter, same threading invariant as the G4 settings
store).

## 5. Hidden credits page and SD assets (scope 6): DECIDED

Source: t_435aace6 design, workspace file
design_t435aace6_credits_and_sd_assets.md and card comment #66; input
audit on branch t_fe0c2c3b @ 350910b across source/ and the Plutonium
elements.

### 5.1 Trigger

Hold both stick clicks (L3 + R3) together for at least 1.0 s on the main
browse list, then release. Arm rules:
- Both bits must be held simultaneously; wall-clock timing, not frame
  counting.
- Any other button press-down during the hold resets the timer.
- One activation per chord: it fires once when the hold completes; both
  sticks must be released before it can arm again.
- A single stick click does nothing on its own.
- Silent activation: no hint-bar text changes, no menu entry. Optional
  single short rumble on activation, nothing louder.

Why stick clicks: they are the only input family with no existing consumer.
Audit (branch t_fe0c2c3b): the app layouts consume Up/Down/A (menu),
L/R/ZL/ZR (page), X (options/rotate), B (back/exit), Plus/Minus (quit);
Plutonium and the vendored DetailedMenu consume only stick DIRECTION bits
(StickLUp/StickLDown/StickRUp/StickRDown) for scroll; nothing anywhere
consumes StickL/StickR click bits (grep-verified). A d-pad/A/B/X/+/-
sequence trigger would collide because every one of those keys has an
immediate side effect on the main list.

Limitations, accepted by design: single Joy-Con (L or R only) has no
second stick click, so the chord needs dual Joy-Con or a Pro Controller.
The trigger cannot fire while a modal dialog is open (Plutonium dialogs
run their own input loop), which is desired: trigger state must not change
under a dialog. Because the trigger is silent, no hint-bar glyph is needed
for it (section 1.2, open item O1).

### 5.2 Where it works

Main browse list only (unified list, both sites: e-hentai and nhentai),
reached only after the parental-controls gate has passed. Not armed on
reader, detail, PCTL-fail screen, or while any dialog is open. If the PCTL
gate blocks the app, the hidden page is unreachable by design: no hidden
art behind the parental lock.

### 5.3 Page content and presentation

New layout (CreditsLayout) on MainApplication, entered via LoadLayout,
matching the existing layout pattern and theme system:
- Splash slot (centerpiece): hidden splash, title-card composition.
  Default asset: Studio Shigeki Promotional_Art_01.png.
- Credits strip: Patreon_banner.png as the base band of the page.
- Watermark: feature_02.png (backgroundless) overlaid at a corner of the
  splash, never replacing the splash.
- Text credits block rendered with the theme font system. It MUST carry
  the two font attribution lines required by the OFL audit (A.1):
  'PromptFont by Yukari "Shinmera" Hafner, available at
  https://shinmera.com/promptfont' (font based on Xolonium by Severin
  Meyer; both copyright lines are in its committed license) and the Font
  Awesome attribution to https://fontawesome.com/license/free.
- Explicit variant (Zelda_AFK-nude_3840x2160.png): NEVER shown on entry
  and never shown by default. While the credits page is open, Y (unused
  key on this page, per the 5.1 audit) toggles the splash slot between
  hidden splash and explicit variant. Every fresh visit starts on the
  hidden splash; the toggle never persists.
- Hidden reveal slot: pressing A on the credits page reveals the hidden
  reveal art in place of the splash (slot hidden_reveal). If unavailable,
  silent no-op.

### 5.4 Exit

B returns to the main browse list with no confirmation dialog (it is an
overlay page, not an app exit). Plus/Minus keep their existing quit
behavior, consistent with the main list.

### 5.5 SD assets folder and manifest contract

Paths:
- Assets folder: sdmc:/switch/ComicNX/assets/ (the G0 storage rail owns
  the ComicNX root; pctl_debug.log already lives at sdmc:/switch/ComicNX/
  and this spec only adds the assets subfolder).
- Manifest: sdmc:/switch/ComicNX/assets/manifest.json, parsed with the
  vendored rapidjson (existing build dependency, used by
  search_path.cpp).

Manifest schema (v1). Top-level JSON object:
- schema_version (integer, required): only 1 is accepted.
- entries (array, optional): each entry is an object:
  - id (string, required): must be one of the closed slot set in 5.6.
  - path (string, required): file path relative to the assets folder,
    POSIX separators only.
  - note (string, optional): provenance note, informational only.

Unknown top-level members and unknown entry members are ignored with one
log line each. Unknown slot ids are ignored with one log line. Duplicate
ids: first entry wins, later ones ignored with a log line.

Path validation (per entry; reject = ignore entry + log + slot fallback):
- Relative only: reject absolute paths and any drive/scheme prefix
  (sdmc:, romfs:).
- Reject ".." in any segment, backslashes, control characters, spaces at
  path edges, and characters outside [A-Za-z0-9._ -/] per segment.
- The normalized path must remain inside the assets folder (pure lexical
  normalization; exFAT/FAT has no symlink semantics to resolve).
- Extension allowlist: png, jpg, jpeg, webp, lowercase match only. This
  matches the SDL2_image decoders actually compiled into the renderer
  build (ImgAllFlags = PNG | JPG | WEBP; TIF is not compiled in).

Load precedence and failure handling, per slot:
1. SD manifest entry (valid path + file exists + decodes) wins.
2. Else the embedded fallback, only where the slot table allows it
   (owner-owned brand art only, closed list).
3. Else the slot degraded behavior from the table.

Failure rules:
- Manifest missing: no entries; every slot resolves via rows 2/3. Normal
  state.
- Manifest malformed (JSON parse failure): the whole manifest is ignored
  (no partial application), one log line, all slots fall back. Fail-open
  like the pctl gate: never blocks startup, never blocks the credits page.
- schema_version greater than 1: whole manifest ignored, one log line,
  fall back.
- Entry valid but file missing at load: slot falls back, one log line per
  session.
- File present but decode failure (corrupt data): slot falls back, one log
  line per session. Never a crash, never a blank placeholder if the slot
  has fallback.
- Parse happens once on first need (first credits-page visit or first
  badge render) and is cached for the session; manifest edits need an app
  restart to be picked up. Documented in the manifest example.

### 5.6 Ownership and fallback table (closed slot set)

| Slot | Surfaces on | SD manifest asset (third party) | Embedded fallback (owner brand art only) | All assets missing |
|---|---|---|---|---|
| credits_splash | hidden credits page default | optional override | Studio Shigeki Promotional_Art_01.png (commit-eligible) | text-only title block |
| credits_splash_explicit | credits page only, after Y toggle | optional override | Zelda_AFK-nude_3840x2160.png (commit-eligible) | Y toggle becomes a no-op |
| credits_watermark | corner overlay on the hidden page | optional override | feature_02.png, backgroundless (commit-eligible) | overlay omitted |
| credits_strip | base band of the hidden page | optional override | Patreon_banner.png (commit-eligible) | band omitted, text credits remain |
| badge_anal_filter | row badge per the H0/G-wave row design | 'sono tiger pat' (SD only, not embedded, not committed) | none allowed (not owner-owned) | icon-font glyph badge per the H0 font rail |
| hidden_reveal | A press on the hidden page | 'pokemon cam pat' (SD only, not embedded, not committed) | none allowed (not owner-owned) | silent no-op |

Rules encoded above and standing on their own:
- Embedded (repo-committed) fallbacks are limited to the four owner-owned
  brand art files listed in the table. Nothing else may be embedded.
- 'sono tiger pat' and 'pokemon cam pat' stay SD-folder-only unless the
  owner changes that rule. Neither is embedded or committed by design;
  filenames in the example below are placeholders.
- This spec adds no image binaries; the commit-eligible rows are named
  contracts for the implementation card.
- badge_anal_filter's degraded fallback is an icon-font glyph badge per
  the H0 font rail (section 1): the SD asset is preferred art, the font
  glyph is the always-available floor.

### 5.7 Manifest example (placeholder paths)

sdmc:/switch/ComicNX/assets/manifest.json:

```json
{
  "schema_version": 1,
  "entries": [
    { "id": "credits_splash",          "path": "art/slot-splash-owner.png",       "note": "hidden splash, owner brand art" },
    { "id": "credits_splash_explicit", "path": "art/slot-explicit-owner.png",     "note": "explicit variant, opt-in only" },
    { "id": "credits_watermark",       "path": "art/slot-watermark-owner.png",    "note": "backgroundless overlay" },
    { "id": "credits_strip",           "path": "art/slot-strip-owner.png",        "note": "credits band" },
    { "id": "badge_anal_filter",       "path": "art/sono-tiger-pat.png",          "note": "SD-only third party" },
    { "id": "hidden_reveal",           "path": "art/pokemon-cam-pat.png",         "note": "SD-only third party" }
  ]
}
```

## 6. Decision register

Every scaffold decision is now DECIDED. Owner and source of each outcome:

| # | decision | owner card | outcome |
|---|---|---|---|
| 1 | icon font selection and license audit | t_6cad7efa | DECIDED: promptfont v1.10 subset (ComicNX Button Font, 17 cps) for buttons + Font Awesome 6 Free 6.7.2 subset (ComicNX UI Icons, 27 cps) for UI badges; both OFL 1.1, RFN renames, pins A.2; measured 457/0 at 27/37 px (section 1.1, Appendix A) |
| 2 | glyph inventory and hint-bar mapping | t_6cad7efa / t_db377ad5 | DECIDED: inventory locked at 17 + 27 cps (A.4); hint-bar mapping A.4.1a + section 1.2; badge mapping section 3; L3/R3 chord glyphs stay out of the subset because the trigger is silent (open item O1) |
| 3 | theme palette tokens and surface mapping | t_db377ad5 | DECIDED: semantic token set x dark (default) / light / accent, computed WCAG matrix, every pair meets its stated target (section 2) |
| 4 | theme persistence store shape | t_db377ad5 | DECIDED: no new store file; settings.json gains pinned keys theme (applies at next start) and verbose_phase_timing (immediate, default false); the G0 section 1 layer is not forked (section 2.1) |
| 5 | unified row layout and badge set | t_db377ad5 | DECIDED: one layout for both sites on the existing RichMenu geometry + G3 pipeline reference; fixed metadata order; badge rules table (language flag PNG exception, offline/AI/site); list-only (section 3) |
| 6 | status bar layout and verbose-timing setting | t_db377ad5 | DECIDED: the existing top band formalized with P1-P5 priority segments; net-down rule = 3 consecutive transport errors; verbose phase timings behind verbose_phase_timing, off by default (section 4) |
| 7 | credits trigger and asset manifest schema | t_435aace6 | DECIDED: L3+R3 both-stick-clicks hold >= 1.0 s, silent, main browse list only, Y explicit-variant toggle, B exit; manifest schema v1, closed 6-slot set (sections 5.1-5.6) |
| 8 | SD assets folder path and fallback policy | t_435aace6 | DECIDED: sdmc:/switch/ComicNX/assets/ inside the G0 rail; SD-manifest > owner-brand-art embedded > degraded; fail-open on malformed/missing (sections 5.5-5.6) |

## 7. Open items and acceptance blockers

Requirements the committed evidence does NOT yet close. Each is marked
OPEN with a resolution path; none is claimed as passed. None of the four
blocks the design itself (every v2.1.0 surface has a decided, measured
behavior); each blocks a specific acceptance claim until resolved.

### O1. L3/R3 stick-click glyphs are not in the committed subset

Status: OPEN, conditional. The credits trigger (section 5.1) is a silent
L3+R3 hold, so no v2.1.0 surface displays the chord and scope 4 is fully
covered by the 17 pinned button codepoints: this is NOT an acceptance
blocker for v2.1.0. It becomes one the moment a surface must show the
chord. Resolution path (A.2 rule): add U+21BA (l3) and U+21BB (r3) (plus
generic U+21B8 if wanted) via tools/h0_font_subset.py, then refresh the
sha256 pins in tests/h0_font_audit_test.cpp and Appendix A.2.

### O2. Composed hint-line fit against the label font

Status: OPEN acceptance item (acceptance example A8, section 8.2). The
glyph half of every hint line is measured (uniform 27 px advances, section
1.3); the label half renders in the existing theme font system, whose
metrics are not part of the committed font-audit evidence, so the full
1248 px fit verdict cannot be closed from committed evidence alone. The
fit rule and the documented drop order (section 1.2: +/- first, then
reverse canonical order) are the resolution mechanism: the implementation
card runs the composed line through the real harness metrics and records
the surviving string. Not claimed as passed here.

### O3. Capture glyph is cross-console (U+21FA)

Status: OPEN caveat, non-blocking. promptfont has no Switch-specific
capture icon; U+21FA is a cross-console share glyph (A.4.1). No v2.1.0
per-surface hint string uses it (the mapping table reserves it), so
nothing shipped depends on its fidelity. If a Switch-accurate capture
glyph is ever required it must come from another source (new audit +
subset + pin refresh, same path as O1).

### O4. Cell-overshoot glyphs U+F3FD and U+F05E

Status: OPEN design constraint, non-blocking. Their ink exceeds the
reported renderer cell by 1 px at 27 px and 2 px at 37 px (A.6):
height-tight cells can drop the extreme rows. Constraint: any badge or
status slot that uses either glyph carries 2 px vertical padding (or gets
a device eyeball pass before shipping tight). No v2.1.0 surface in
sections 3-4 uses either glyph today (gauge-high and ban stay
inventory-only), so the constraint is recorded for future use, not
worked around silently.

## 8. Acceptance checks

### 8.1 Design-time verified (evidence committed on this branch)

- Font audit: h0_font_audit 457 checks, 0 failures; all 17 + 27 pinned
  codepoints non-empty through the real bridge at 27/37 px, no .notdef
  fallback (A.5; docs/evidence/t_6cad7efa/real_bridge_measurements.txt).
- Full host suite green on the audit machine: pctl pass, dialog 266/0,
  text-fit 1586/0, site_eh 533/0, bridge witness 108/0
  (docs/evidence/t_6cad7efa/run_host_tests_full.txt).
- Pins: committed fixture sha256 values match A.2 (cni-button-font.ttf
  0f33305d..., cni-ui-icons.otf ba24b61a...); upstream originals +
  byte-identical license texts committed (A.1, A.2).
- Theme contrast matrix: computed per WCAG 2.1, every pair meets its
  stated target (section 2).
- Spec hygiene for this consolidation commit: ASCII-only content, zero em
  dashes in committed content and commit messages, only
  docs/feature_design_v21.md modified by this card, master ref unchanged,
  no push (checks re-run after the commit; results recorded on card
  t_ace4e475).

### 8.2 Implementation acceptance examples (both sites x all variants)

ASCII strings approximate; glyphs are per section 1.2. All fit decisions
are taken with real bridge metrics at the pinned sizes (the H0 harness
sizes). A1-A7 are defined acceptance criteria for the implementation
card; A8 carries open item O2.

| # | site | variant | scenario | expected |
|---|---|---|---|---|
| A1 | nhentai | dark | browse all, one row fully cached, one row tag_ids contains 145703 | title 37pt #d9d9d9; metadata flag + id + offline badge (hard-drive glyph, #7dc97f); AI row shows warn robot glyph; selection fill #1f1f1f == current v1.3.3 look |
| A2 | nhentai | light | same | metadata text #4a4d52 on #ffffff; offline badge #0f5c22 (4.6:1 worst fill); selection fill #c3c3c3; title #141414 |
| A3 | nhentai | accent | same | selection fill #173a58 with title #d9d9d9 (8.3:1); metadata text #b6c6d8; offline badge #7dc97f; AI glyph accent #7fb2e5 |
| A4 | e-hentai | dark | search "hot+spring", hide-AI off, one pending thumb fetch, one row ineligible | fetch row text-only (no placeholder); ineligible row text-only; cached rows draw 1t webp; status P3 shows queue N (hourglass) once a fetch is in flight |
| A5 | e-hentai | light | same, plus 3 consecutive transport errors | P4 segment appears on the top bar and on the reader top-left: plane-slash glyph #6e4a00 + "net down"; clears on first OK result; alert bracket NOT shown (verbose off) |
| A6 | e-hentai | accent | verbose_timing true via settings.json, forced transport error | P5 segment: circle-xmark #e06c5c + message + atomic [d..,c..,t..,f..,T..,#..] bracket surviving the fit (F1 path); log line identical regardless of the setting |
| A7 | both | all | My Downloads cross-site list | site badge shown (globe/book-open per row); [paused]/[active] text markers per G5 unchanged; offline badge on complete rows; hint bar per section 1.2 table |
| A8 | both | all | main browse, full hint line rendered at harness metrics | fits 1280 - 32 safety margins; if not, drop order documented in section 1.2 and the failing string is recorded in the bridge test output. OPEN per O2 |

### 8.3 Credits and asset acceptance (design-defined, run at implementation)

- Trigger: L3+R3 held 1.0 s on the main list opens the credits page;
  single stick click does nothing; d-pad/menu/page/face/+/- behavior is
  bit-identical to before this feature (no collision); timer resets if
  any other key is pressed mid-hold.
- Trigger does not fire on reader/detail/PCTL-fail screens or under
  dialogs.
- Credits page entry never shows the explicit variant; Y toggles it;
  re-entry resets to hidden splash.
- Malformed manifest: single log line, all slots on fallback, app fully
  usable.
- Path validation rejects at least: ../evil.png, /abs.png, sdmc:/x.png,
  a\b.png, x.tif, x.PDF.
- With no SD assets folder and no manifest, the credits page still
  renders on the four owner brand-art fallbacks and badge/hidden slots
  degrade per the table.
- Credits text block carries both font attribution lines (section 5.3).
- No image binaries in the design commit; no em dashes in committed
  content.

### 8.4 Explicitly owned elsewhere (not re-specified here)

- Font-specific baseline/advance metrics beyond the pinned 27/37 px
  audit: renderer validation via the existing tests/host_bridge harness.
- Storage root, persist envelope, thumbnail pipeline, settings store
  mechanics, download scheduler: G0 + G3/G4/G5 branches, referenced only.
- History view behavior: G1 (t_0e256f48), completed and pushed at
  consolidation time.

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
(directions). CLOSED by t_ace4e475 (section 7, item O1): t_435aace6's credits trigger is a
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

## Appendix B. Source documents and evidence index

Inputs this consolidation merged (all on or referenced from branch
t_fe0c2c3b):

| source | location | role |
|---|---|---|
| scaffold | commit 20115bd (t_97346262), this file's predecessor | scope + G-wave ref rails |
| visual design spec | docs/feature_design_v21_themes_rows_hints_status.md @ 0333366 (t_db377ad5) | source of sections 2, 3, 4 and acceptance A1-A8; kept on the branch as provenance, this file is self-contained |
| credits + SD asset design | design_t435aace6_credits_and_sd_assets.md (t_435aace6 workspace root; card comment #66) | source of section 5 and acceptance 8.3; not committed by that card |
| font audit appendix + evidence | Appendix A (this file) + docs/evidence/t_6cad7efa/{run_host_tests_full.txt, real_bridge_measurements.txt, fonttools_cmap_precheck.txt} @ b88de8b (t_6cad7efa) | renderer + license evidence for sections 1 and 8.1 |
| G0 spec | docs/feature_design_v2.md on branch t_5949d7b3 @ 91332d7 (not on this branch; referenced by branch ref) | storage/thumbnail rails, sections 0.3-0.4 |
| G3 implementation | branch t_50b5ae3b @ 0cb4b8d | thumbnail pipeline code referenced by section 3 |
| audit tooling | tests/h0_font_audit_test.cpp, tests/host_bridge/build_bridge.sh, tests/run_host_tests.sh, tools/h0_font_subset.py | repeatable measurement path (A.7) |

Branch provenance: master 350b3b63 (v1.3.3) -> 350910b (H0 pins) ->
20115bd (scaffold) -> 0333366 (visual design) -> b88de8b (font audit) ->
this consolidation commit.

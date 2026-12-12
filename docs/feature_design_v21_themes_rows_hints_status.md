# ComicNX v2.1.0 - themes, unified rows, hint bar, status bar (design for t_db377ad5)

Status: DESIGN DELIVERABLE for board card t_db377ad5, consumed by the
consolidation pass t_ace4e475. Fills the PENDING slots in
docs/feature_design_v21.md sections 2, 3, 4 and the t_db377ad5 rows of the
section 6 decision register (items 2 partial, 3, 4, 5, 6).

Gates checked before writing (per card body):
- explicit model/provider override present (qwen-thinker-auto / litellm);
- verified ComicNX worktree: github.com/DedoGamingONE/ComicNX, branch
  t_fe0c2c3b at 350910b (the H0 font-pin commit this doc references).
  Nothing was pushed by this card.

Conventions inherited (docs/feature_design_v2.md section 0 and the v2.1.0
scaffold): no em dashes in committed content or commit messages; this doc
does not contradict G0 sections 0-5; storage and thumbnail mechanisms are
REFERENCED here, never re-defined.

## 1. Decisions at a glance

| # | decision | outcome |
|---|---|---|
| 3 | theme palette tokens and surface mapping | section 2: nine semantic tokens, three variants (dark default, light, accent), values + measured contrast |
| 4 | theme persistence store shape | extend settings.json pinned keys (section 6); no new store file, no fork of the G0 section 1 layer |
| 5 | unified row layout and badge set | section 3: one layout for both sites on the existing RichMenu geometry + G3 pipeline; badge set = site, language, offline, AI |
| 6 | status bar layout and verbose-timing setting | section 5: priority-ordered segments on the existing top band; settings key verbose_phase_timing, default off |
| 2 | glyph inventory (shared with t_6cad7efa) | section 4 hint-bar mapping and section 3 badge mapping, both pointing at the H0-pinned codepoints; final font selection stays with t_6cad7efa |

Recorded sub-decisions (required by scaffold PENDING lists):
- Theme persistence: extend the G4 settings.json document with pinned keys
  (it already survives unknown keys; adding pinned keys is the
  no-fork option). Theme change applies at next app start (layouts cache
  colors at construction; live re-theming is out of scope for v2.1.0).
- Theme-aware thumbnail placeholder/tint: NO placeholder box and NO tint.
  G0 section 2.4 already decided the fallback (rows whose fetch is pending
  or failed render text-only, the D1 guard) and v2.1.0 keeps it verbatim.
  Badge GLYPHS take theme colors; thumbnail pixels never do.
- Unified rows stay LIST-ONLY (browse list + cross-site list surfaces such
  as My Downloads and future history views). The detail view keeps its own
  layout; its surfaces (title, tag menu, dialog) inherit palette tokens
  only.
- Options dialog: the dialog itself becomes theme-driven (section 2.4);
  G4's entry list and behavior are unchanged.

## 2. Palette tokens

Mechanism: model::theme (include/model.hpp) grows from four ad-hoc fields
to the token set below; existing field names keep working as aliases
(background = surface.bg, textColor = text.primary, hoverColor =
surface.panel, tagBg = surface.panelDim) so no call site needs a behavior
change in the same commit that lands the tokens. The values for the dark
variant reproduce the v1.3.3 look exactly (no visual regression on first
boot after upgrade).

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
  only; error text never renders on the selection fill, see the rule
  above).

Accent rule (what "accent behavior" changes vs dark default): selection
fill uses the accent family (#173a58 fill with unchanged text roles),
status.info and the AI-badge glyph take the accent role where listed, and
active toggles/selected dialog entries render their glyph in accent.
Dark default and light never tint selection with chroma; the accent
variant is the chroma choice.

Flag exception: language flags stay ROMFS PNGs (Japan/China/UK/US, the
existing fs::getFlagPath mechanism); they are content identity, never
recolored. The icon-font language glyph is only the fallback for a future
language value that has no flag asset.

## 3. Unified row (one layout, both sites)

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

Badge rules (data sources are the G-wave stores; this doc adds no storage):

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

## 4. Bottom hint bar

Layout: unchanged geometry (full width, height 44, anchored at
BaseScreenHeight - 44, filled surface.panel) with the reader's left-aligned
page counter kept. Composition moves from one plain-text string to ordered
segments; each segment = button glyph + space + label, segments separated
by two spaces, whole line centered (vertical centering as today). Plutonium
TextBlock is single-font, so mixed-font composition is per-segment (glyph
texture + label texture on a shared baseline). Which font file wins
(H0-pinned cni-button-font.ttf vs cni-ui-icons.otf) is t_6cad7efa's
decision; the mapping below names codepoints from the H0 pin table.
Baseline offsets and advance widths are font-specific metrics: values are
pinned at the harness sizes (Small 27, MediumLarge 37) and left for the
real-bridge renderer validation; this doc fixes order, content and glyphs.

Hint-bar glyph mapping (H0-pinned codepoints, button set):

| key | codepoint | key | codepoint |
|---|---|---|---|
| A | U+21D3 | B | U+21D2 |
| X | U+21D0 | Y | U+21D1 |
| d-pad | U+21CE (arrows U+219F U+21A1 U+219E U+21A0) | stick | same arrows |
| L | U+219C | R | U+219D |
| ZL | U+219A | ZR | U+219B |
| minus | U+21FD | plus | U+21FE |
| capture | U+21FA | home/menu | U+21F9 (reserved, unused v2.1.0) |

Canonical action order (every hint bar lists actions in this order, then
B (back/exit), then +/- (quit) last when both exist):
nav/select, A, X, Y, L/R, ZL/ZR, B, +/-.

Per-surface strings (bindings from the shipped code + G5; ASCII column is
the canonical text, glyphs replace the key names per the table):

| surface | canonical order (glyph form) |
|---|---|
| main browse | A: open  X: options  L/R: page  B: exit  +/-: quit |
| detail | A: tag search  X or R: read  L: read from end  Y: download  B: back |
| reader | d-pad/stick up/down + L/R: page  X: rotate  B: back (+ page counter left) |
| my downloads | up/down: select  A: open  X: resume/pause  Y: remove  B: back |
| options dialog | on-screen list keeps the shipped entry order (G4); dialog rows get palette colors only (section 2.4 note in section 1) |

Fit rule: the composed line must fit 1280 minus 2x16px safety margins using
real harness metrics at the pinned sizes; when it does not, drop the
lowest-priority segment (leftmost of the canonical order is highest) and
record which one in the acceptance example. The +/- quit segment on main
browse is the documented drop candidate if the harness shows overflow;
this is why main browse also accepts the five-segment form.

## 5. Status bar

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

Verbose phase timings (decision 6, second half): controlled by the
settings.json key verbose_phase_timing (section 6), default false. When
false, the P5 alert segment shows message + detail WITHOUT the
E1 phase-timing bracket (the bracket is stripped from the UI line at
assembly; the E1 log line keeps full detail regardless). When true, the
bracket is appended inside the alert segment exactly as shipped. Applies
immediately (pure string assembly, UI-thread getter, same threading
invariant as the G4 settings store).

## 6. Persistence and settings keys

One store, no forks (G0 section 1): settings.json keeps its single-writer
rule and corruption policy; this card adds two pinned keys to the
document it already owns:

| key | type | default | read by | applies |
|---|---|---|---|---|
| theme | string ("dark" or "light" or "accent") | "dark" | theme init | next app start |
| verbose_phase_timing | bool | false | status assembly | immediately |

- Existing pinned key hide_ai_generated (G4) unchanged. Unknown keys keep
  surviving load/commit round-trips; these two become pinned so the pure
  document logic validates their types (bad value = normalize to default
  + DIRTY flag, the existing policy shape).
- Theme applies at next start: layouts cache colors at construction, and
  v2.1.0 adds no live re-theme mechanism. The options-dialog theme entry
  (new, appended last before the site/cancel entries) persists
  immediately and states in its confirm dialog that it applies on restart.
- No new store files; history.json/searches.json/downloads.json and the
  persist::commit envelope are untouched by this spec.

## 7. Acceptance examples (both sites x all variants)

ASCII strings approximate; glyphs are per section 4. All fit decisions are
taken with real bridge metrics at the pinned sizes (the H0 harness sizes).

| # | site | variant | scenario | expected |
|---|---|---|---|---|
| A1 | nhentai | dark | browse all, one row fully cached, one row tag_ids contains 145703 | title 37pt #d9d9d9; metadata flag + id + offline badge (hard-drive glyph, #7dc97f); AI row shows warn robot glyph; selection fill #1f1f1f == current v1.3.3 look |
| A2 | nhentai | light | same | metadata text #4a4d52 on #ffffff; offline badge #0f5c22 (4.6:1 worst fill); selection fill #c3c3c3; title #141414 |
| A3 | nhentai | accent | same | selection fill #173a58 with title #d9d9d9 (8.3:1); metadata text #b6c6d8; offline badge #7dc97f; AI glyph accent #7fb2e5 |
| A4 | e-hentai | dark | search "hot+spring", hide-AI off, one pending thumb fetch, one row ineligible | fetch row text-only (no placeholder); ineligible row text-only; cached rows draw 1t webp; status P3 shows queue N (hourglass) once a fetch is in flight |
| A5 | e-hentai | light | same, plus 3 consecutive transport errors | P4 segment appears on the top bar and on the reader top-left: plane-slash glyph #6e4a00 + "net down"; clears on first OK result; alert bracket NOT shown (verbose off) |
| A6 | e-hentai | accent | verbose_timing true via settings.json, forced transport error | P5 segment: circle-xmark #e06c5c + message + atomic [d..,c..,t..,f..,T..,#..] bracket surviving the fit (F1 path); log line identical regardless of the setting |
| A7 | both | all | My Downloads cross-site list | site badge shown (globe/book-open per row); [paused]/[active] text markers per G5 unchanged; offline badge on complete rows; hint bar per section 4 table |
| A8 | both | all | main browse, full hint line rendered at harness metrics | fits 1280 - 32 safety margins; if not, drop order documented in section 4 and the failing string is recorded in the bridge test output |

## 8. Explicitly owned elsewhere (not re-specified here)

- Final icon font choice + license audit + real-bridge measurement results:
  t_6cad7efa (this doc's codepoints are the H0 pin table, and this doc's
  ordering/mapping is the t_db377ad5 half of decision register item 2).
- Font-specific baseline/advance metrics at sizes 27/37: renderer
  validation via the existing tests/host_bridge harness.
- Storage root, persist envelope, thumbnail pipeline, settings store
  mechanics, download scheduler: G0 + G3/G4/G5 branches, referenced only.

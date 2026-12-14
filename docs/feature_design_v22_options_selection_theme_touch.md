# ComicNX v2.2.0 - options, focus, theme and touch design

Status: design contract for card `t_64bbf835`, based on v2.1.0 commit
`39debe5`. Implementation is split into the dependent options and theme
cards. This branch is named for the design card and does not modify `master`.

Conventions: this spec extends the v2.1 palette in
`docs/feature_design_v21_themes_rows_hints_status.md`. Existing token values
stay unchanged. This document and its commit message use no em dashes.

## 1. Owner feedback and v2.2 goals

Owner-reported failures after on-device v2.1.0 testing:

1. "D-pad in the options panel only goes left or right, and the selection
   highlight is not visible anymore."
2. "Theme does not work at all and is not consistent."

Additional screenshot facts from the card brief: the Options modal was a
four-row grid containing the twelve current entries, showed stray text
`an option.` above the first row, and clipped a focus-ring glyph at the left
edge. Dialog cards were light gray with a lavender OK button on a dark UI.
The theme dialog said `Theme changes apply after restart`. On the detail
screen the tag-list highlight framed the panel instead of an individual row,
and did not enclose the first tag.

The redesign replaces the grid, removes placeholder and focus glyph artifacts,
makes all four D-pad directions useful, gives every focused control a visible
outline, routes every surface through the selected theme, applies confirmed
theme changes live, and separates a touch tap from a touch drag.

## 2. Options panel layout and navigation

### Layout

Replace the tiled 4-row grid with a two-level panel: three category tabs across
the top and one vertical action list below. Use the standard 1280x720 logical
surface and keep the existing 44 px hint bar clear.

| Region | Geometry and content |
|---|---|
| Panel | x=64, y=104, width=1152, height=552; bottom at y=656, leaving 20 px before the hint bar at y=676 |
| Title | `Options`, left aligned at x=88, y=120; no subtitle or placeholder |
| Tabs | x=88, y=176, height=52; three equal-width tabs with 12 px gaps |
| Action list | x=88, y=248, width=1104, one column; 56 px rows with 8 px gaps; at most five rows are visible |
| Hint bar | `Up/Down: option, Left/Right: category, A: select, B: close` |

The list viewport scrolls vertically only if a later category grows beyond its
visible rows. The current largest category has five entries and fits without
scrolling. Draw the panel title exactly as `Options`. Do not render `an
option.` or a focus-ring glyph.

### Categories and entry order

The twelve existing actions remain available. Their new grouping is fixed:

| Tab | Entry order | Display label examples |
|---|---|---|
| Browse | `all`, `search`, `popular-toggle`, `tag-search`, `site` | All, Search, Popular, Tag search, Site |
| Preferences | `hide-ai-toggle`, `english-toggle`, `theme` | Hide AI-generated, English-only, Theme |
| Library | `downloads`, `history`, `save-search`, `saved-searches` | Downloads, History, Save current search, Saved searches |

Show toggle state (`On` or `Off`) and the current theme value at the trailing
edge of their row. These state labels use `text.secondary` and do not become
separate focus targets. `A` activates the focused row. `B` closes the panel.

### D-pad model

A cursor is the pair `(tab, row)`. Opening Options starts at `(Browse, 0)`,
which is `All`. Exactly one action row is focused at a time.

- Up and Down move one action row in the active tab.
- Left and Right change the active tab in Browse, Preferences, Library order.
  They preserve the row number when possible and clamp it to the last row in
the destination tab when that tab is shorter.
- Neither axis wraps. At a boundary the cursor stays put.
- A focused toggle changes only on A or a tap. Directional input never invokes
  an action.
- The active tab has an accent underline. The focused action row has the
  focus treatment in section 3.

The pure `designv22::moveCursor` contract in
`include/v22_ui_contract.hpp` is normative. The UI must use it, not maintain a
second navigation table. It exposes both axes without requiring a focusable
placeholder or a clipped icon.

## 3. Selection and focus visibility

Selection and focus are the same cursor position. Every focusable row, tab,
dialog button, detail tag, and credits control gets a **3 px rounded outline
inset 4 px** from that element's own bounds, using `focus.ring`. The ring is
always drawn at full opacity and appears immediately after D-pad movement or
a touch selection. Focus is never represented by a standalone glyph. The
focused row also uses `fill.rowSelected`; its text remains `text.primary`.

The inset prevents clipping at the display edge and leaves a visible gap
between the component edge and the outline. Do not fade the outline away or
make it depend on the selected fill alone. The ring color must maintain at
least 3:1 contrast against every interactive fill used in its theme.

On the detail screen, `surface.panelDim` belongs to the tag-list container.
Each tag is a separate row with its own bounds, `fill.row` when unfocused, and
`fill.rowSelected` plus `focus.ring` when focused. The first tag is an ordinary
focusable row. Never draw a panel-level box as a substitute for a selected
tag.

The hint bar is informational, not focusable, so it has no selection ring.
All interactive surfaces listed in the theme matrix use the same focus token
and geometry. Tab activity is shown with an `accent` underline; item focus is
shown with the ring, so active category and selected action are not confused.

## 4. Theme tokens and exact surface matrix

The existing v2.1 semantic token values remain the source palette. Add one
semantic token, `focus.ring`, with these exact values:

| Token | Dark | Light | Accent |
|---|---|---|---|
| `focus.ring` | `#A8D0F0` | `#185ABC` | `#FFD166` |

For reference, the existing values used by this matrix are:

| Token | Dark | Light | Accent |
|---|---|---|---|
| `surface.bg` | `#0D0D0D` | `#F5F5F5` | `#0D0D0D` |
| `surface.panel` | `#1F1F1F` | `#D9D9D9` | `#1F1F1F` |
| `surface.panelDim` | `#666666` | `#B8B8B8` | `#666666` |
| `fill.row` | `#000000` | `#FFFFFF` | `#000000` |
| `fill.rowSelected` | `#1F1F1F` | `#C3C3C3` | `#173A58` |
| `text.primary` | `#D9D9D9` | `#141414` | `#D9D9D9` |
| `text.secondary` | `#9A9A9A` | `#4A4D52` | `#B6C6D8` |
| `accent` | `#7FB2E5` | `#185ABC` | `#7FB2E5` |

Every cell below names the semantic token, not a hard-coded surface color.
The active theme selects the exact color from the token table above.

| Surface | Background or panel | Main text | Secondary text or glyph | Unfocused item | Focused item | Focus marker or action |
|---|---|---|---|---|---|---|
| Lists (browse, downloads, history, saved searches) | `surface.bg` | `text.primary` | `text.secondary` | `fill.row` | `fill.rowSelected` | `focus.ring` outline |
| Rows (including detail tag rows) | container: `surface.panelDim` for the detail tag list; row fill: `fill.row` | `text.primary` | `text.secondary` | `fill.row` | `fill.rowSelected` | `focus.ring` outline on the row |
| Dialogs | card: `surface.panel` | `text.primary` | `text.secondary` | action: `surface.panel` | `fill.rowSelected` | `text.primary` action text with `focus.ring` outline |
| Hint bar | `surface.panel` | not used | `text.secondary` labels and button glyphs | not applicable | not applicable | passive, no focus ring |
| Options modal | `surface.panel` | `text.primary` | `text.secondary` state labels | `fill.row` | `fill.rowSelected` | `focus.ring` outline; active tab underline: `accent` |
| Credits page | page: `surface.bg`; credit cards: `surface.panel` | `text.primary` headings | `text.secondary` body copy | `fill.row` | `fill.rowSelected` | `text.primary` action text with `focus.ring` outline |

No dialog, options control, hint-bar element, or credits element may bypass
the active palette with a fixed gray or lavender color. Use `surface.panel`
for dialog cards, and `fill.rowSelected` plus `text.primary` for the focused
OK action. Thumbnail pixels and flag artwork are content, not theme tokens,
and remain unchanged.

`designv22::tokenFor(surface, role)` is the host-tested lookup table for
these six surfaces. `focus.ring` RGB values and contrast against
`surface.bg`, `surface.panel`, `surface.panelDim`, `fill.row`, and
`fill.rowSelected` are pinned by `tests/v22_ui_contract_test.cpp`.

## 5. Theme application timing and dialog truth

A confirmed theme choice applies **live in the current session**. It does not
wait for restart. On confirmation, persist the choice through the existing
settings store, update the shared palette, and recolor or rebuild every
already-created surface and the open modal. Preserve the active options tab
and focused row. The hint bar, options modal, dialog, detail tag list, and
credits page must use the same selected variant as the browse and library
lists.

Only report success after the settings write succeeds. If it fails, retain the
previous applied theme and show the existing themed error dialog. The success
copy is exactly:

> Theme changes apply immediately.

Do not retain or paraphrase `Theme changes apply after restart`. The
`designv22::themeApplyMode()` and `designv22::themeDialogCopy()` contract
returns `Live` and the exact sentence above.

## 6. Touch interaction and scrolling

Touch is a pointer to the element under the finger, not a command to activate
the controller's current cursor.

- Hit-test the touch coordinate against visible element bounds. If elements
overlap, the last drawn element is on top. Bounds are half-open: the left and
top edges are included and the right and bottom edges are excluded.
- A tap on an action row first moves focus to that row, then activates that
same row. A tap on a category tab changes to that tab and preserves/clamps
the row using the same cursor rule. A tap on an OK or Cancel button activates
the button actually touched.
- A point outside every actionable target performs no action. Never fall back
to the D-pad selection.
- Movement of 8 logical pixels or more on either axis turns the gesture into
a drag and cancels tap activation. A scroll viewport applies the finger delta
on its supported axis, with content moving opposite the finger. A vertical
list does not scroll horizontally. There is no inertial fling in v2.2.
- Touch scrolling is enabled anywhere content has a scroll viewport:
browse results, the detail tag list, downloads, history, saved searches,
the Options action list if it overflows, credits content if it overflows, and
any scrollable dialog body. Dragging a row scrolls its containing viewport; it
does not activate the row. At a scroll boundary the content stops, and the
gesture remains a drag rather than becoming a tap.
- The reader is a paged image surface, not a scroll viewport; existing page
turn bindings are unchanged by this scrolling contract.

`designv22::hitTest` and `designv22::classifyTouchMovement` provide the
host-testable hit and gesture boundary decisions. The UI still owns the real
viewport offset and must pass each surface's actual element bounds into the
hit test.

## 7. Host contract and acceptance

`tests/v22_ui_contract_test.cpp` pins the panel geometry and clearances, tab
contents, initial focus, up/down and left/right transitions, no-wrap behavior,
the six-surface token matrix, focus token values and minimum contrast, live
theme mode and dialog copy, topmost hit-testing, no-target behavior, and the
8 px drag threshold.
The suite is wired into `tests/run_host_tests.sh`; these helpers are the
implementation contract, not a substitute for rendering the UI.

Owner-side device acceptance remains required:

1. Browse, detail tags, dialog, Options, hint bar, and credits page render
   consistently in dark, light, and accent themes.
2. Every interactive item has an unmissable inset focus outline. In the
   Options panel, test Up, Down, Left, and Right from each tab and at each
   boundary. Test the first tag row on the detail screen.
3. Confirm a theme change and verify the current screen and confirmation
   dialog update without restarting. Reopen Options and verify the chosen
   variant persisted.
4. Tap a non-selected row and verify that row, not the previous selection,
   activates. Drag through the complete detail tag list and verify scrolling
   never triggers a tag action.
5. Verify all focus outlines and dialog geometry stay inside the 1280x720
   surface and do not overlap the hint bar.

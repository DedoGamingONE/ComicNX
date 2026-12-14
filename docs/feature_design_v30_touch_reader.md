# ComicNX v3.0.0 touch-first reader redesign

Status: design contract for implementation. This document changes presentation and input routing only. It does not authorize a language or runtime change: implementation remains C++ on libnx and Plutonium. No code or image binaries are introduced by this design commit.

## 1. Design decision: landscape touch canvas

The Switch display remains landscape at 1280x720. Do not rotate the operating system display or force a portrait viewport. Use a phone-inspired, single-column vertical reading flow inside the landscape canvas: a fixed narrow navigation rail along the left edge, a vertically scrolling cover feed in the remaining content area, and a bottom action dock at the lower-right edge. This preserves the device's native geometry while putting high-frequency controls in the lower-right thumb arc for a right-handed one-thumb hold; mirror the dock to the lower-left for left-handed mode. The design is touch-first and remains fully operable with controller focus and the existing button bindings.

The UI does not claim that every pixel of a 16:9 screen is reachable by one thumb. Primary actions are in the near thumb zone; navigation and browsing content are reachable by vertical swipes, with controller and edge-safe alternatives. No critical action requires reaching the far upper corner.

## 2. Browse shell and navigation

Use a dark, restrained chrome based on the existing semantic theme tokens in the v2.1 design. Default background is `surface.bg`, bars/cards use `surface.panel`, text uses the existing primary and secondary roles, and selected/active actions use `accent`. Do not add a new theme, alter contrast policy, or change the v2.2 options panel's order, behavior, or persistence contract.

A compact header contains the current section title, optional search field, and status summary. Keep status information event-driven and retain the existing status semantics. The bottom navigation dock has four destinations: Browse, Saved, Downloads, and History. Use icon plus short label, a minimum 64x56 px interactive target, and a selected-state marker that does not rely on color alone. The dock is pinned above the safe-area inset, with its content background opaque enough to separate it from scrolling covers. Back/exit and quit remain available through their current controller bindings and do not become hidden behind a swipe gesture.

On narrow view widths or when touch input is unavailable, the same destinations render as the existing controller-friendly focusable navigation affordance; do not depend on a hover state.

## 3. Vertical cover feed

Browse is one continuous, vertically scrolling feed. Use a two-column card grid at 1280x720, with responsive reduction to one column when the usable content width is below 720 px. Each card presents a 2:3 aspect-fit cover thumbnail, title, compact metadata, and up to two visible tag pills. Cards have a stable minimum width of 220 px and a minimum height of 300 px at the standard landscape layout. Preserve the existing G3 thumbnail eligibility, cache lookup, asynchronous fetch, and text-only failure behavior; this design does not introduce a thumbnail mechanism or block scrolling while a thumbnail loads.

Load additional pages when the scroll position approaches the final two visible rows. Append results without resetting scroll position or selection. A failed page request leaves existing cards intact and exposes a small retry affordance near the feed end. Do not auto-open a card when its thumbnail is tapped.

A tap on a card selects it and opens its detail surface. A second explicit action, or the existing controller read binding from detail, opens the reader. A long press is not required for any primary action. Card selection, scroll offset, and focus are preserved when returning from detail or reader if the underlying query has not changed.

## 4. Tags and saved searches

Render active tags and saved searches as horizontally scrollable pill chips directly below the header and above the feed. Each chip has a readable text label, 40 px minimum height, clear selected state, and a visible remove/clear affordance where applicable. The chip row supports horizontal touch scrolling; vertical feed gestures beginning on the row remain feed gestures unless they have a clear horizontal component. Tapping a saved-search chip applies its existing query; it does not create or mutate stored search data. Keep saved-search persistence and schema owned by the existing storage contract.

A compact filter action in the bottom-right dock opens the existing tag-search flow. The filter action must be reachable in the dominant hand's lower thumb zone and have a controller-focusable equivalent. Do not place tag removal, query reset, or other destructive action behind an unlabeled gesture.

## 5. Gesture and input contract

- Vertical drag on the feed scrolls the feed. Use a small movement threshold before converting touch-down to scroll so an ordinary tap still selects a card.
- Horizontal drag on the feed changes page only when the gesture begins outside a card and outside the chip strip; it never navigates away from a selected card accidentally.
- Tap selects; explicit Open action enters detail. Double-tap is not required and has no independent destructive effect.
- In the reader, vertical swipe/scroll remains the primary navigation through the long strip. Preserve existing long-strip layout and prefetch behavior exactly. Do not add horizontal page turning, image cropping, or a new paging model.
- Reader single tap toggles the existing reader chrome. When chrome is visible, Back and the current page/status information remain discoverable. Existing controller behavior, including page movement and rotate, remains intact.
- Gesture recognition is context-scoped. A gesture started in a dialog, options panel, or reader cannot trigger browse navigation. Dialog buttons and v2.2 options selection retain their current semantics.
- Touch input must not be the only route: all primary actions remain reachable with controller focus and existing button mappings.

## 6. Thumb-zone and accessibility constraints

Primary actions are Open, Back, Search/Filter, Apply/Clear query, and bottom navigation. Keep these within the lower 30 percent of the active content surface or expose a mirrored edge-safe control in that zone. Avoid controls within 24 px of the panel edge. The bottom dock must not cover the last card row; reserve its height in the scroll viewport and account for safe-area insets.

Text uses existing theme font facilities. Titles and chip labels must not rely on truncation alone: provide a detail/open path for full text. Selection is indicated by both fill and a non-color marker. Respect the existing font measurements, palette contrast, hint-bar fit rules, and theme persistence behavior. No new font or icon dependency is introduced.

## 7. Logo and brand assets

The logo refresh uses only the four owner-approved brand-art assets named by the existing credits and SD-assets contract. Exact choices:

- App icon source artwork: `feature_02.png`, the backgroundless Studio Shigeki watermark. Compose it centered on a solid `surface.bg` square with generous clear space. Do not use the explicit variant or either private photo.
- Splash logo source artwork: `Studio Shigeki Promotional_Art_01.png`, the approved hidden splash artwork. Preserve its aspect ratio and existing hidden/opt-in presentation policy. Do not substitute the explicit variant.
- The other two approved brand-art files, `Patreon_banner.png` and `Zelda_AFK-nude_3840x2160.png`, are not app-icon or default-splash inputs. Their existing credits-page routing rules remain unchanged.

These are source-art selections, not instructions to add missing source files. This design commit adds no art binary and does not rename, copy, or generate artwork. The app icon and splash implementation must consume the existing approved asset pipeline, with SD manifest v1's closed allowlist unchanged. Private photos remain SD-only, opt-in after confirmation, and must not enter the repository, app icon, splash, thumbnails, logs, or romfs. If either named approved artwork is unavailable in the implementation checkout, show the existing text-only/neutral fallback and request the asset through the approved owner channel; do not invent or recreate it.

## 8. Compatibility invariants

The following are explicit non-regression requirements:

1. Hidden credits trigger and behavior remain byte-compatible in observable semantics: silent L3+R3 hold for at least 1000 ms on main browse only, cancellation and release-to-rearm unchanged.
2. `docs/easter_egg_wave_design.md` at fa65e7c remains authoritative for reveal chords, confirmation, privacy, and asset routing. This UI does not expose a new trigger.
3. SD manifest v1 remains a closed allowlist with its existing path validation, precedence, fail-open behavior, and per-session diagnostics. This design adds no slot.
4. The v2.2 options panel preserves its entries, ordering, selection visibility, theme application, and controller behavior. The bottom dock does not cover or intercept it.
5. Reader long-strip vertical display and current prefetch behavior remain unchanged.
6. Implementation remains C++ using libnx and Plutonium; no language rewrite or new runtime is required.
7. Existing theme tokens, storage schemas, search persistence, and thumbnail contracts are referenced rather than redefined.

## 9. Host-testable implementation contract

Implement the UI policy in pure C++ helpers where practical, with no Switch headers or Plutonium objects in host-tested logic. Keep renderer wiring thin and testable with the established host bridge patterns.

### Layout and navigation tests

- At 1280x720 landscape, layout reports a left navigation rail, header, chip strip, scroll viewport, and bottom dock with non-overlapping bounds and a reserved safe-area inset.
- Right-handed and left-handed modes mirror the primary dock action cluster; all primary action hit targets are at least 64x56 px and at least 24 px from the relevant panel edge.
- Narrow-width breakpoint selects a one-column feed; standard landscape selects a two-column feed without changing the reader layout.
- Dock reservation prevents the final feed row from being obscured. Returning from detail preserves query-associated scroll offset and selection.
- Every destination is controller-focusable with a visible focus/selection state and no hover dependency.

### Feed and gesture tests

- Feed page append preserves existing card order, selection, and scroll offset; near-end threshold requests one page once, and failure exposes retry without discarding existing entries.
- Thumbnail presentation calls the existing G3 eligibility/cache/fetch path; pending and failed thumbnails use the established text-only fallback.
- Tap selects and does not directly open the reader. Explicit Open enters detail. Double-tap has no independent action.
- Vertical and horizontal gesture thresholds distinguish intent; horizontal paging is disabled when gesture begins on a card or chip strip.
- Dialog, options, and reader contexts consume their own touch gestures without leaking browse-navigation events.
- Controller bindings for existing browse/detail/reader actions and the hidden credits chord retain their pre-redesign observable behavior.

### Chips and reader tests

- Chip selection/removal emits the existing query actions; saved-search activation reads existing saved-search data and does not mutate its schema or persistence.
- Horizontal chip-row scroll is distinguished from vertical feed scroll; empty, long, and many-chip cases preserve reachable clear/apply actions.
- Reader remains a vertical long strip. Feed redesign does not change reader prefetch request count, timing, ordering, or cancellation behavior; run existing prefetch tests unchanged and add a regression assertion at the UI bridge boundary.
- Reader chrome tap toggles only the reader chrome; existing page movement and rotate actions remain available to controller users.

### Logo, privacy, and compatibility tests

- Asset reference tests assert app-icon source is `feature_02.png` and splash source is `Studio Shigeki Promotional_Art_01.png`; neither explicit artwork nor private photo paths can resolve to either slot.
- Missing logo art uses neutral/text-only fallback without startup failure. No new embedded asset slot or SD manifest ID is accepted.
- Repository/romfs scan confirms no private photo names or bytes are introduced by implementation.
- Existing manifest v1 parser/resolver tests, easter-egg trigger tests, v2.2 options tests, theme tests, thumbnail tests, and reader prefetch tests all remain green without expectation changes except explicit new presentation-only assertions.
- Host test suite passes. Switch touch and controller acceptance remains a separate hardware gate and must not be claimed from host results.

## 10. Out of scope

No network, storage, search-schema, thumbnail-pipeline, reader-prefetch, content-policy, trigger, or manifest changes. No additional private images. No changes to parental-control gating, existing credits, input meanings, or language/runtime. No merge to master and no release tag as part of this design task.

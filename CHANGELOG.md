# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
Commit references are short SHAs from this repository's `master` history
(github.com/DedoGamingONE/ComicNX).

## [2.2.0] - 2026-12-14

The v2.2.0 integration combines seven reviewed slices. The combined host
suite and focused settings, prefetch, touch, theme, selection, and D-pad
repeat checks passed. The owner-tested Switch build passed the device checklist.

### Added

- **Controller navigation and touch input** - Make options navigation and
  focus selection clear, activate the item actually touched, allow tag-list
  touch scrolling, and repeat held D-pad scrolling smoothly.
- **Live theme updates** - Apply dark, light and accent themes across active
  and cached surfaces while preserving visible selection in the options panel.
- **Reader page prefetch** - Load upcoming pages and retarget the prefetch
  queue on fast page turns.

### Changed

- **Persistent display preferences** - Save English-only, hide-AI and theme
  settings across restarts.
- **App version 2.1.0 -> 2.2.0** (release cut) - `APP_VERSION` remains the
  single source of truth for NACP version, User-Agent and gate log.

## [2.1.0] - 2026-12-13

The v2.1.0 integration includes the five reviewed slices below. The full
combined host runner passed. Device testing is owner-side and is not claimed
here.

### Fixed

- **Stale-image safety** (t_036c9bb4, `53e5850`) - Clear listing images when
  a new target loads, retain reader images on page turns, and apply image
  results only at the matching slot.
- **nhentai CDN image cache handling** (t_f9ea1607, `9de7453`) - Normalize
  CDN image URLs and cache paths so cover images load and reuse the expected
  cache entries.

### Added

- **English-only browsing** (t_283e6efc, `a7f6945`) - Add a persistent global
  language filter for e-hentai and nhentai.
- **API-backed sort behavior** (t_e6a4c12c, `dad80bd`) - Keep popular sorting
  where the site supports it and explain why ALL-mode sorting is unavailable
  instead of reordering incomplete pages locally.
- **Design system refresh** (t_04f2fe77, `b07d7d5`) - Add dark, light and
  accent themes, unified list rows, measured icon-font assets, controller
  hints, status indicators, the hidden credits screen, and an SD asset
  manifest.

### Changed

- **App version 2.0.0 -> 2.1.0** (release cut) - `APP_VERSION` remains the
  source for NACP version, User-Agent and gate log.

## [2.0.0] - 2026-12-12

Library-history and offline-workflow release: merges the five approved G-wave
branches into `master`: G1 fast-forward `61c10a0`, then G2 `1989faf`, G3
`fc5c036`, G4 `04578a1` and G5 `c5c3fb6`. Tag `v2.0.0` is cut on the CHANGELOG
commit that follows. Previous tag: `v1.3.3` (`350b3b6`). Adds persistent read
history, saved searches, paced E-Hentai listing thumbnails, hide-AI-generated
controls, and gallery downloads with a My Downloads offline view. The full
combined host suite passed; this release has not been device-tested.

### Added

- **Persistent read history** (G1) - Record gallery opens in the shared
  persistence layer and reopen them from a newest-first History view.
- **Saved searches** (G2) - Save search and tag queries, including picked-tag
  identity, and restore them from the Saved Searches view.
- **E-Hentai listing thumbnails** (G3) - Fill listing thumbnails through the
  existing paced cover-grid path and shared cache slots, with text-only
  fallback when a thumbnail is unavailable.
- **Hide AI-generated results** (G4) - Add a persistent user toggle. E-Hentai
  uses its `-ai_generated` exclusion with a name-based backstop; nhentai uses
  its pinned AI-generated tag as a client-side filter, which can shorten a
  results page.
- **Gallery downloads and My Downloads** (G5) - Queue and resume gallery
  downloads, then open downloaded content from the local offline view.

### Changed

- **App version 1.3.3 -> 2.0.0** (release cut) - `APP_VERSION` remains the
  single source of truth for the `.nacp`, User-Agent and parental-controls log.

## [1.3.3] - 2026-12-11

Device-diagnostics survival release: merges F1 (`t_8ab9a1fa`,
`20055b0`..`b5b4ad2`) into `master` — a fast-forward, `master` having
been unchanged at `850404e` (`v1.3.2`) since the E-lane; tag `v1.3.3`
is cut on the CHANGELOG commit that follows. Previous tag: `v1.3.2`
(`850404e`). F1 makes v1.3.2's phase-timing evidence actually survive
the composed on-device header, brackets the one failure path that
previously produced no bracket at all, and retunes the low-speed
boundary so slow-but-completing device-profile transfers stop being
aborted. No on-device run backs this release yet — the transport itself
is NOT claimed fixed; the owner's device report on v1.3.3 is the
verifier, and every classified-failure path now carries the bracket
that makes that report readable.

### Fixed

- **Phase-timing bracket survival on device** (F1) — v1.3.2 appended a
  space-separated `[d.. c.. t.. f.. T.. #..]` phase summary to
  `transportError`, but E2's composed header fit (1000 px logo-clear
  band) could cut it mid-way, so the on-screen ERROR state could still
  lose the very evidence the release existed to surface. The summary is
  now a SINGLE atomic token — `[d<dns>,c<tcp>,t<tls>,f<first-byte>,T<total>,#<curl code>]`
  — whole seconds, comma-separated, no internal spaces — and the
  header/status/title lines go through the new
  `textfit::fitLineWithProtected` (`include/text_fit.hpp`), which
  guarantees protected tokens survive the fit whole. The worst
  realistic bracket at full budgets (`[d30,c30,t30,f300,T300,#28]`, 27
  chars) fits the band by itself at real TTF metrics, so the fit's
  survival branch is provably non-vacuous; the stderr log keeps the
  float-seconds form for full resolution. New host suite
  `text_fit_bridge_test` (108 checks) measures the pinned witness
  corpus THROUGH the real renderer metric chain (`GetTextWidth ->
  GetTextDimensions -> pu::ttf::Font -> SDL_ttf -> FreeType`: real
  Plutonium sources + pinned FreeType 2.13.3 / SDL2 2.28.5 upstream
  builds on sha256-pinned font binaries); the fontTools tables are
  retained as upper bounds, and the documented console-shared-font
  exception stands (the binary exists on hardware only). `b5b4ad2`.
- **curl-init failure produced no bracket and was misclassified**
  (F1) — `curl_easy_init()` failure called `onError` without assigning
  `response.transportError`, and callers classify transport-ok from
  `transportError.empty()`, so a curl-init failure surfaced as
  HTTP_ERROR(0) with no phase bracket at all. The path now records
  `Unable to initialize CURL [t/n,#2]` — an explicit protected token
  (`t/n` = no handle, so no getinfo timings are possible; `#2` =
  CURLE_FAILED_INIT, the documented init-failure CURLcode in the
  shipped curl 7.69.1 headers) — so EVERY classified-failure path ends
  token-bracketed. Pinned in `net_queue_test` and in the text-fit
  corpus. `b5b4ad2`.

### Changed

- **Low-speed abort boundary 256 -> 32 B/s** (F1) — at 256 B/s the E1
  guard aborted slow-BUT-COMPLETING transfers: the device profile that
  v1.3.0 completed unbounded in minutes runs these small payloads at
  tens of B/s average, under 256 for whole 60-s windows. The boundary
  now lives in the new pure, host-tested `swurl/include/Swurl/StallGuard.hpp`
  (constants + predicate): a sustained sub-32 B/s moving average for a
  full 60-s window STILL aborts — including progressing transfers
  (threshold-triggered, no progress exemption) — while the defined
  completing profile (6144 B / 180 s = 34.1 B/s steady; a pinned test
  scenario derived from the device observation, not directly measured)
  sits above the boundary and survives. Genuine zero-progress stalls
  still abort at ~60 s; the 60-s window and the connect/total budgets
  (30 s / 300 s) are unchanged. The stale '256' comment in
  `SessionManager.hpp` is fixed and the guard comments now state the
  threshold-triggered behavior exactly. `b5b4ad2`.
- **App version 1.3.2 -> 1.3.3** (release cut) — `APP_VERSION`, the
  single source of truth, is bumped in the Makefile: the `.nacp`, the
  User-Agent (`ComicNX/1.3.3 ...`) and the pctl gate log line all
  track the release.

## [1.3.2] - 2026-12-10

Device-transport + device-report UI release: merges E1 (`t_3f580aa2`,
`6b21736`) and E2 (`t_799bba28`, `13d08eb`) into `master` (merge commit
`3cdd6c7`); tag `v1.3.2` is cut on the CHANGELOG commit that follows.
Previous tag: `v1.3.1` (`d8dc447`). E1 retunes the bounded swurl
transport budgets after the v1.3.1 device report (every fetch timed out
on hardware); E2 carries the device-verified UI fixes from the owner's
v1.3.1 report (screenshots zfCB/bN9E/JrSG) plus the owner metadata
decision.

### Fixed

- **On-device HTTPS fetch timeouts** (E1, device report) — every fetch
  on v1.3.1 died with "Timeout was reached" while unbounded v1.3.0
  completed the SAME requests in minutes: D1's bounded swurl budgets
  (connect 10s / total 90s / low-speed 1KB/s@20s) were host-sane but
  device-unsane — on hardware, DNS via the sfdnsres system resolver,
  lossy Wi-Fi and bursty CDN throughput make completions minutes-scale,
  so the timers killed every request before it landed. Budgets retuned
  to device reality (connect 30s, total 300s, low-speed 256B/s@60s — a
  sustained-period stall signal, not a burst artifact); still bounded,
  so dead hosts fail within budget and `netq::shutdown()` cuts
  in-flight work. Every request now logs one stderr line with host +
  curl code + DNS/TCP/TLS/TTFB/total phase times, and failures append a
  compact `[d.. c.. t.. f.. T.. #code]` summary to `transportError`, so
  the on-screen ERROR state carries the same evidence — if any phase
  still stalls, the owner's next report shows exactly where. The
  IPv6-blackhole hypothesis was checked and rejected with host evidence
  (the owner's resolver returns AAAA for control domains but zero AAAA
  records for e-hentai.org/nhentai.net — curl never gets an IPv6
  address to stall on). `6b21736`, merged at `3cdd6c7`.
- **Header/status text clipping** (E2) — the centered header TextBlock rendered
  an unbounded texture: the network-error status line (message + bounded
  detail + hints suffix) and long queries/tag names were clipped mid-word
  at both screen edges and ran behind the top-left logo. Every header and
  status line (main-grid header, detail title) now goes through the pure,
  host-tested `textfit::fitLineToWidth` (`include/text_fit.hpp`), which
  cuts at WORD boundaries with a `...` marker to the logo-clear band
  (1000 px, centered inside the 1280 px surface); the width callback uses
  the real TTF metrics (`render::GetTextWidth`), so the on-device fit is
  exact. New host suite `text_fit_test` proves the guarantees over the
  longest real strings. `13d08eb`, merged at `3cdd6c7`.
- **Oversized options modal** (E2) — the Category modal's 1080p-era paddings
  (45 px option margins, 30 px gaps, 67 px base margin) summed past the
  720p surface width, so the modal touched the screen edges and the
  button row crowded the right edge. The dialog layout (Plutonium patch)
  now caps the dialog at `surface_width - 2*64` (real side margins) and
  proportionally shrinks the horizontal spacing metrics so the whole
  button row fits on one line inside the cap; the row-wrap rule remains
  the degenerate safety net. The existing layout proof is extended with
  margin/fit checks for the longest real strings (longest button label +
  longest error status). `13d08eb`, merged at `3cdd6c7`.

### Changed

- **`.nacp` metadata** (E2) — author is now exactly `DedoGamingONE` (the
  current owner, first and only; no "revival" wording), version `1.3.2`.
  `APP_VERSION` in the Makefile is the single source of truth: it is
  injected as `-DAPP_VERSION_STR`, so the User-Agent (`source/main.cpp`)
  and the gate log line (`source/pctl.cpp`) read the same string as the
  `.nacp` and can no longer drift. The original author stays credited in
  the README credits section. `13d08eb`, merged at `3cdd6c7`.

## [1.3.1] - 2026-12-09

Revival-fix release: merges D1 (`t_1f847469`, `6ef10ed`) and D2
(`t_b474c6f7`, `779bb0a`) into `master` (merge commit `be74c44`); tag
`v1.3.1` is cut on the CHANGELOG commit that follows. Previous tag:
`v1.3.0` (`6894313`). The `.nacp` metadata correction below is what
hbmenu displays from this build on.

### Added

- **Async UI pipeline** (D1) — network I/O no longer runs on the UI
  thread: a `netq` worker (`source/net_queue.cpp`,
  `source/netq_device.cpp`) drains listing/detail jobs with bounded
  swurl transfers (connect, total-time and low-speed limits plus an
  abort hook), the UI pump uses non-blocking `poll()`, and a newer
  listing supersedes an in-flight job. Explicit LOADING/EMPTY/ERROR
  states replace the old silent hangs. Two new host suites cover the
  pure search-path module and the queue against recorded live-response
  fixtures (`search_path_test`, 87 checks; `net_queue_test`, 27
  checks). `6ef10ed`, merged at `be74c44`.

### Fixed

- **Manual tag search end-to-end** (D1, issue #5 follow-up) — typed
  tags are now queried correctly on both sites (EH `tag:<name>` lo-fi
  search; nhentai v2 tag endpoints), with explicit fetch classification
  (RC-1/RC-2) so EMPTY and ERROR results are distinguishable and the UI
  reflects them; tag-request construction, status/header handling and
  EH tag-search parsing are covered by recorded live fixtures.
  `6ef10ed`, merged at `be74c44`.
- **Dialog sizing on the 1280x720 surface** (D2, device report) — the
  in-app dialogs (including the `Category` modal) were laid out against
  Plutonium's hardcoded 1920x1080 constants while the renderer surface is
  1280x720, so the tag-search button and the dialog's right/bottom edges
  ran off-screen and collided with the footer hint row. Dialog geometry is
  now computed from the renderer's actual surface size: the fix ships as a
  ComicNX-maintained patch on the pinned Plutonium submodule
  (`patches/plutonium-dialog-surface-size.patch`, applied by
  `tools/apply_plutonium_patch.sh` from the Makefile and the host-test
  runner) and is host-proven by `tests/test_dialog_layout.cpp` with
  coordinates for every real dialog. `779bb0a`, merged at `be74c44`.
- **App metadata** (D2) — `.nacp` version bumped `1.2.0` -> `1.3.1` and
  author set to `HookedBehemoth (revival: DedoGamingONE)`; hbmenu showed
  stale metadata because the revival builds never updated it. The
  User-Agent and the pctl gate log line track the same version.
  `779bb0a`, merged at `be74c44`.

## [Unreleased] — fork revival

Fork-revival work merged to `master` in December 2026, released as
`v1.3.0` (`6894313`) and `v1.3.1` (tag `v1.3.1`, cut after merge
`be74c44`). The notes below cover the work up to `v1.3.0`; the D1/D2
changes of `v1.3.1` are listed in the section above.

### Added

- **Second site: E-Hentai** (issue #8) — e-hentai's anonymous lo-fi surface
  behind a per-site adapter seam (`site::ISiteAdapter`), switchable at any
  time from the options dialog (`site`); e-hentai is the default site.
  Includes client-side request pacing (~1 req/s) and cache-first page reads.
  Merged at `470d380706` (implementation `27f69ec`, pacing/cache-first fix
  `d2cef6c`).
- **Manual tag search** (issue #5) — type any tag name with the software
  keyboard from the category dialog (`tag-search`); typed tags have no
  tag_id and are queried with the `tag:<name>` search syntax. `f09bc7bc`
- **On-screen button hints** (original issue HookedBehemoth/ComicNX#6) —
  a hint bar at the bottom of every screen lists the buttons usable on the
  current screen (plain-ASCII labels, since Plutonium fonts cannot render
  the Switch's private-use-area button glyphs). `f59d13e8`
- **Host-side unit tests** (`tests/`) — the parental-controls gate decision
  logic and the E-Hentai lo-fi parser build and run off-device with any
  C++17 host compiler (see `tests/README.md`, `tests/run_host_tests.sh`).
  Landed with the C8/C10 work above.
- **Optional nhentai API key** — if `sdmc:/switch/ComicNX/api_key.txt`
  exists, its contents are sent as the sanctioned
  `Authorization: Key <your-api-key-here>` header on API requests.
  Landed with `69b27097`.

### Fixed

- **Homepage fix: nhentai v2 API parser** (issue #11) — the legacy
  `nhentai.net/api/galleries/*` endpoints were retired by nhentai (HTTP
  403 "Use new API"), breaking the homepage. The parser was migrated to
  the [nhentai v2 API](https://nhentai.net/api/v2/docs): endpoint remap,
  guarded list/detail mapper split, lazy gallery-detail fetch on open
  (fixing an out-of-bounds `getPath()` media-type access), extension-derived
  file types with WEBP support, cover images from the thumb CDN hosts, 429
  retry-later handling and a descriptive User-Agent. `69b27097`
- **Parental-controls false-positive block** (issue #10) — the old check
  showed the fail screen whenever `pctlauthShow()` returned any error,
  including applet launch failures under CFW. The gate was rewritten
  fail-open and stage-separated (`47543e9`): it blocks only when
  restrictions are provably enabled, not temporarily unlocked, and the
  auth applet completed normally with an error verdict, logging every step
  to stderr and `sdmc:/switch/ComicNX/pctl_debug.log`. Review follow-up
  `efb0a4c` made a *failed* temporary-unlock query fail open as well
  (decision extracted to the pure, host-tested `pctl_gate.hpp`). Merged
  at `827519a075`.
- **Layout sizing** — every layout is now sized to the 720p renderer
  surface (1280x720) so Center/Right/Down alignment matches the actual
  drawing area instead of Plutonium's 1920x1080 container defaults.
  `89ac5d7`

### Changed

- **Build revived on the modern toolchain** (B1) — builds clean with
  devkitA64 r30 / gcc 16.1 / libnx 4.12: swurl vendored in-tree at pinned
  SHA `dc6435f` (skyformat99/Swurl mirror; the atlasnx org is gone) and
  dropped as a submodule, Plutonium bumped `008d0fa` -> `c98c7e1` (current
  XorTroll master), Makefile fixed (Plutonium/swurl built from the outer
  Makefile; static-link order so harfbuzz/zlib/bz2/mbedtls follow their
  consumers), renderer/app adapted to current Plutonium APIs (explicit
  1280x720 `RendererInitOptions`, texture handles, `HidNpadButton_*`
  input). `e8ab754a`
- **README** — fork-revival note added and HookedBehemoth credited.
  `9716f4a`

## [1.2.0] - 2019-10-17

Original releases by HookedBehemoth, kept brief. Tag `v1.2.0` = `51e03e8`.

- Lazy loading of pages (`25c1d7a`)
- Image flipping (rotate) in the reader (`e53b69a`)
- Plutonium and swurl added as submodules; rich menu extracted out of the
  Plutonium fork (`207a975`)

## [1.1.0] - 2019-09-12

Tag `v1.1.0` = `39a4e66`.

- Parental-controls check (`39a4e66`)
- Crash fixes: swkbd crashes (`3bc0ea8`), crash when page is empty
  (`b222b36`)
- libpu update and build-procedure refresh (`c67fe4c`)

## [1.0.0] - 2019-08-17

Tag `1.0.0` = `84716da`.

- First release after the full rewrite/refactor (rewrite branch merged at
  `bd314fc`)
- Language added to the tag list (`84716da`)

### Pre-1.0

Early development by HookedBehemoth from the initial commit (`547a865`,
2019-08-11); early tags `v0.4-beta`/`v0.4.0-beta` (`4f7fd9a`, 2019-08-13)
and `0.8.0` (`e0d83d8`, 2019-08-14).
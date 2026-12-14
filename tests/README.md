# Host-side tests

Host-side suites, all pure C++17 + std (no libnx/swurl/Plutonium on the
tested paths — the exact code that ships on the Switch):

| suite | checks | covers |
|---|---|---|
| `site_eh_test` | 533 | E-Hentai lo-fi parser + C8-fix pacing/cache helpers |
| `download_test` | 268 | G5 download manager pure logic (`t_41a1cfee` + rework `t_5641a061` + end-proof rework `t_78b5136b` + count-bound proof rework `t_269bace8`): item JSON schema, shared-persist composition (envelope round-trip, corruption decision table, newest-first ordering, legacy migration), newest-first ops, cache-slot probing, scheduler state machine (single-flight, 8-job queue cap, retry-once-then-pause, learned lower bounds + end-of-gallery proof bound to the exact proven count - a proof from a lower, superseded count is rejected, transport/HTTP failures are NOT end proof, the unknown 40-page gallery continuation past the high-water mark), cache-only open decision, resume/replay across a simulated launch |
| `persist_test` | 110 | G1 shared persistence layer (t_0e256f48): envelope parse/serialize against byte fixtures, schema-validation violations, corruption-policy decision table, ts ordering, dedupe/insert/cap rules; recoverable replacement tests model SD rename refusing an existing target, including interrupted replacement recovery and failed .bad backup preservation |
| `history_test` | 65 | G1 read-history store (t_0e256f48): record shape (deterministic serialization, replay-field omission, tolerant parse), (site, id) dedupe, insert/move/cap record flow, row-age label, reopen rebuild, composition with the shared envelope |
| `searches_test` | 95 | G2 saved-search store (t_cc2c8dc8): record shape (spec section 1.3: deterministic serialization, tag_id null/integer, tolerant parse), (site, mode, query) dedupe, insert/move/cap record flow, save-side builder (normalized wire query / picked tag_id / `tag:` manual query), open-side rebuild + the `listingRequestFor` request round-trip (byte-identical for SEARCH + manual TAG; wire-equivalent for spaced picked tags), composition with the shared envelope, save-result dialog decision (commit-outcome honest reporting: success only after a successful commit, session-only failure message; G2 rework t_fa86478c) |
| `thumb_policy_test` | 162 | G3 listing-thumb cache keying and eligibility, plus image signatures, download/cache honesty, async thumbnail result application and first-open cover vs cache-hit order |
| `image_slot_test` | 36 | card t_036c9bb4: stale-frame guard - the pinned decision table for every image slot (listing grid / detail cover / reader page): BLANK at a new-target load start, KEEP on a reader page turn (D1), APPLY only on success, HOLD_BLANK on failure under the intact D1 null-icon guard |
| `search_path_test` | 199 | D1 search path with v2.1.0 nhentai CDN normalization, English-only filtering and URL routing, and API-backed sort-toggle decisions |
| `app_settings_test` | 158 | G4 + v2.1.0 settings: hide-AI, English-only, theme and verbose-timing defaults, envelope round-trip, first-run materialization, all three setting keys through repeated commit/reload, unknown-key preservation, corruption policy, non-bool normalization, dirty-flag semantics |
| `v21_ui_test` | 31 | Pure UI contracts for menu options, status segments, hints and design behavior |
| `v22_ui_contract_test` | 106 | Options panel geometry, tabs and four-way navigation, surface-token matrix, focus-ring contrast, live theme copy, touch hit-testing and scroll gesture threshold |
| `credits_chord_test` | 22 | Hidden credits chord sequencing and entry guard |
| `menu_repeat_test` | 17 | D-pad list scrolling: immediate press, initial hold delay, steady repeats and release reset for both directions |
| `assets_manifest_test` | 52 | SD asset manifest validation and fallback path contract |
| `theme_palette_test` | 77 | Semantic theme tokens and contrast requirements |
| `net_queue_test` | 50 | D1 async job queue: worker thread, listing supersede, non-blocking poll, transport-error surfacing, abort/shutdown; + F1 low-speed guard boundary proof (t_8ab9a1fa, see below) incl. the t_356250aa completing-profile/curl-init checks |
| `reader_prefetch_test` | 8 | Bounded five-page look-ahead plan, cached-page skips, gallery-end clamp and long-gallery bound |
| `reader_prefetch_lifecycle_test` | 6 | First-successful-page gate, window retarget on page turns and session reset for a new gallery |
| `reader_prefetch_queue_test` | 23 | Shared queue integration: atomic retarget, stale-job cancellation, interactive priority, single-worker cap, and no queue eviction or growth |
| `test_pctl_gate` | 4 groups | C10 parental-controls gate decisions |
| `test_dialog_layout` | 405 | D2+E2 dialog geometry: 1280x720 containment, real side margins, button-row wrapping + G4 height-pass hint-bar clearance proof (integration t_e66a64c6: merged 10-option Category menu) + v2.1.0 12-option Options menu and the two verbatim ALL-mode sort-block dialog bodies (`searchpath::sortToggleFor`) |
| `text_fit_test` | 1586 | E2 header/status text fit: width/word-boundary/marker-floor guarantees over the longest real strings (see below); + F1 composed-line phase-bracket survival (t_8ab9a1fa, see below); + F1-rework pinned-real-TTF witness (t_356250aa) consuming the committed fixture with sha256 pins (t_d020d8f1) — retained as the UPPER-BOUND half of the contract (t_63fd27a8) |
| `text_fit_bridge_test` | 108 | F1 gate correction (t_63fd27a8): the same pinned-TTF witness corpus MEASURED THROUGH THE REAL RENDERER METRIC BRIDGE (real Plutonium `pu::ttf::Font` + its vendored SDL2_ttf layer + pinned FreeType/SDL2 builds on the pinned font binaries) — see below |
| `h0_font_audit_test` | 457 | t_6cad7efa icon-font audit: committed OFL subsets sha256-pinned, every pinned codepoint real-chain covered and measured at 27/37 px incl. baseline pairs and ink/advance bounds; fontTools cmap precheck recorded in docs/feature_design_v21.md appendix A; regenerate via tools/h0_font_subset.py (see pin caveat there) |

## Run

From the repo root, with any C++17 host compiler (MSYS2 UCRT64 / Linux g++):

```sh
mkdir -p build
g++ -std=c++17 -Wall -I include -I tests/host_stub \
    tests/site_eh_test.cpp source/site_eh.cpp -o build/site_eh_test
./build/site_eh_test tests/fixtures

g++ -std=c++17 -Wall -Wextra -I include \
    tests/persist_test.cpp source/persist.cpp -o build/persist_test
./build/persist_test tests/fixtures

g++ -std=c++17 -Wall -Wextra -I include -I tests/host_stub \
    tests/history_test.cpp source/history.cpp source/persist.cpp -o build/history_test
./build/history_test tests/fixtures

g++ -std=c++17 -Wall -Wextra -I include -I tests/host_stub \
    tests/download_test.cpp source/download.cpp source/site_eh.cpp \
    source/persist.cpp -o build/download_test
./build/download_test

g++ -std=c++17 -Wall -Wextra -I include -I tests/host_stub \
    tests/searches_test.cpp source/searches.cpp source/persist.cpp \
    source/search_path.cpp source/site_eh.cpp -o build/searches_test
./build/searches_test tests/fixtures

g++ -std=c++17 -Wall -I include -I tests/host_stub \
    tests/thumb_policy_test.cpp source/thumb_policy.cpp source/site_eh.cpp source/search_path.cpp \
    -o build/thumb_policy_test
./build/thumb_policy_test tests/fixtures

g++ -std=c++17 -Wall -Wextra -I include \
    tests/image_slot_test.cpp source/image_slot.cpp -o build/image_slot_test
./build/image_slot_test

g++ -std=c++17 -Wall -I include -I tests/host_stub \
    tests/search_path_test.cpp source/search_path.cpp source/site_eh.cpp \
    -o build/search_path_test
./build/search_path_test tests/fixtures

g++ -std=c++17 -Wall -I include -I tests/host_stub \
    tests/net_queue_test.cpp source/net_queue.cpp source/search_path.cpp \
    source/site_eh.cpp -o build/net_queue_test
./build/net_queue_test

g++ -std=c++17 -Wall -Wextra -I include \
    tests/reader_prefetch_test.cpp -o build/reader_prefetch_test
./build/reader_prefetch_test

g++ -std=c++17 -Wall -Wextra -I include \
    tests/reader_prefetch_lifecycle_test.cpp -o build/reader_prefetch_lifecycle_test
./build/reader_prefetch_lifecycle_test

g++ -std=c++17 -Wall -Wextra -I include -I tests/host_stub \
    tests/reader_prefetch_queue_test.cpp source/net_queue.cpp source/search_path.cpp \
    source/site_eh.cpp -o build/reader_prefetch_queue_test
./build/reader_prefetch_queue_test

g++ -std=c++17 -Wall -Wextra -I include -I tests/host_stub \
    tests/app_settings_test.cpp source/app_settings.cpp source/persist.cpp -o build/app_settings_test
./build/app_settings_test

g++ -std=c++17 -Wall -Wextra -I include \
    tests/text_fit_test.cpp -o build/text_fit_test
./build/text_fit_test tests/fixtures

bash tests/run_host_tests.sh   # pctl gate
```

Exit code 0 = all checks passed. `tests/host_stub/pu/ui/ui_Types.hpp` is a
minimal stand-in for Plutonium's UI types so `model.hpp` compiles off-device.

## Fixtures

`tests/fixtures/*` are verbatim anonymous captures of LIVE API responses,
frozen for determinism (all re-verified by sha256 on 2026-12-09):

| file | sha256 | source |
|---|---|---|
| lofi_search.html  | 204af803c6f4884486d409bab0450e4003d1c688791813f4391883cb20ab4e0b | e-hentai.org lo-fi search |
| lofi_gallery.html | 71d88ece88ed3b8a931ac4b96e1f0635bab97e0a21af2ffefef45c6b0ce8df70 | e-hentai.org lo-fi gallery grid |
| lofi_show1.html   | 7f1dbbce60bcd141567d3861624d32711259c9b06ed18d7fd1d229165393081e | e-hentai.org lo-fi show page |
| eh_lofi_tag_yuri.html | 347ee3c35a5881f11fe45d55766ba16ff7c1974ec91ccab439e5dcfeaf049555 | e-hentai.org `tag:yuri` lo-fi search (D1, 2026-12-09) |
| eh_lofi_empty.html | eda57c9f47ff23d442ca903d274df06476cb58e20ba435a83c2c051a313c311c | e-hentai.org lo-fi search, zero results (D1, 2026-12-09) |
| nh_search_yuri.json | f0a436ef6d1eea14b62297d162c041bc6d6388ca319d811a1d4b41a95db23a32 | nhentai.net `/api/v2/search?q=yuri` (D1, 2026-12-09) |
| nh_search_empty.json | f2cac67499dbb54c4fdd83d7ef901ccd2aed20db2c5904792b324cb94a711e24 | nhentai.net `/api/v2/search`, zero results (D1, 2026-12-09) |
| nh_tagged.json | 4269b29ead89fece5f4623038f118ed8473bd7e7714d5e7e4b7c109066c15b20 | nhentai.net `/api/v2/galleries/tagged` (D1, 2026-12-09) |
| nh_detail.json | 14cf1953f0cac4fcbc3f7386bb5a62ac159a8cce760e4d0e23ed1819bd3bed53 | nhentai.net `/api/v2/galleries/{id}` (D1, 2026-12-09) |

Known expected values baked into the tests (cross-checked with Python
`calendar.timegm` and the live pages): first fixture row gid `4390306`,
token `9d0af4691c`, 40 pages, posted `2026-12-08 21:15 UTC` = epoch
`1796764500`; footer pagination cursor `4390176` (the `<head>` canonical
link carries a different `next=4390307` decoy — the test guards against
parsing the wrong one); gallery grid page tokens `be131f9254` (p1) and
`35ba948c81` (p2, cross-checked against the show page's Next-Page link).

The live end-to-end behavior (cursor replay across pages, grid-page token
fetching with clamp detection, short-TTL signed URL resolution + download)
was additionally verified against the live site on 2026-12-08 — see the
branch's commit message for the probe transcript summary.

## C8-fix coverage (t_c1af1465)

The suite also unit-tests the pure helpers the C8-fix added to
`source/site_eh.cpp` (no fixtures needed):

* **pacing** — `throttleSleepMicroseconds()`: the exact sleep decision both
  `HttpAdapterBase::throttle()` and the new `ISiteAdapter::pace()` seam use,
  including a simulated open-gallery flow proving the signed image GET from
  `web::downloadFile()` is paced behind show/grid-page resolution instead of
  firing back-to-back (review finding 1).
* **cache-first** — `cacheExtensions()` / `cacheCandidates()` /
  `findCachedPath()`: the lookup strategy `web::getPath()` now runs BEFORE
  any remote URL resolution — cached pages/thumbs are found offline, probe
  order is deterministic, thumb/page slots never collide, and every
  extension `extFromUrl()` can write is covered by the probe (review
  finding 2).

## G3: listing-thumbnail unification (t_50b5ae3b)

`thumb_policy_test.cpp` proves the pure listing-thumbnail policy
(`include/thumb_policy.hpp` / `source/thumb_policy.cpp`) that the RichMenu
icon gate now consumes (docs/feature_design_v2.md section 2). Cache keying:
the shared "1t" slot base rule (never colliding with reader-page slots), the
per-site cache dirs (one source of truth shared with `site::siteDir`), the
extension selection via `extFromUrl` (double extensions, `.jpeg` alias,
query strings, casing, `.webp` fallback), and the probe/downloader agreement
(the path the downloader writes is exactly the path `findCachedPath` probes,
and every written extension is a probe target). Fallback decisions:
eligibility mirrors the adapter `thumbnailUrl()` capability per site (e-hentai
thumb-URL rows and page-1 chain rows; nhentai v2 path plus the legacy scheme
with the UNSUPPORTED guard), ineligible rows are TEXT_ONLY (zero requests,
the graceful text fallback), the stale-cache-for-ineligible-row edge is
covered, and fixture-parity checks prove every row the shipping parsers emit
(lo-fi search + nh v2 search fixtures) is eligible for the async fill path.
The image application-order extension pins supported image signatures,
rejects transport/HTTP/HTML failures before cache writes, and reproduces the
nhentai first-open detail-to-cover result sequence followed by a valid cache
hit on re-entry.

## D2: dialog layout geometry (t_b474c6f7) + E2 margins (t_799bba28) + G4 height pass (t_cee55378)

`test_dialog_layout.cpp` proves the Category-modal fix with coordinates: it
includes the exact pure computation that ships on-device
(`Plutonium/Plutonium/include/pu/ui/ui_DialogLayout.hpp`, applied to the
pinned submodule by `tools/apply_plutonium_patch.sh` — wired into both the
Makefile and this directory's runner) and asserts that for every real
in-app dialog the dialog rect, every option rect and every option-text rect
are fully contained in 1280x720 under conservative font-metric bounds
(1.0 px/pt advance, 1.5x line height — an over-estimate, so on-device
containment is strictly stronger), and that the pre-patch 1920x1080
constants demonstrably violated 1280x720 (root cause).

The E2 extension (card `t_799bba28`, owner report: "the options menu is
also quite big") proves the `comicnx-e2-patch` revision on the longest real
strings: every real dialog keeps the shipping `DefaultMinSideMargin` (64 px)
to both surface edges; the Category modal's button row (including its
longest real button label `popular-toggle`) stays inside the width cap
(the comfort pass shrinks the spacing; the row wrapped to two lines when
G1 added `history` and to three when the G4 rework added `hide-ai-toggle`);
a 5x-longest-label stress dialog exercises the wrap safety net when the
text alone exceeds the cap; and the longest real ERROR status string,
fitted through the shipped header band, stays marked and inside the
logo-clear band. The pre-E2 cases run with `min_side_margin = 0` (the
D2-era bare clamp), so their geometry is unchanged by the E2 patch.

The G4 rework extension (card `t_cee55378`, merged 7-option Category
modal) proves the `comicnx-g4rework-patch` revision: the
`Metrics::hint_bar_reserve` field (the patched Dialog constructor sets
`DefaultHintBarReserve = 44`, the footer hint bar band) bounds a CENTERED
dialog's height at surface_height - 2*reserve, and when the computed
height would violate that budget the four VERTICAL spacing metrics shrink
proportionally (horizontal packing, the wrap rule and the row count are
untouched). The merged modal wraps to THREE rows under the conservative
bounds and its pre-rework 690 px height put the bottom edge 29 px into
the hint bar zone; case 5 proves the shipping geometry clears the bar
(bottom 675 <= 676), that reserve = 0 reproduces the pre-rework geometry,
and that a dialog already inside the reservation is left pixel-identical.
The base harness mirrors the shipping constructor (reserve 44); the E2
pins expect three rows.

## E2: header/status text fit (t_799bba28)

`text_fit_test.cpp` proves the pure `textfit::fitLineToWidth`
(`include/text_fit.hpp`) that every header/status line now goes through
before rendering (device report v1.3.1: the network-error status line and
long queries clipped mid-word at both screen edges and ran behind the
top-left logo). Over the longest real strings (longest ERROR status line:
64-char tag + longest status message + 80-char capped detail + hints; the
device-screenshot fragment family; multi-word query stress) under
conservative AND realistic-upper-bound AND adversarial non-monotone width
models it proves: G1 the fitted result always fits the band (identity when
the line fits); G2 cuts land at word boundaries with a `...` marker (the
degenerate character fallback only when no whole word fits — verified as a
precondition, with independent maximality witnesses); G3 the result is
never silently empty while the marker fits; plus the band-geometry proof
(a centered text of width <= 1000 px never reaches the logo zone nor a
screen edge — for every width), hard mirrors of the device geometry
constants, and no-over-truncation of typical headers under the realistic
model. The device passes the real TTF metrics as the width callback, so
the on-device fit is exact (model-bridging note in the test header).

## F1: composed-line bracket survival + low-speed guard boundary (t_8ab9a1fa)

Device truth (v1.3.2 hardware): the composed ERROR line (header + '  [' +
message + ': ' + detail + ']') is wider than the logo-clear band, so E2's
plain fit cut it at a word boundary BEFORE E1's phase-timing bracket could
display — the one diagnostic that pins which transport phase failed (DNS
was proven working by the owner's resolver log; only the bracket can say
whether the failure is TCP, TLS, first byte or the guard itself).

What ships (all pure + host-proven): swurl appends the phase bracket as a
SINGLE token (`[d<dns>,c<tcp>,t<tls>,f<first-byte>,T<total>,#<code>]`,
whole seconds, worst realistic 27 chars); `textfit::fitLineWithProtected`
guarantees — for ANY width function, so for the real TTF metrics the device
passes — that whenever the bracket alone fits the band, the rendered line
contains it WHOLE: the bracket goes first, decoration is word-boundary
fitted behind it (diagnostic survival beats decoration). No-token lines
behave exactly as before (determinism checks pin this). The suite proves
survival for the device screenshot line, the 64-char-tag longest string,
the multi-word query and a realistic guard-fired line under all three
width models.

Audit results folded into the code: the swurl `curl_easy_init` failure
path now populates `response.transportError` (before, a transport failure
there was misclassified as HTTP_ERROR(0) with no bracket — classification
reads transportError.empty()); every other classified-failure path already
collects getinfo timings before cleanup (single funnel, code-reviewed).
F1-rework (t_356250aa, review finding 3): no CURL handle can exist on the
init-failure path, so getinfo timings are physically impossible there —
the path instead carries an explicit protected token `Unable to
initialize CURL [t/n,#2]` (`t/n` = timings unavailable, no handle; `#2` =
CURLE_FAILED_INIT, the documented init-failure code in the shipped curl
7.69.1 headers, verified in the vendored `curl/curl.h`). With that token
the all-classified-failure bracket contract holds literally: every
classified-failure detail ends token-bracketed, and `net_queue_test` pins
the exact composed detail while `text_fit_test` proves the token survives
the header fit.

Low-speed guard boundary (the second question, answered from mechanism,
then pinned with exact numbers — t_356250aa audit): curl (>= 7.53,
devkitPro ships 7.69.1) aborts when the momentary — 5 s moving-average —
transfer speed stays below the limit for the window. The
v1.3.0-completing device profile (few-KB payloads done in minutes = tens
of B/s average) sat under 256 B/s for whole 60-s windows, so the old
boundary aborted slow-but-COMPLETING transfers, not just stalls. The
shipped boundary is 32 B/s / 60 s window. Stated without overclaim:
sustained sub-32 B/s moving average for a full 60 s window DOES still
abort, including progressing transfers — that is the guard's designed
job and the suite pins it. What the rework pins instead is the
completing profile itself: pinned bound 6144 B over 180 s = 34.1 B/s
steady, above the configured 32 B/s boundary, so the completing profile
survives at its observed rate; genuine zero-progress stalls still abort
at ~60 s. The remaining budgets are unchanged and bound dead hosts, not
slow-but-progressing transfers: connect timeout 30 s
(`CURLOPT_CONNECTTIMEOUT`), total timeout 300 s (`CURLOPT_TIMEOUT`), and
the shutdown path (`netq::shutdown()` drops queued jobs and the
progress-callback abort flag cuts an in-flight transfer short, pinned by
the pre-existing queue checks).

## F1-rework: pinned real-TTF witness (t_356250aa, review finding 1)

The original F1 host proof ran only synthetic width models (and skipped
corpus lines whose token exceeded the band). The rework adds a
NON-VACUOUS witness measured from real font binaries through the same
metric family the device path uses (`GetTextWidth(MakeDefaultFontName(40),
…)` → FreeType at 40 px). The on-device `DefaultFont@40` slot is the Switch
system shared font whose binary lives on hardware, so the host witness
measures the pinned public archives below via `tools/f1_ttf_witness.py`
(`uv run --with fontTools python tools/f1_ttf_witness.py`, run from the
repo root; it downloads the archives, verifies their sha256, and regenerates
`ttf_witness.json` in the cwd — the committed copy is
`tests/fixtures/ttf_witness.json`):

| pinned font | source archive (sha256) | role |
|---|---|---|
| Roboto Regular (Roboto-Regular.ttf from `roboto-android.zip`) | `https://github.com/googlefonts/roboto/releases/download/v2.138/roboto-android.zip` = `c825453253f590cfe62557733e7173f9a421fff103b00f57d33c4ad28ae53baf` | closest public analogue of the shared font |
| DejaVu Sans (DejaVuSans.ttf from `dejavu-fonts-ttf-2.37.tar.bz2`) | `https://github.com/dejavu-fonts/dejavu-fonts/releases/download/version_2_37/dejavu-fonts-ttf-2.37.tar.bz2` = `fa9ca4d13871dd122f61258a80d01751d603b4d3ee14095d65453b4e846e17d7` | decisively wider cross-check bound |

Per-glyph values are conservative UPPER BOUNDS: max(advance width,
outline right edge) scaled 40/upem, +1 px per glyph of FreeType-rounding
slack — fits proven under these bounds are at least as strong as fits
proven under exact metrics. `text_fit_test` consumes both tables from the
committed generator output `tests/fixtures/ttf_witness.json` — byte-for-
byte the tool's output, with each archive's sha256 asserted against the
pin above before any measurement — and asserts, for BOTH fonts: every
witness token measures > 0 and <= the 1000 px band (worst-realistic
perform bracket 505/599 px, guard-fired boundary 436/521 px, init-failure
`[t/n,#2]` 132/161 px, roboto/dejavu), every composed corpus line
measures OVER the band so the survival branch genuinely engages, and the
exact `fitLineWithProtected` output fits the band while retaining the
whole token. There is no skip path: a missing fixture, a sha256 pin
mismatch, a token above the band, a zero measurement or a lost token FAILS
the suite (that non-vacuity was the review finding).

Exact-font exception (t_d020d8f1, contract-decision record): the on-device
`DefaultFont@40` slot is the Switch system shared font, resolved at runtime
through the pl service (`plGetSharedFontByType`); no binary for it exists in
the repo or the devkitPro toolchain (both searched 2026-12-11), so the exact
console font cannot be measured on this host. The pinned analogues are
therefore the honest reproducible ceiling (Roboto = closest match and bound
font, DejaVu = wider cross-check), and the device-run phase bracket is the
empirical verifier for the console-font case.

## F1 gate correction: bridge-measured witness (t_63fd27a8)

`text_fit_bridge_test.cpp` fixes the re-review finding that the pinned
witness above consumed fontTools side tables through a synthetic
`tableWidthFn`: it MEASURES the same witness corpus (worst-realistic bracket,
guard-boundary, init-failure tokens, composed lines) THROUGH THE REAL
RENDERER METRIC BRIDGE — `GetTextWidth -> GetTextDimensions ->
pu::ttf::Font -> SDL_ttf -> FreeType` — with the pinned analogue fonts loaded
as real binaries through the real `pu::ttf::Font` path at pixel size 40.
Which parts are real code and which are documented host mirrors:

- REAL, compiled from the tree: `Plutonium/Plutonium/source/pu/ttf/ttf_Font.cpp`
  and `Plutonium/Plutonium/source/pu/sdl2/sdl2_CustomTtf.c` (Plutonium's own
  vendored SDL2_ttf layer — this is the exact SDL_ttf node of the on-device
  chain), plus the real headers `pu/ttf/ttf_Font.hpp`,
  `pu/sdl2/sdl2_Types.hpp`, `pu/sdl2/sdl2_CustomTtf.h`, `pu/ui/ui_Types.hpp`
  (so `MakeDefaultFontName` is the shipping function).
- REAL, vendored pinned upstream builds fetched by
  `tests/host_bridge/build_bridge.sh` (sha256 pins verified before any build;
  same upstream versions as the devkitPro portlibs the Switch build links,
  checked 2026-12-11): FreeType 2.13.3
  (sha256 `0550350666d427c74daeb85d5ac7bb353acba5f76956395995311a9c6f063289`,
  compression backends off — the pinned `.ttf`s contain no compressed streams)
  and SDL2 2.28.5 (sha256 `332cb37d0be20cb9541739c61f79bae5a477427d79ae85e352089afdaf6666e4`,
  static; provides the RWops plumbing `SDL_RWFromMem`/`TTF_OpenFontRW` use).
- Documented mirrors: the font-name registry plus `AddFont`/
  `GetTextDimensions`/`GetTextWidth` bodies are copied verbatim from
  `render_Renderer.cpp` (~lines 296–352) because that file as a whole drags
  the graphics backend into a host link; `tests/host_bridge/shim/` provides
  only the libnx typedef header and compile-only `SDL2_*` headers whose
  symbols the compiled chain never calls.
- The pinned font binaries are committed as fixtures
  (`tests/fixtures/fonts/roboto-regular.ttf` = sha256
  `797e35f7f5d6020a5c6ea13b42ecd668bcfb3bbc4baa0e74773527e5b6cb3174`,
  `tests/fixtures/fonts/dejavu-sans.ttf` = sha256
  `7da195a74c55bef988d0d48f9508bd5d849425c1770dba5d7bfc6ce9ed848954`),
  byte-identical to what `tools/f1_ttf_witness.py` extracts from the pinned
  archives above (the regenerated fixture re-verifies this on every run).

Assertions (per pinned font, for every corpus line — no skip path): the
committed binary's sha256 equals the fixture pin equals the generator pin;
every witness token measures > 0 and <= the 1000 px band THROUGH THE BRIDGE;
every composed line measures OVER the band THROUGH THE BRIDGE (survival
branch engaged); the exact `fitLineWithProtected` output under the bridge
callback fits the band and retains the whole token; and the bridge
measurement stays <= the retained fontTools upper bound (that is the whole
point of the bound). The documented console-shared-font exception
(`plGetSharedFontByType` runtime slot, binary on hardware only) stands
unchanged — no on-device claims. Requirements on the run host: a C/C++
compiler, `cmake` + `ninja` (auto-bootstrapped via `uv` if absent), a working
`pkg-config`/`pkgconf`, and network for the first run's pinned downloads
(cached under `.bridge_vendor/`). On this host: `CXX=/c/msys64/ucrt64/bin/g++.exe`.

## run_host_tests.sh — one command for every suite

`tests/run_host_tests.sh` applies the Plutonium patch, then builds and runs
ALL host suites (pctl gate, dialog layout, text fit, site_eh parser) with
any C++17 host compiler and exits non-zero if any suite fails:

```sh
bash tests/run_host_tests.sh
```
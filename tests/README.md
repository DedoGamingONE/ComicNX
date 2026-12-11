# Host-side tests

Host-side suites, all pure C++17 + std (no libnx/swurl/Plutonium on the
tested paths — the exact code that ships on the Switch):

| suite | checks | covers |
|---|---|---|
| `site_eh_test` | 533 | E-Hentai lo-fi parser + C8-fix pacing/cache helpers |
| `search_path_test` | 87 | D1 search path: URL builders, `tag:` syntax, recorded API bodies through the shipping mappers, failure classification, detail merge, EH live tag-search parse |
| `net_queue_test` | 38 | D1 async job queue: worker thread, listing supersede, non-blocking poll, transport-error surfacing, abort/shutdown; + F1 low-speed guard boundary proof (t_8ab9a1fa, see below) |
| `test_pctl_gate` | 4 groups | C10 parental-controls gate decisions |
| `test_dialog_layout` | 266 | D2+E2 dialog geometry: 1280x720 containment, real side margins, one-line button row (see below) |
| `text_fit_test` | 1514 | E2 header/status text fit: width/word-boundary/marker-floor guarantees over the longest real strings (see below); + F1 composed-line phase-bracket survival (t_8ab9a1fa, see below) |

## Run

From the repo root, with any C++17 host compiler (MSYS2 UCRT64 / Linux g++):

```sh
mkdir -p build
g++ -std=c++17 -Wall -I include -I tests/host_stub \
    tests/site_eh_test.cpp source/site_eh.cpp -o build/site_eh_test
./build/site_eh_test tests/fixtures

g++ -std=c++17 -Wall -I include -I tests/host_stub \
    tests/search_path_test.cpp source/search_path.cpp source/site_eh.cpp \
    -o build/search_path_test
./build/search_path_test tests/fixtures

g++ -std=c++17 -Wall -I include -I tests/host_stub \
    tests/net_queue_test.cpp source/net_queue.cpp source/search_path.cpp \
    source/site_eh.cpp -o build/net_queue_test
./build/net_queue_test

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

## D2: dialog layout geometry (t_b474c6f7) + E2 margins (t_799bba28)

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
to both surface edges; the Category modal's full button row — including the
longest real button label `popular-toggle` — sits on ONE line inside the
width cap (comfort pass); a 5x-longest-label stress dialog exercises the
wrap safety net when the text alone exceeds the cap; and the longest real
ERROR status string, fitted through the shipped header band, stays marked
and inside the logo-clear band. The pre-E2 cases run with
`min_side_margin = 0` (the D2-era bare clamp), so their geometry — and
their original 123 checks — are unchanged by the E2 patch.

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

Low-speed guard boundary (the second question, answered from mechanism):
curl (>= 7.53, devkitPro ships 7.69.1) aborts when the momentary — 5 s
moving-average — transfer speed stays below the limit for the window. The
v1.3.0-completing device profile (few-KB payloads done in minutes = tens
of B/s average) sits under 256 B/s for whole 60-s windows, so the guard
aborted slow-but-COMPLETING transfers, not just stalls. The shipped
boundary moves 256 -> 32 B/s (window 60 s, connect 30 s, total 300 s all
unchanged — they bound dead hosts, not slow-but-progressing transfers);
`swurl/include/Swurl/StallGuard.hpp` is the pure single source of truth,
and the checks above pin the corrected boundary (completing profiles
survive, genuine zero-progress stalls still abort at ~60 s).

## run_host_tests.sh — one command for every suite

`tests/run_host_tests.sh` applies the Plutonium patch, then builds and runs
ALL host suites (pctl gate, dialog layout, text fit, site_eh parser) with
any C++17 host compiler and exits non-zero if any suite fails:

```sh
bash tests/run_host_tests.sh
```
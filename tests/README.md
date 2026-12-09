# Host-side tests

`site_eh_test` unit-tests the E-Hentai lo-fi parser (`source/site_eh.cpp`) —
the exact C++ that ships on the Switch. The parser module is pure std C++
(no libnx/swurl/Plutonium), so it builds and runs on any host toolchain.

## Run

From the repo root, with any C++17 host compiler (MSYS2 UCRT64 / Linux g++):

```sh
mkdir -p build
g++ -std=c++17 -Wall -I include -I tests/host_stub \
    tests/site_eh_test.cpp source/site_eh.cpp -o build/site_eh_test
./build/site_eh_test tests/fixtures
```

Exit code 0 = all checks passed. `tests/host_stub/pu/ui/ui_Types.hpp` is a
minimal stand-in for Plutonium's UI types so `model.hpp` compiles off-device.

## Fixtures

`tests/fixtures/*.html` are verbatim anonymous captures of live
`e-hentai.org` lo-fi pages from 2026-12-08 (C8-design card t_82f50250,
evidence probes P4/P5 re-verified on the C8-impl branch), frozen for
determinism:

| file | sha256 |
|---|---|
| lofi_search.html  | 9190dd556f0bece597b07e90f892f72f0232c67fabb91dff5b62cb5c861c5a95 |
| lofi_gallery.html | 71d88ece88ed3b8a931ac4b96e1f0635bab97e0a21af2ffefef45c6b0ce8df70 |
| lofi_show1.html   | 7f1dbbce60bcd141567d3861624d32711259c9b06ed18d7fd1d229165393081e |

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

## D2: dialog layout geometry (t_b474c6f7)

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

## run_host_tests.sh — one command for every suite

`tests/run_host_tests.sh` applies the Plutonium patch, then builds and runs
ALL host suites (pctl gate, dialog layout, site_eh parser) with any C++17
host compiler and exits non-zero if any suite fails:

```sh
bash tests/run_host_tests.sh
```
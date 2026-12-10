# ComicNX

NSFW comic-browser for your Nintendo Switch.

Browse galleries from **E-Hentai** (the default site) or **nhentai**, open
them in a fullscreen page reader, and find comics by full text or tag —
with pages cached on the SD card so re-reads work offline.

> **NSFW warning:** this is an adult-content comic browser. Content comes
> from the sites you browse; there is no built-in content filter.

## Revival

This repository is a fork of the original, now-archived [ComicNX](https://github.com/HookedBehemoth/ComicNX) by __HookedBehemoth__. It is being revived on the modern [devkitPro](https://devkitpro.org/) toolchain (devkitA64 + libnx) so the project can be maintained and built again, with the original work, credit and GPLv2 licensing preserved.

The legacy `nhentai.net/api/galleries/*` endpoints were retired by nhentai (HTTP 403 "Use new API"), which broke the homepage (issue #11). The parser now speaks the [nhentai v2 API](https://nhentai.net/api/v2/docs): reshaped list/search/tagged endpoints plus a lazy gallery-detail fetch (`/api/v2/galleries/{id}`) when a comic is opened, extension-derived file types with WEBP support, and cover images from the thumb CDN hosts. Anonymous API access works today; if its rate limits tighten, drop an API key into `sdmc:/switch/ComicNX/api_key.txt` and it will be sent as the sanctioned `Authorization: Key <your-api-key-here>` header.

## Features

Original browser (2019, HookedBehemoth):

* Rich-menu gallery browser with a paginated cover grid and page counter
* Category modes: `all`, full-text `search` (software keyboard), and a
  popular/recent toggle for search results
* Comic detail view: cover, title, page count, relative upload time, and
  the comic's tag list with language flags (JP/CN/UK/US)
* Tag search by picking a tag from a comic's tag list
* Page reader with lazy loading, on-the-fly scaling and image flip
  (rotate), pages cached per comic on the SD card
* Parental-controls check at startup (Switch library-applet auth)

Revival additions (2026):

* **Homepage fix — nhentai v2 API parser** (issue #11): the nhentai parser
  was migrated to the v2 API after the legacy endpoints started returning
  HTTP 403, with a lazy gallery-detail fetch on open, WEBP support and
  cover images from the thumb CDN hosts
* **Second site — E-Hentai** (issue #8): e-hentai's anonymous lo-fi surface
  behind a per-site adapter seam (`site::ISiteAdapter`), switchable at any
  time from the options dialog (`site`); e-hentai is the default site.
  Includes request pacing (~1 req/s) and cache-first page reads
* **Manual tag search** (issue #5): type any tag name with the software
  keyboard from the options dialog (`tag-search`), expressed as a
  `tag:<name>` search query
* **On-screen button hints** (original issue HookedBehemoth/ComicNX#6): a
  hint bar at the bottom of every screen lists the buttons usable there
* **Parental-controls fail-open fix** (issue #10): the gate now blocks only
  when restrictions are provably enabled, temporarily locked and rejected
  with a normally-completed applet verdict; query failures fail open, and
  every step is logged to `sdmc:/switch/ComicNX/pctl_debug.log`
* **Modern toolchain build**: revived on devkitA64/libnx with the Plutonium
  submodule bumped to current upstream and swurl vendored in-tree (see
  [Building](#building))
* **Host-side unit tests** for the pure-logic modules (`tests/`), runnable
  without a Switch toolchain

## Installation

1. Get a `ComicNX.nro` (build it yourself — see below — or take one from a
   build artifact/release of this repository).
2. Copy `ComicNX.nro` to the `/switch/` folder on your SD card root
   (e.g. `sdmc:/switch/ComicNX.nro`).
3. Launch it from your homebrew loader of choice (hbmenu, applet mode, or a
   title override).

The app creates its data directory `sdmc:/switch/ComicNX/` on demand:

* `comics/<site>/<id>/` — cached gallery pages (offline re-reads)
* `api_key.txt` — optional nhentai API key (see below)
* `pctl_debug.log` — parental-controls gate debug log

### Optional: nhentai API key

Anonymous nhentai API access works today. If its rate limits ever tighten,
put your key in `sdmc:/switch/ComicNX/api_key.txt`; it is sent as the
sanctioned `Authorization: Key <your-api-key-here>` header on API requests.

## Controls

Every screen shows its own button hints at the bottom (revival addition,
original issue #6). Summary:

| Screen                    | Button                          | Action                                     |
|---------------------------|---------------------------------|--------------------------------------------|
| Main (gallery grid)       | Left/Right (d-pad, ZL/ZR, L/R)  | Previous/next page                         |
|                           | A                               | Open the selected comic                    |
|                           | X                               | Options dialog: all / search / popular-toggle / tag-search / site |
|                           | B                               | Exit (asks for confirmation)               |
|                           | + / −                           | Quit immediately                           |
| Detail                    | R or X (also Right/ZR)          | Read from the first page                   |
|                           | L (also Left/ZL)                | Read from the last page                    |
|                           | A                               | Search the highlighted tag                 |
|                           | B                               | Back to the gallery grid                   |
| Reader                    | Up/Left, Down/Right             | Previous/next page (leaves at the ends)    |
|                           | X                               | Rotate/flip the page image 90°             |
|                           | B                               | Back to the detail view                    |
| Parental-controls fail    | B or + / −                      | Quit                                       |
|                           | X                               | Retry the check                            |

Dialogs use the standard Plutonium controls: A selects, B cancels.

Notes:

* Text input (search, manual tag search) uses the Switch software keyboard
  (swkbd), which needs a CFW that reserves enough applet memory — at least
  Atmosphère 0.9.3+, or use `titleoverride`. The app tells you if memory is
  depleted.
* The parental-controls check only engages when the console has Switch
  parental restrictions configured; otherwise it is a no-op (and fails open
  on unexpected applet errors).

## Building

Requirements:

* [devkitPro](https://devkitpro.org/) with **devkitA64**, **libnx** and the
  Switch port libraries (curl, SDL2, freetype, harfbuzz, mbedtls, …).
  Known-good toolchain: devkitA64 r30 / gcc 16.1 / libnx 4.12.
* Submodules: `Plutonium` ([XorTroll/Plutonium](https://github.com/XorTroll/Plutonium))
  is the only submodule, pinned to current upstream master (`c98c7e1`).
  `swurl` is **no longer a submodule**: it is vendored in-tree (pinned
  `dc6435f` of the skyformat99/Swurl mirror, since the atlasnx org is gone)
  and built as `libSwurl` — the libcurl-based HTTP layer the app uses for
  all network I/O.

```sh
git clone --recurse-submodules https://github.com/DedoGamingONE/ComicNX.git
cd ComicNX
make            # builds Plutonium, then swurl, then the app
```

The result is `out/ComicNX.nro` (plus `out/ComicNX.nacp`). `make clean`
removes all build artifacts.

Host-side tests (no devkitPro needed):

```sh
bash tests/run_host_tests.sh    # parental-controls gate decision logic

# E-Hentai lo-fi parser suite (see tests/README.md):
mkdir -p build
g++ -std=c++17 -Wall -I include -I tests/host_stub \
    tests/site_eh_test.cpp source/site_eh.cpp -o build/site_eh_test
./build/site_eh_test tests/fixtures
```

## Licensing

This software is licensed under the terms of the GPLv2.

## Credits

* __HookedBehemoth__ for the original [ComicNX](https://github.com/HookedBehemoth/ComicNX) project.
* __DedoGamingONE__ for maintaining the current fork (the app's `.nacp` author and User-Agent identify the current owner; original authorship is credited above).
* __switchbrew__ for the [libnx](https://github.com/switchbrew/libnx) project and the extensive [documentation, research and tool development](http://switchbrew.org) pertaining to the Nintendo Switch.
* __devkitPro__ for the [devkitA64](https://devkitpro.org/) toolchain and libnx support.
* __atlasnx__ for [Swurl](https://github.com/AtlasNX/Swurl) and [some util methods](https://github.com/AtlasNX/Kosmos-Updater/blob/master/source/FileManager.cpp#L58)
* __XorTroll__ for [Plutonium](https://github.com/XorTroll/Plutonium/)
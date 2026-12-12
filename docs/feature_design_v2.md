# ComicNX v2.0.0 feature design (G0)

Status: G0 design spec for board card t_5949d7b3 (wrong-board redo of archived
t_e5086a51). This document is the single shared schema source for the v2.0.0
feature cards G1 (persistence + read history), G2 (saved searches), G3
(thumbnails), G4 (hide-AI toggle), G5 (download manager). Downstream cards
implement against this spec; they do not fork it.

Baseline: canonical repo github.com/DedoGamingONE/ComicNX, branch
`t_5949d7b3` off `master` at tag `v1.3.3` (`350b3b63a22bc6fa5acaa46d60b9c263b837e311`).

All mechanism claims about live sites were probed anonymously on 2026-12-11
with the shipped User-Agent (`ComicNX/1.3.3 ...`); raw captures are listed in
the evidence appendix.

---

## 0. Shared conventions

- **Seam discipline.** Everything site-specific stays behind `site::ISiteAdapter`
  (`include/site.hpp`). New pure logic goes into host-compilable modules
  (the `search_path` / `site_eh` pattern: pure C++17 in, model out, no
  libnx/swurl/Plutonium runtime dependency) and is covered by host suites
  under `tests/` before device time.
- **Pacing.** Every outbound request goes through the per-adapter throttle
  (`ISiteAdapter::pace()` / `HttpAdapterBase::throttle()`), e-hentai fixed at
  ~1 req/s (`minRequestIntervalSeconds() == 1.0`). Nothing in v2.0.0 may
  raise the rate; async bulk work shares the same adapter pacing state as
  interactive work (C8-fix rule: resolution and download are paced by the
  same per-adapter state).
- **Storage root.** All persistent state lives under `sdmc:/switch/ComicNX/`.
  Existing occupants: `api_key.txt`, `pctl_debug.log`, `comics/<site>/<id>/`
  (per-gallery image cache; site dirs from `site::siteDir`: `nhentai`,
  `ehentai`). v2.0.0 adds only the JSON state files and the `thumbs/` dir
  defined below. Nothing new is written outside the root.
- **JSON library.** Vendored rapidjson (`include/rapidjson`), already used by
  the pure `search_path` module. No new dependency.

## 1. Persistence layer and shared JSON schema (G1 lands the layer; G2, G4, G5 build on it)

### 1.1 Module shape

New pure module `include/persist.hpp` / `source/persist.cpp` (+ host suite
`tests/persist_test.cpp`):

- Pure half (host-tested): parse/serialize of the envelope below against
  recorded byte fixtures; schema validation; ordering, dedupe, and cap rules;
  corruption policy decisions.
- Device half (thin): read file, hand bytes to the pure parser; atomic write
  on commit. All device writes go through one function,
  `persist::commit(storeName)`; nothing else writes the state files.

### 1.2 Files and envelope

One file per store under `sdmc:/switch/ComicNX/`:

| file | store | written by | read by |
|---|---|---|---|
| `history.json` | read history | G1 | G1 |
| `searches.json` | saved searches | G2 | G2 |
| `settings.json` | toggles (incl. hide-AI) | G4 | G4 |
| `downloads.json` | download manifest | G5 | G5 |

Shared envelope (identical shape for all four files):

```json
{
  "schema": 1,
  "items": [ ... ]
}
```

Rules (pure, host-tested):

- `schema` is an integer. Loader accepts `schema == 1` only; a file whose
  `schema` is missing, non-integer, or greater than 1 loads as EMPTY and is
  flagged DIRTY so the next commit rewrites it in the current schema (the
  original bytes are kept as `<file>.bad.<n>` before rewrite, one backup per
  distinct corruption event per session).
- Any parse error or unreadable file likewise loads as EMPTY + DIRTY; the app
  never crashes on state-file corruption and never silently truncates a file
  it could not parse.
- `items` arrays are newest-first: inserts go at index 0. Loads keep stored
  order after the first normalize (sort by `ts` desc, stable).
- Timestamps `ts` are unix seconds (int64) from `time(0)`; an unset Switch RTC
  stores whatever the clock says and the UI sorts relatively, never absolutely.
- Strings are UTF-8, already entity-decoded at parse time (e-hentai titles come
  from `eh::decodeEntities`; nhentai titles from the v2 mapper).
- Caps (pure, enforced on insert): history 1000 items, searches 100 items,
  downloads uncapped. Overflow drops from the tail (oldest).

Commit policy: writes happen on commit points (view exits, explicit saves, app
exit) and never on the render thread; state files are small (< 256 KB worst
case at cap), so a full rewrite per commit is fine and keeps the layer atomic
(write `X.tmp`, `rename()` over `X`; both are available via the existing
devkitA64 FS shim used by `source/fs.cpp`).

### 1.3 Record shapes (per-file item schemas)

`history.json` (read history, G1). One item per gallery, deduped on
`(site, id)`; re-opening an existing gallery moves its item to index 0 with a
fresh `ts` (it does not add a duplicate):

```json
{
  "site": "e-hentai",            // siteName()-style: "e-hentai" | "nhentai"
  "id": "4398039",               // e-hentai gid / nhentai gallery id (string)
  "token": "1a2b3c",             // e-hentai gallery token; omitted for nhentai
  "media_id": "2388209",         // nhentai media id; omitted for e-hentai
  "title": "Gallery Title",
  "ts": 1797012345
}
```

The `token` / `media_id` replay fields are load-bearing: the existing open path
(needs `model::comic.token` for e-hentai and `mediaId` for nhentai) must be
able to reopen a gallery from a history entry alone, with no listing state.

`searches.json` (saved searches, G2). One item per saved search; deduped on
`(site, mode, query)`:

```json
{
  "site": "e-hentai",
  "mode": "search",              // "search" | "tag" (manual tag search included)
  "query": "hot+spring",         // normalized wire format, '+'-separated, as
                                  // normalizeInput/manualTagQuery produce it
  "tag_id": null,                 // >= 0 when mode == "tag" and a picked tag
                                   // (nhentai id or eh FNV hash) exists
  "ts": 1797012345
}
```

Loading a search fills MainLayout's mode/searchString/searchTag exactly as the
interactive path does (a stored search must round-trip through
`searchpath::listingRequestFor` unchanged).

`settings.json` (G4). Simple KV with a pinned key set (unknown keys survive a
load/commit round-trip untouched):

```json
{ "hide_ai_generated": false }
```

Default off (spec'd in section 3).

`downloads.json` (G5 manifest). Desired-state records; per-page completion is
NEVER stored (it is derived from cache probes, section 4):

```json
{
  "site": "e-hentai",
  "id": "4398039",
  "token": "1a2b3c",             // replay fields, same rule as history
  "media_id": null,
  "title": "Gallery Title",
  "pages": 24,                   // expected total at add time (advisory only)
  "state": "active",             // "active" | "paused"
  "ts": 1797012345
}
```

## 2. Thumbnail pipeline: unify the e-hentai list view with the nhentai cover-grid path (G3)

Current state (verified in code at the baseline):

- nhentai list rows carry `thumbnailPath` (v2 CDN path) and the in-tree forked
  RichMenu (`source/ui/plutonium/elm_DetailedMenu.cpp`) drives the async grid
  path: pure cache probe (`web::findCachedThumb` -> `site::eh::findCachedPath`
  over the `1t` slot), miss enqueues `netq IMG_RESOLVE`, completion fills the
  visible-window slot; a null icon renders the row text-only (the D1 guard).
- e-hentai rows already carry a directly-usable `ehgt.org` cover URL in
  `comic.thumb` (captured by `eh::parseSearchPage`), and `EhAdapter::
  thumbnailUrl()` returns it without any resolve request. But the grid icon
  path gates strictly on non-empty `mediaId`, so e-hentai rows skip thumbnails
  entirely (the D1 change made that choice because the render block could not
  show an icon for them).

Design (unify at the seam; no new mechanism):

1. **Eligibility.** Generalize the RichMenu icon gate from "mediaId non-empty"
   to "this item can resolve a thumbnail URL from data the row already has"
   (nhentai: `thumbnailPath` or legacy `mediaId`; e-hentai: `thumb` non-empty
   or a resolvable page-1 chain). The pure decision is a small host-tested
   helper, `resolveListThumbEligibility(const model::comic&)`, in `site_eh`
   style, so G3's "cache keying, fallback decisions" tests have a target.
2. **Fetch path unchanged.** Eligible visible-window items keep the existing
   async flow (cache probe, miss enqueues `netq IMG_RESOLVE`, adapter resolves
   the URL, paced download writes to cache). For e-hentai the resolve step
   costs ZERO extra requests (`thumbnailUrl()` returns the row's ehgt.org URL;
   pacing applies to the single image GET via `downloadFile -> pace()`, C8-fix
   rule). Grid page of 25 -> at most the visible window (5 slots) is fetched at
   a time, ~1 req/s: first paint shows text rows and thumbnails fill in.
3. **Cache.** Single shared scheme, already unified:
   `sdmc:/switch/ComicNX/comics/<site>/<id>/1t.<ext>` for grid thumbs (the `1t`
   slot rule) and `cover.<ext>` for detail covers; `findCachedThumb` probes all
   renderable extensions via `site::eh::cacheExtensions()` before any network
   use. The cached ext is decided by `extFromUrl(url)` at download time (ehgt
   thumbs are webp; nh v2 thumbs webp/jpg, including double extensions).
4. **Render.** The icon block draws any non-null texture for eligible items
   (the existing null-icon guard stays). Rows whose fetch failed or is pending
   render text-only: that IS the graceful fallback, already proven for the
   nhentai path by D1.
5. **Detail covers** keep the D1 priority order: v2 `coverPath` (thumb CDN
   hosts), then `comic.thumb` (ehgt), then legacy first-page-as-cover. No
   change; called out so G3 does not fork the rule.

## 3. Hide-AI-generated: per-site mechanism (G4)

Research question answered: **yes, the e-hentai anonymous lo-fi surface honors a
server-side exclusion for the ai_generated tag, and nhentai's documented v2
negation also works for combined queries but not for negative-only queries**
(both verified live 2026-12-11, appendix B/C).

Decided mechanism, per site:

- **e-hentai: server-side.** When `hide_ai_generated` is on, append the
  exclusion term `-ai_generated` to the `f_search` value (space-separated, so
  on the wire `+-ai_generated`, which `eh::encodeQuery` already passes through
  untouched since `-` and `+` are in its pass-through set). This works for the
  empty-query browse too (`?f_search=-ai_generated` alone is honored, appendix
  B) and for combined queries (`language:english+-ai_generated`, appendix B).
  `searchpath::ehListingUrl` gains a pure `aiExclude` flag on `listingRequest`;
  the flag is set from the persisted setting by the caller.
  Belt-and-backstop (pure, host-tested predicate): `parseSearchPage` rows carry
  full tag tables, so the adapter seam drops any parsed row whose tags include
  name `ai generated` (any namespace) while the toggle is on. The predicate is
  the defense for pages the server leaks (appendix B probe 1 had none; keep the
  predicate because lo-fi markup is only semi-stable by design-card note).
- **nhentai: client-side at the adapter seam.** The v2 API documents negation
  (`-word`, `-artist:name`) and combined-query probes confirm it works, but a
  **negative-only query** (the browse-all + toggle-on case) is NOT honored (the
  engine needs a positive term; it returned 3 fuzzy title hits instead of the
  74-page complement, appendix C). Since browse-all is the common case, G4 does
  not build on the server-side syntax for nhentai. Single deterministic
  mechanism: filter parsed results through the same pure predicate seam, keyed
  on the pinned nhentai tag id **145703** (verified 2026-12-11 via
  `GET /api/v2/tags/ids?ids=145703` -> name `ai generated`, slug
  `ai-generated`; v2 LIST items carry `tag_ids`, no names, so the predicate
  consumes ids for nhentai and names for e-hentai). If the pinned id ever
  changes upstream the toggle degrades to no-op silently; the probe command is
  documented here for re-verification.
- **UI (G4):** options-dialog toggle (`hide-ai-toggle` entry), default off,
  value persisted through `settings.json` (section 1.3) via the shared
  storage layer. Toggling re-runs `loadPage()` (same pattern as
  `popular-toggle`). Both sites honor it (mechanisms above); page counts from
  the server may include filtered rows on nhentai (short pages are expected and
  not an error state).

## 4. Full-gallery download manager (G5)

**Entry point.** Detail-view action (`Y` on the detail screen, hint bar updated)
opens a confirm dialog; accepting inserts an `active` manifest item (section
1.3) through the storage layer and starts the scheduler. The reader itself is
unchanged: it already reads cache-first, so a completed download opens fully
offline with zero network requests.

**Scheduler (pure state machine, host-tested):**

- One item in flight at a time, global; within an item, one page in flight
  (Switch memory envelope). Queue depth: the scheduler may keep at most 8
  download jobs pending in `netq` so interactive listing/detail work can slot
  in between pages; nothing else buffers.
- Job flow per page: resolve via the existing adapter path
  (`ISiteAdapter::pageImageUrl`; e-hentai token-chain costs ~2 extra requests
  per page and is amortized 20 pages per grid page), then stream the image to
  its cache slot under adapter pacing. An honest cost note: a 100-page
  e-hentai gallery is ~250-300 paced requests, minutes not seconds.
- **Per-page streaming (no bulk buffers).** The vendored swurl gains a file
  sink: `swurl::WebRequest` gains an optional output-file path and
  `SessionManager::_write` appends each curl write-callback chunk directly to
  the open file (bounded chunk buffer only) instead of growing
  `rawResponseBody`. App-side peak memory per page stays at the chunk buffer.
  (swurl sources are CRLF and have no PRINTF macro; use `fprintf(stderr, ...)`
  directly, per the existing build rules.)
- **Failure classes reuse `model::fetchStatus`.** Transport/HTTP failures:
  retry the page once, then mark the item `paused` with the status recorded in
  the manifest comment field shown by the My Downloads view; partial files are
  discarded (`X.part`, rename on success, so a partial never masquerades as a
  cached page).
- **Resumable across launches.** Resume = desired-state replay: at startup the
  scheduler loads the manifest, and for each `active` item probes cache slots
  1..pages (pure `cacheCandidates` multi-extension probe, zero network),
  enqueues only misses. A page already on disk is never re-fetched. `paused`
  items resume on user action from the view. `pages == 0` (e-hentai rows where
  the listing never yielded a page count) stays pending until the first
  resolve pass learns the count from the grid chain.

**My Downloads (offline view).** New options-dialog entry (`downloads`) lists
manifest items newest-first: title, `site`, `done/total` from cache probes,
state marker. Entry actions: open (routes through the existing detail/reader
open path from replay fields, cache-first so completed galleries need zero
network), resume/pause, remove (manifest only; cached files are left alone and
become invisible rows the next time the gallery is browsed).

**Cross-launch guarantee boundary:** only state files and completed/partial
image files survive; in-memory `netq` queues do not, which is exactly why the
manifest stores desired state instead of queue positions.

## 5. Card contracts

- **G1 (t_0e256f48):** storage layer as the single shared implementation +
  read history store/view (section 1, newest-first, entry opens via the
  existing open path using replay fields).
- **G2:** saved searches on the storage layer (section 1.3).
- **G3 (t_50b5ae3b):** section 2. Host-test target: the pure eligibility +
  fallback helper.
- **G4 (t_509ca024):** section 3. Host-test target: the filter predicate (name
  form for e-hentai rows, pinned-id form for nhentai items) and the pure
  `f_search` builder change.
- **G5 (t_41a1cfee):** section 4. Host-test targets: scheduler state machine,
  resume/replay logic, manifest schemas.

## Appendix B: e-hentai lo-fi negation probes (2026-12-11, anonymous)

| probe | URL | rows | rows carrying ai tag |
|---|---|---|---|
| baseline | `https://e-hentai.org/lofi/` | 25 | 9 |
| positive control | `.../lofi/?f_search=ai_generated` | 25 | 25 (namespace `other`) |
| exclusion alone | `.../lofi/?f_search=-ai_generated` | 25 | 0 real rows (1 text hit was the footer cursor URL) |
| exclusion combined | `.../lofi/?f_search=language%3Aenglish+-ai_generated` | 25 | 0 (languages all english/translated, as expected) |

Reading: the anonymous lo-fi surface honors the `-` exclusion for this tag,
alone and combined with a positive term.

## Appendix C: nhentai v2 API negation probes (2026-12-11, anonymous)

| probe | query | result |
|---|---|---|
| tag exists / pinned id | `query=ai-generated` | 74 pages; all 25 page-1 items carry tag id 145703; `GET /api/v2/tags/ids?ids=145703` -> `{type: tag, name: ai generated, slug: ai-generated, count: 1814}` |
| negative-only query | `query=-ai-generated` | 1 page, 3 items, none carry 145703 -> negation NOT honored without a positive term |
| combined negation | `query=tag%3Acatgirl` vs `query=tag%3Acatgirl+-tag%3Ayuri` | 13586 total vs 12343 total -> combined negation IS honored |
| control sanity | `query=yuri` vs `query=yuri+-cat_girl` | 1553 pages both; `cat_girl` is not a tag slug on nhentai (it is `catgirl`), so no exclusion was possible -> consistent |

Reading: documented `-term` negation works only alongside a positive term, so
browse-all with the toggle on must filter client-side for nhentai (section 3).

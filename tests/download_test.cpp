// Host unit tests for the G5 download manager pure module (source/download.cpp).
//
// Contract coverage (card t_41a1cfee, spec sections 1.3 + 4):
//   * manifest JSON schema: envelope rules (schema == 1 only), item field
//     tolerance, newest-first normalization, escaping round-trip;
//   * manifest ops: newest-first inserts, (site, id) dedupe, remove;
//   * cache-slot probing: cacheDirFor/siteDir mirror, missing pages,
//     done counts (injectable exists fn, the site_eh pattern);
//   * scheduler state machine: single-flight item selection, the 8-job
//     queue-depth cap, cached/outstanding skipping, paused/completed
//     skipping, orphan-outstanding accounting;
//   * failure handling: retry-once then pause with the recorded note,
//     resume/pause user actions, learned-page-count application,
//     end-of-gallery detection for pages == 0 items;
//   * resume/replay: a manifest reloaded "across a launch" plans only the
//     cache misses of the first active item, single-flight, and moves on
//     only when that item is complete.
//
// No fixtures needed (all state is injected); exit code 0 = all checks pass.
//
// Build & run (host toolchain, from the repo root):
//   g++ -std=c++17 -Wall -Wextra -I include -I tests/host_stub
//       tests/download_test.cpp source/download.cpp source/site_eh.cpp
//       -o build/download_test
//   ./build/download_test
#include "download.hpp"
#include "site.hpp"

#include <cstdio>
#include <functional>
#include <set>
#include <string>
#include <vector>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond, ...) do { \
    g_checks++; \
    if (!(cond)) { g_failures++; printf("FAIL (%s:%d): ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

// ---------------------------------------------------------------------------
// Fake cache: the injectable exists-fn half of the probing contract
// ---------------------------------------------------------------------------
struct FakeCache {
    std::set<std::string> files;
    bool exists(const std::string &p) const { return files.count(p) != 0; }
    std::function<bool(const std::string &)> probe() const {
        return [this](const std::string &p) { return files.count(p) != 0; };
    }
    void markCached(const downloads::Item &it, int page, const char *ext = ".webp") {
        files.insert(downloads::cacheDirFor(it) + std::to_string(page) + ext);
    }
};

static downloads::Item makeItem(const std::string &site, const std::string &id,
                                int pages, long long ts, const std::string &state = "active") {
    downloads::Item it;
    it.site = site;
    it.id = id;
    it.title = "gallery " + id;
    it.pages = pages;
    it.ts = ts;
    it.state = state;
    if (site == "e-hentai") it.token = "tok" + id;
    else it.mediaId = "med" + id;
    return it;
}

// ---------------------------------------------------------------------------
// 1. Manifest JSON schema
// ---------------------------------------------------------------------------
static void testManifestJson() {
    // valid envelope round-trips every field
    std::vector<downloads::Item> items;
    downloads::Item a = makeItem("e-hentai", "4398039", 24, 1797012345);
    a.token = "1a2b3c";
    a.note = "";
    downloads::Item b = makeItem("nhentai", "721177", 12, 1797012300);
    b.state = "paused";
    b.note = "rate-limited (HTTP 429) - retry later";
    items.push_back(a);
    items.push_back(b);
    std::string json = downloads::serializeManifestJson(items);
    std::vector<downloads::Item> parsed;
    CHECK(downloads::parseManifestJson(json, parsed), "round-trip parse failed");
    CHECK(parsed.size() == 2, "round-trip size %zu", parsed.size());
    if (parsed.size() == 2) {
        CHECK(parsed[0].site == "e-hentai" && parsed[0].id == "4398039", "round-trip item 0 key");
        CHECK(parsed[0].token == "1a2b3c", "round-trip token: %s", parsed[0].token.c_str());
        CHECK(parsed[0].mediaId.empty(), "round-trip media_id must be empty for e-hentai");
        CHECK(parsed[0].pages == 24, "round-trip pages %d", parsed[0].pages);
        CHECK(parsed[0].state == "active", "round-trip state %s", parsed[0].state.c_str());
        CHECK(parsed[0].ts == 1797012345LL, "round-trip ts %lld", parsed[0].ts);
        CHECK(parsed[1].site == "nhentai" && parsed[1].state == "paused", "round-trip item 1");
        CHECK(parsed[1].note == b.note, "round-trip note: %s", parsed[1].note.c_str());
        CHECK(parsed[1].mediaId == "med721177", "round-trip media_id: %s", parsed[1].mediaId.c_str());
        CHECK(parsed[1].token.empty(), "round-trip token must be empty for nhentai");
    }
    // serialization writes null for empty replay fields (the spec shape)
    CHECK(json.find("\"token\":null") != std::string::npos, "empty token must serialize as null");
    CHECK(json.find("\"media_id\":null") != std::string::npos, "empty media_id must serialize as null");

    // envelope rules: schema == 1 only; items must be a present array
    CHECK(!downloads::parseManifestJson("", parsed), "empty input must fail");
    parsed.assign(3, makeItem("x", "y", 1, 0)); // preload to prove out is cleared
    CHECK(!downloads::parseManifestJson("not json", parsed), "garbage must fail");
    CHECK(parsed.empty(), "failed parse must leave out EMPTY");
    CHECK(!downloads::parseManifestJson("{\"items\":[]}", parsed), "missing schema must fail");
    CHECK(!downloads::parseManifestJson("{\"schema\":2,\"items\":[]}", parsed), "schema 2 must fail");
    CHECK(!downloads::parseManifestJson("{\"schema\":0,\"items\":[]}", parsed), "schema 0 must fail");
    CHECK(!downloads::parseManifestJson("{\"schema\":\"1\",\"items\":[]}", parsed), "string schema must fail");
    CHECK(!downloads::parseManifestJson("{\"schema\":1.5,\"items\":[]}", parsed), "float schema must fail");
    CHECK(!downloads::parseManifestJson("{\"schema\":1}", parsed), "missing items must fail");
    CHECK(!downloads::parseManifestJson("{\"schema\":1,\"items\":{}}", parsed), "non-array items must fail");
    CHECK(downloads::parseManifestJson("{\"schema\":1,\"items\":[]}", parsed), "empty valid manifest must parse");
    CHECK(parsed.empty(), "empty valid manifest parses to zero items");

    // item-level tolerance
    std::string tolerant =
        "{\"schema\":1,\"items\":["
        "{\"site\":\"nhentai\",\"id\":123,\"token\":null,\"media_id\":\"m1\",\"title\":\"t\",\"pages\":3,\"state\":\"weird\",\"ts\":5,\"note\":\"n\",\"future_field\":42},"
        "\"not-an-object\","
        "{\"site\":\"\",\"id\":\"x\"},"          // no site key: skipped
        "{\"site\":\"nhentai\"}"                 // no id key: skipped
        "]}";
    CHECK(downloads::parseManifestJson(tolerant, parsed), "tolerant manifest must parse");
    CHECK(parsed.size() == 1, "tolerant manifest keeps 1 row, got %zu", parsed.size());
    if (parsed.size() == 1) {
        CHECK(parsed[0].id == "123", "integer id must stringify: %s", parsed[0].id.c_str());
        CHECK(parsed[0].state == "active", "unknown state loads as active: %s", parsed[0].state.c_str());
        CHECK(parsed[0].token.empty(), "null token loads empty");
        CHECK(parsed[0].note == "n", "note loads: %s", parsed[0].note.c_str());
    }
    // negative/missing pages default to 0 (unknown)
    CHECK(downloads::parseManifestJson("{\"schema\":1,\"items\":[{\"site\":\"nhentai\",\"id\":\"1\",\"pages\":-2}]}", parsed), "negative pages must parse");
    CHECK(parsed.size() == 1 && parsed[0].pages == 0, "negative pages default to 0");

    // newest-first normalization: stable sort by ts desc
    std::string unsorted =
        "{\"schema\":1,\"items\":["
        "{\"site\":\"nhentai\",\"id\":\"a\",\"ts\":5},"
        "{\"site\":\"nhentai\",\"id\":\"b\",\"ts\":9},"
        "{\"site\":\"nhentai\",\"id\":\"c\",\"ts\":7},"
        "{\"site\":\"nhentai\",\"id\":\"d\",\"ts\":9}"
        "]}";
    CHECK(downloads::parseManifestJson(unsorted, parsed), "unsorted manifest must parse");
    CHECK(parsed.size() == 4, "unsorted size %zu", parsed.size());
    if (parsed.size() == 4) {
        CHECK(parsed[0].ts == 9 && parsed[1].ts == 9 && parsed[2].ts == 7 && parsed[3].ts == 5,
              "loads must normalize newest-first (stable ts desc)");
        CHECK(parsed[0].id == "b" && parsed[1].id == "d", "ts-desc sort must be stable");
    }

    // escaping: quotes, backslashes and control characters survive a round-trip
    downloads::Item weird = makeItem("nhentai", "w", 1, 1);
    weird.title = "quote \" backslash \\ newline \x0a end";
    std::string wjson = downloads::serializeManifestJson(std::vector<downloads::Item>{weird});
    CHECK(downloads::parseManifestJson(wjson, parsed), "escaped manifest must parse");
    CHECK(parsed.size() == 1 && parsed[0].title == weird.title, "escaped title must round-trip exactly");
}

// ---------------------------------------------------------------------------
// 2. Manifest ops
// ---------------------------------------------------------------------------
static void testManifestOps() {
    std::vector<downloads::Item> items;
    items.push_back(makeItem("nhentai", "a", 1, 100));
    items.push_back(makeItem("nhentai", "b", 2, 90));
    // insert goes to index 0 (newest-first)
    downloads::Item c = makeItem("e-hentai", "c", 3, 110);
    downloads::insertItem(items, c);
    CHECK(items.size() == 3 && items[0].id == "c", "insert must go to index 0");
    // dedupe on (site, id): replace in place and move to front
    downloads::Item a2 = makeItem("nhentai", "a", 7, 120);
    a2.note = "re-added";
    downloads::insertItem(items, a2);
    CHECK(items.size() == 3, "dedupe must not grow the manifest");
    CHECK(items[0].id == "a" && items[0].pages == 7 && items[0].note == "re-added",
          "dedupe must replace and move to front");
    CHECK(items[1].id == "c" && items[2].id == "b", "dedupe must keep the other order");
    // find / remove
    CHECK(downloads::findItem(items, "nhentai", "b") != nullptr, "findItem must find b");
    CHECK(downloads::findItem(items, "nhentai", "zzz") == nullptr, "findItem must miss unknown ids");
    downloads::removeItem(items, "nhentai", "b");
    CHECK(items.size() == 2 && downloads::findItem(items, "nhentai", "b") == nullptr, "removeItem must drop b");
    downloads::removeItem(items, "nhentai", "nope"); // no-op, no crash
    CHECK(items.size() == 2, "removeItem of unknown id must be a no-op");
}

// ---------------------------------------------------------------------------
// 3. Cache-slot probing
// ---------------------------------------------------------------------------
static void testCacheProbing() {
    downloads::Item eh = makeItem("e-hentai", "4398039", 3, 1);
    downloads::Item nh = makeItem("nhentai", "721177", 2, 1);
    // cache dirs mirror web.cpp's comicCacheDir + the site::siteDir convention
    CHECK(downloads::cacheDirFor(eh) == "sdmc:/switch/ComicNX/comics/ehentai/4398039/",
          "e-hentai cache dir: %s", downloads::cacheDirFor(eh).c_str());
    CHECK(downloads::cacheDirFor(nh) == "sdmc:/switch/ComicNX/comics/nhentai/721177/",
          "nhentai cache dir: %s", downloads::cacheDirFor(nh).c_str());
    // site id mirror (site::SiteId values)
    CHECK(downloads::siteIdForName("e-hentai") == (int)site::SITE_EHENTAI, "siteIdForName e-hentai");
    CHECK(downloads::siteIdForName("nhentai") == (int)site::SITE_NHENTAI, "siteIdForName nhentai");
    CHECK(downloads::siteIdForName("unknown") == -1, "siteIdForName unknown must be -1");

    FakeCache cache;
    CHECK(!downloads::pageSlotCached(eh, 1, cache.probe()), "empty cache must miss");
    cache.markCached(eh, 1); // writes the .webp candidate
    CHECK(downloads::pageSlotCached(eh, 1, cache.probe()), "cached slot must hit (any extension)");
    CHECK(!downloads::pageSlotCached(eh, 2, cache.probe()), "uncached slot must miss");
    CHECK(!downloads::pageSlotCached(eh, 0, cache.probe()), "page 0 must miss");
    // a cached page under ANY renderable extension counts (probe order is
    // site::eh::cacheExtensions; mark the .jpg candidate instead)
    FakeCache jpgCache;
    jpgCache.files.insert(downloads::cacheDirFor(eh) + "1.jpg");
    CHECK(downloads::pageSlotCached(eh, 1, jpgCache.probe()), "jpg-slot page must hit");

    // missing pages: ascending, capped, pages == 0 stays empty
    FakeCache m;
    m.markCached(eh, 1);
    m.markCached(eh, 3);
    std::vector<int> miss = downloads::missingPages(eh, m.probe(), 10);
    CHECK(miss.size() == 1 && miss[0] == 2, "missing pages of 1..3 with 1,3 cached must be {2}, got %zu", miss.size());
    miss = downloads::missingPages(eh, m.probe(), 1);
    CHECK(miss.size() == 1 && miss[0] == 2, "missing pages must respect the limit");
    downloads::Item unknown = makeItem("nhentai", "u", 0, 1);
    CHECK(downloads::missingPages(unknown, m.probe(), 10).empty(), "pages == 0 must have no missing-page plan");
    CHECK(downloads::countCachedPages(unknown, m.probe()) == 0, "pages == 0 done count is 0");
    CHECK(downloads::countCachedPages(eh, m.probe()) == 2, "done count with a gap: %d", downloads::countCachedPages(eh, m.probe()));
}

// ---------------------------------------------------------------------------
// 4. Scheduler planning
// ---------------------------------------------------------------------------
static void testSchedulerPlan() {
    downloads::Scheduler sched;
    FakeCache cache;
    // item A: 20 pages, none cached; item B: 5 pages, none cached
    downloads::Item a = makeItem("nhentai", "A", 20, 100);
    downloads::Item b = makeItem("nhentai", "B", 5, 90);
    sched.setItems(std::vector<downloads::Item>{a, b});

    // single-flight: the FIRST active item with missing work wins
    downloads::Scheduler::Outstanding none;
    downloads::Scheduler::Plan plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.site == "nhentai" && plan.id == "A", "plan must select the first active item");
    CHECK(plan.pages.size() == downloads::MAX_PENDING_DOWNLOAD_JOBS, "plan must fill up to the 8-job cap, got %zu", plan.pages.size());
    CHECK(plan.pages.size() == 8 && plan.pages[0] == 1 && plan.pages[7] == 8, "plan pages must be 1..8 ascending");

    // queue-depth cap: nothing at maxOutstanding reached
    downloads::Scheduler::Outstanding full;
    full.site = "nhentai";
    full.id = "A";
    for (int p = 1; p <= 8; p++) full.pages.insert(p);
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, full);
    CHECK(plan.pages.empty(), "plan at the queue-depth cap must emit nothing");
    plan = sched.plan(cache.probe(), 0, none);
    CHECK(plan.pages.empty(), "maxOutstanding 0 must emit nothing");

    // outstanding pages of the selected item are skipped, cap still applies
    downloads::Scheduler::Outstanding partial;
    partial.site = "nhentai";
    partial.id = "A";
    partial.pages.insert(3);
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, partial);
    CHECK(plan.pages.size() == 7, "plan must skip outstanding pages, got %zu", plan.pages.size());
    bool has3 = false;
    for (size_t i = 0; i < plan.pages.size(); i++) if (plan.pages[i] == 3) has3 = true;
    CHECK(!has3, "plan must not re-emit an outstanding page");
    CHECK(plan.pages.size() == 7 && plan.pages[0] == 1 && plan.pages[1] == 2 && plan.pages[2] == 4,
          "plan must fill around the outstanding page");

    // cached pages are never re-fetched (resume core): with a 4-job window
    // the plan starts at the first miss (page 3) instead of page 1
    cache.markCached(a, 1);
    cache.markCached(a, 2);
    plan = sched.plan(cache.probe(), 4, none);
    CHECK(plan.id == "A" && plan.pages.size() == 4, "plan must skip cached pages, got %zu", plan.pages.size());
    CHECK(plan.pages.size() == 4 && plan.pages[0] == 3, "plan must start at the first miss");

    // a complete item is skipped: the next active item is selected
    for (int p = 1; p <= 20; p++) cache.markCached(a, p);
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.id == "B", "a complete item must yield to the next active item, got %s", plan.id.c_str());
    CHECK(plan.pages.size() == 5 && plan.pages[0] == 1, "item B must plan its 5 pages");

    // paused items are skipped until user action (fresh cache: the "complete
    // item" checks above filled the shared one with all 20 A pages)
    FakeCache fresh;
    sched.resumeItem("nhentai", "A"); // no-op safety
    downloads::Item aPaused = makeItem("nhentai", "A", 20, 100);
    aPaused.state = "paused";
    sched.setItems(std::vector<downloads::Item>{aPaused, b});
    plan = sched.plan(fresh.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.id == "B", "paused items must not be planned");
    // resume makes it plannable again (and it is first, so it wins)
    CHECK(sched.resumeItem("nhentai", "A"), "resumeItem must find A");
    plan = sched.plan(fresh.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.id == "A", "a resumed item must be plannable again");

    // orphan outstanding (item paused/removed mid-flight): the newly
    // selected item still respects the GLOBAL queue-depth cap
    downloads::Scheduler::Outstanding orphan;
    orphan.site = "nhentai";
    orphan.id = "A";
    for (int p = 1; p <= 6; p++) orphan.pages.insert(p);
    sched.setItems(std::vector<downloads::Item>{aPaused, b}); // A paused: B is selected
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, orphan);
    CHECK(plan.id == "B" && plan.pages.size() == 2, "orphan jobs must consume queue slots, got %zu", plan.pages.size());

    // pages == 0: sequential-probe mode
    downloads::Item unk = makeItem("e-hentai", "U", 0, 80);
    unk.token = "tokU";
    sched.setItems(std::vector<downloads::Item>{unk});
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.id == "U" && plan.pages.size() == 1 && plan.pages[0] == 1,
          "pages == 0 must probe exactly page 1 first");
    // while the probe is outstanding: nothing new
    downloads::Scheduler::Outstanding probeOut;
    probeOut.site = "e-hentai";
    probeOut.id = "U";
    probeOut.pages.insert(1);
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, probeOut);
    CHECK(plan.pages.empty(), "a probe in flight must not be duplicated");
    // the probe succeeds WITHOUT learning a count: the next probe advances
    downloads::Scheduler::Outcome okOutcome;
    okOutcome.ok = true;
    okOutcome.learnedPages = 0;
    CHECK(!sched.onOutcome("e-hentai", "U", 1, okOutcome), "learned 0 must not change the manifest");
    cache.markCached(unk, 1);
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.pages.size() == 1 && plan.pages[0] == 2, "the next probe must be page 2, got %d",
          plan.pages.empty() ? -1 : plan.pages[0]);
    // the probe succeeds WITH learning a count: the item becomes plannable
    // in known-total mode (batch up to the cap)
    downloads::Scheduler::Outcome learnOutcome;
    learnOutcome.ok = true;
    learnOutcome.learnedPages = 3;
    CHECK(sched.onOutcome("e-hentai", "U", 2, learnOutcome), "a learned count must update the manifest");
    downloads::Item *uIt = downloads::findItem(sched.items(), "e-hentai", "U");
    CHECK(uIt != nullptr && uIt->pages == 3, "learned count 3 must land on the item, pages=%d",
          uIt == nullptr ? -1 : uIt->pages);
    cache.markCached(unk, 2);
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.pages.size() == 1 && plan.pages[0] == 3, "known-total mode must plan the remaining miss");
}

// ---------------------------------------------------------------------------
// 5. Scheduler outcomes: retry-once, pause, resume, end-of-gallery
// ---------------------------------------------------------------------------
static void testSchedulerOutcomes() {
    downloads::Scheduler sched;
    FakeCache cache;
    downloads::Item a = makeItem("nhentai", "A", 5, 100);
    sched.setItems(std::vector<downloads::Item>{a});

    // failure note formatting (mirrors searchpath::statusMessage texts)
    CHECK(downloads::failureNote(false, 0, "curl boom") ==
              "network error - connection stalled or lost: curl boom",
          "transport note: %s", downloads::failureNote(false, 0, "curl boom").c_str());
    CHECK(downloads::failureNote(false, 0, "") ==
              "network error - connection stalled or lost",
          "transport note without detail");
    CHECK(downloads::failureNote(true, 429, "") ==
              "rate-limited (HTTP 429) - retry later",
          "429 note");
    CHECK(downloads::failureNote(true, 503, "") ==
              "server error (HTTP 503)",
          "503 note");
    std::string longErr(200, 'x');
    std::string longNote = downloads::failureNote(false, 0, longErr);
    CHECK(longNote.size() < 120, "transport detail must be capped, note size %zu", longNote.size());
    CHECK(longNote.find("...") != std::string::npos, "capped detail must carry the marker");

    // first failure of a page: retry-once budget, item stays active
    downloads::Scheduler::Outcome fail;
    fail.ok = false;
    fail.transportOk = false;
    fail.transportError = "Operation timedout";
    CHECK(!sched.onOutcome("nhentai", "A", 2, fail), "first failure must not change the manifest");
    CHECK(sched.failureBudgetUsed("nhentai", "A", 2) == 1, "first failure must consume one retry");
    downloads::Item *aIt = downloads::findItem(sched.items(), "nhentai", "A");
    CHECK(aIt != nullptr && aIt->state == "active", "one failure must not pause the item");
    // the failed page stays a miss and is re-planned
    downloads::Scheduler::Outstanding none;
    downloads::Scheduler::Plan plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    bool has2 = false;
    for (size_t i = 0; i < plan.pages.size(); i++) if (plan.pages[i] == 2) has2 = true;
    CHECK(has2, "a failed page must stay plannable (retry-once)");

    // second failure of the same page: paused with the recorded note
    downloads::Scheduler::Outcome fail429;
    fail429.ok = false;
    fail429.transportOk = true;
    fail429.httpStatus = 429;
    CHECK(sched.onOutcome("nhentai", "A", 2, fail429), "second failure must change the manifest");
    aIt = downloads::findItem(sched.items(), "nhentai", "A");
    CHECK(aIt != nullptr && aIt->state == "paused", "two failures must pause the item");
    CHECK(aIt != nullptr && aIt->note == "rate-limited (HTTP 429) - retry later",
          "pause must record the failure note: %s", aIt == nullptr ? "" : aIt->note.c_str());
    CHECK(sched.failureBudgetUsed("nhentai", "A", 2) == 2, "budget must show 2 failures");
    // a paused item is not planned (until user resume)
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.pages.empty(), "a paused item must not be planned");
    // resume: active again, note cleared, FRESH retry budgets
    CHECK(sched.resumeItem("nhentai", "A"), "resume must find A");
    aIt = downloads::findItem(sched.items(), "nhentai", "A");
    CHECK(aIt != nullptr && aIt->state == "active" && aIt->note.empty(), "resume must clear state+note");
    CHECK(sched.failureBudgetUsed("nhentai", "A", 2) == 0, "resume must reset retry budgets");
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(!plan.pages.empty(), "a resumed item must be plannable");

    // user pause: no error note; user actions on unknown ids are no-ops
    CHECK(sched.pauseItem("nhentai", "A"), "pause must find A");
    aIt = downloads::findItem(sched.items(), "nhentai", "A");
    CHECK(aIt != nullptr && aIt->state == "paused" && aIt->note.empty(), "user pause must carry no note");
    CHECK(!sched.resumeItem("nhentai", "nope"), "resume of unknown id must be false");
    CHECK(!sched.pauseItem("nhentai", "nope"), "pause of unknown id must be false");

    // success applies a learned count as a lower bound only
    sched.resumeItem("nhentai", "A");
    downloads::Scheduler::Outcome learn;
    learn.ok = true;
    learn.learnedPages = 3; // lower than the manifest's 5: must NOT shrink
    CHECK(!sched.onOutcome("nhentai", "A", 1, learn), "a lower learned count must not change the manifest");
    aIt = downloads::findItem(sched.items(), "nhentai", "A");
    CHECK(aIt != nullptr && aIt->pages == 5, "pages must stay 5, got %d", aIt == nullptr ? -1 : aIt->pages);
    learn.learnedPages = 9; // higher: applies
    CHECK(sched.onOutcome("nhentai", "A", 1, learn), "a higher learned count must update the manifest");
    aIt = downloads::findItem(sched.items(), "nhentai", "A");
    CHECK(aIt != nullptr && aIt->pages == 9, "pages must become 9, got %d", aIt == nullptr ? -1 : aIt->pages);

    // end-of-gallery: pages == 0 item, page 2 fails twice BEYOND the learned
    // count of 1 -> pages := 1, item stays active and complete
    downloads::Item u = makeItem("e-hentai", "U", 0, 50);
    u.token = "tokU";
    sched.setItems(std::vector<downloads::Item>{u});
    downloads::Scheduler::Outcome f1;
    f1.ok = false;
    f1.transportOk = true;
    f1.httpStatus = 404;
    CHECK(!sched.onOutcome("e-hentai", "U", 2, f1), "first beyond-end failure must not change the manifest");
    downloads::Scheduler::Outcome f2 = f1;
    f2.learnedPages = 1; // the chain learned the gallery ends at page 1
    CHECK(sched.onOutcome("e-hentai", "U", 2, f2), "beyond-end second failure must settle the manifest");
    downloads::Item *uIt = downloads::findItem(sched.items(), "e-hentai", "U");
    CHECK(uIt != nullptr && uIt->pages == 1, "end-of-gallery must set pages := 1, got %d", uIt == nullptr ? -1 : uIt->pages);
    CHECK(uIt != nullptr && uIt->state == "active" && uIt->note.empty(),
          "end-of-gallery is completion, not an error");
    cache.markCached(u, 1); // page 1 succeeded earlier in the run
    downloads::Scheduler::Plan uplan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(uplan.pages.empty(), "a settled end-of-gallery item must plan nothing");

    // outcomes for removed items are ignored
    sched.remove("e-hentai", "U");
    CHECK(!sched.onOutcome("e-hentai", "U", 1, learn), "outcomes for removed items must be ignored");
    CHECK(!sched.onOutcome("nhentai", "ghost", 1, learn), "outcomes for unknown items must be ignored");

    // addOrReplace: dedupe + fresh budgets + front position
    downloads::Item x1 = makeItem("nhentai", "X", 2, 10);
    downloads::Item x2 = makeItem("nhentai", "X", 4, 20);
    sched.setItems(std::vector<downloads::Item>{x1});
    downloads::Scheduler::Outcome f;
    f.ok = false;
    sched.onOutcome("nhentai", "X", 1, f); // burn one failure of X
    CHECK(sched.failureBudgetUsed("nhentai", "X", 1) == 1, "budget must be burned");
    CHECK(sched.addOrReplace(x2), "addOrReplace must succeed");
    CHECK(sched.items().size() == 1 && sched.items()[0].pages == 4, "addOrReplace must replace in place");
    CHECK(sched.failureBudgetUsed("nhentai", "X", 1) == 0, "addOrReplace must reset retry budgets");
}

// ---------------------------------------------------------------------------
// 6. Resume/replay across a simulated launch
// ---------------------------------------------------------------------------
static void testResumeReplay() {
    // "across a launch": the manifest is reloaded from serialized bytes;
    // nothing else survives (netq queues are in-memory by design).
    std::vector<downloads::Item> items;
    downloads::Item a = makeItem("nhentai", "A", 10, 300); // first (newest)
    downloads::Item b = makeItem("e-hentai", "B", 6, 200);
    downloads::Item paused = makeItem("nhentai", "P", 4, 100, "paused");
    items.push_back(a);
    items.push_back(b);
    items.push_back(paused);
    std::string bytes = downloads::serializeManifestJson(items);

    downloads::Scheduler sched;
    std::vector<downloads::Item> loaded;
    CHECK(downloads::parseManifestJson(bytes, loaded), "manifest must reload");
    sched.setItems(loaded);
    CHECK(sched.items().size() == 3, "reload size");

    FakeCache cache;
    // item A already has pages 1..4 on disk (a previous launch got that far)
    for (int p = 1; p <= 4; p++) cache.markCached(a, p);
    downloads::Scheduler::Outstanding none;
    downloads::Scheduler::Plan plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.id == "A", "resume must work the first active item, got %s", plan.id.c_str());
    CHECK(plan.pages.size() == 6, "resume must enqueue only the 6 misses of A, got %zu", plan.pages.size());
    CHECK(plan.pages.size() == 6 && plan.pages[0] == 5 && plan.pages[5] == 10,
          "resume must plan A pages 5..10, got first=%d", plan.pages.empty() ? -1 : plan.pages[0]);

    // finish A (all pages cached): the plan moves to B, single-flight
    for (int p = 5; p <= 10; p++) cache.markCached(a, p);
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.id == "B", "a complete item must yield to the next, got %s", plan.id.c_str());
    CHECK(plan.pages.size() == 6, "B must plan its 6 pages");

    // the paused item never auto-resumes
    downloads::Item bDone = b;
    for (int p = 1; p <= 6; p++) cache.markCached(bDone, p);
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.pages.empty(), "with A and B complete and P paused, nothing may be planned");

    // ...until the user resumes it from the view
    CHECK(sched.resumeItem("nhentai", "P"), "resume must find P");
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.id == "P" && plan.pages.size() == 4, "a resumed item must plan its misses");
}

int main() {
    testManifestJson();
    testManifestOps();
    testCacheProbing();
    testSchedulerPlan();
    testSchedulerOutcomes();
    testResumeReplay();
    printf("download_test: %d checks, %d failures\n", g_checks, g_failures);
    if (g_failures != 0) {
        printf("HOST TEST FAILED\n");
        return 1;
    }
    printf("HOST TEST PASSED\n");
    return 0;
}
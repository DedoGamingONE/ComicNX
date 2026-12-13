// Host unit tests for the G5 download manager pure module (source/download.cpp).
//
// Contract coverage (card t_41a1cfee + rework card t_5641a061, spec
// sections 1 + 1.3 + 4):
//   * item JSON schema: the manifest ROW schema (the envelope, the
//     corruption policy and the commit mechanics are the shared persist
//     layer's - tested once for every store in persist_test and composed
//     with these rows in testPersistComposition): field tolerance,
//     unusable-row rejection, escaping round-trip;
//   * shared-layer composition: downloads rows ride persist::serializeEnvelope/
//     parseEnvelope, the corruption decision table and the newest-first
//     ordering rule unchanged, and legacy-format files still load;
//   * manifest ops: newest-first inserts, (site, id) dedupe, remove;
//   * cache-slot probing: cacheDirFor/siteDir mirror, missing pages,
//     done counts (injectable exists fn, the site_eh pattern);
//   * scheduler state machine: single-flight item selection, the 8-job
//     queue-depth cap, cached/outstanding skipping, paused/completed
//     skipping, orphan-outstanding accounting;
//   * failure handling: retry-once then pause with the recorded note,
//     resume/pause user actions, learned-page-count application,
//     end-of-gallery detection for pages == 0 items; + the t_78b5136b
//     proof gate: transport/HTTP failures are NOT end-of-gallery proof
//     (retry-once-then-pause, never settle a learned bound); only an
//     outcome carrying the adapter's explicit parsed-grid clamp proof,
//     at a page beyond every learned count, settles an unknown total;
//   * resume/replay: a manifest reloaded "across a launch" (through the
//     shared envelope) plans only the cache misses of the first active
//     item, single-flight, and moves on only when that item is complete.
//
// No fixtures needed (all state is injected); exit code 0 = all checks pass.
//
// Build & run (host toolchain, from the repo root):
//   g++ -std=c++17 -Wall -Wextra -I include -I tests/host_stub
//       tests/download_test.cpp source/download.cpp source/site_eh.cpp
//       source/persist.cpp -o build/download_test
//   ./build/download_test
#include "download.hpp"
#include "persist.hpp"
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
// 1. Item JSON schema (the envelope itself is the shared persist layer's)
// ---------------------------------------------------------------------------
static void testItemJson() {
    // valid item round-trips every field (schema and note field included)
    downloads::Item a = makeItem("e-hentai", "4398039", 24, 1797012345);
    a.token = "1a2b3c";
    a.note = "";
    std::string ajson = downloads::itemToJson(a);
    downloads::Item parsed;
    CHECK(downloads::itemFromJson(ajson, parsed), "item round-trip parse failed");
    CHECK(parsed.site == "e-hentai" && parsed.id == "4398039", "round-trip item key");
    CHECK(parsed.token == "1a2b3c", "round-trip token: %s", parsed.token.c_str());
    CHECK(parsed.mediaId.empty(), "round-trip media_id must be empty for e-hentai");
    CHECK(parsed.pages == 24, "round-trip pages %d", parsed.pages);
    CHECK(parsed.state == "active", "round-trip state %s", parsed.state.c_str());
    CHECK(parsed.ts == 1797012345LL, "round-trip ts %lld", parsed.ts);
    CHECK(parsed.note.empty(), "round-trip note must be empty");

    downloads::Item b = makeItem("nhentai", "721177", 12, 1797012300);
    b.state = "paused";
    b.note = "rate-limited (HTTP 429) - retry later";
    std::string bjson = downloads::itemToJson(b);
    downloads::Item parsed2;
    CHECK(downloads::itemFromJson(bjson, parsed2), "paused item round-trip parse failed");
    CHECK(parsed2.site == "nhentai" && parsed2.state == "paused", "round-trip item 1");
    CHECK(parsed2.note == b.note, "round-trip note: %s", parsed2.note.c_str());
    CHECK(parsed2.mediaId == "med721177", "round-trip media_id: %s", parsed2.mediaId.c_str());
    CHECK(parsed2.token.empty(), "round-trip token must be empty for nhentai");

    // serialization writes null for empty replay fields (the spec shape)
    CHECK(bjson.find("\"token\":null") != std::string::npos, "empty token must serialize as null");
    CHECK(bjson.find("\"media_id\":\"med721177\"") != std::string::npos, "non-empty media_id must serialize quoted");
    CHECK(ajson.find("\"media_id\":null") != std::string::npos, "e-hentai item: empty media_id must serialize as null");
    CHECK(ajson.find("\"token\":\"1a2b3c\"") != std::string::npos, "non-empty token must serialize quoted");
    // deterministic field order (site first, note last: the wire contract)
    CHECK(ajson.find("\"site\":") == 1, "item JSON must start with the site field");
    CHECK(ajson.find("\"note\":") > ajson.find("\"ts\":") &&
          ajson.find("\"note\":") != std::string::npos, "item JSON must carry the note field after ts");

    // unusable rows fail the parse (the device load skips them) and a
    // failed parse leaves a clean item behind (no partial row)
    parsed.pages = 99;
    parsed.note = "stale";
    CHECK(!downloads::itemFromJson("", parsed), "empty input must fail");
    CHECK(parsed.pages == 0 && parsed.note.empty(), "failed parse must leave a clean item");
    CHECK(!downloads::itemFromJson("not json", parsed), "garbage must fail");
    CHECK(!downloads::itemFromJson("[1,2]", parsed), "non-object item must fail");
    CHECK(!downloads::itemFromJson("{\"id\":\"x\"}", parsed), "missing site must fail");
    CHECK(!downloads::itemFromJson("{\"site\":\"nhentai\"}", parsed), "missing id must fail");
    CHECK(!downloads::itemFromJson("{\"site\":\"\",\"id\":\"x\"}", parsed), "empty site must fail");

    // item-level tolerance
    CHECK(downloads::itemFromJson(
              "{\"site\":\"nhentai\",\"id\":123,\"token\":null,\"media_id\":\"m1\","
              "\"title\":\"t\",\"pages\":3,\"state\":\"weird\",\"ts\":5,\"note\":\"n\","
              "\"future_field\":42}", parsed), "tolerant item must parse");
    CHECK(parsed.id == "123", "integer id must stringify: %s", parsed.id.c_str());
    CHECK(parsed.state == "active", "unknown state loads as active: %s", parsed.state.c_str());
    CHECK(parsed.token.empty(), "null token loads empty");
    CHECK(parsed.mediaId == "m1", "media_id loads: %s", parsed.mediaId.c_str());
    CHECK(parsed.pages == 3, "pages load: %d", parsed.pages);
    CHECK(parsed.ts == 5, "ts loads: %lld", parsed.ts);
    CHECK(parsed.note == "n", "note loads: %s", parsed.note.c_str());
    // negative/missing pages default to 0 (unknown); missing fields default
    CHECK(downloads::itemFromJson("{\"site\":\"nhentai\",\"id\":\"1\",\"pages\":-2}", parsed),
          "negative pages must parse");
    CHECK(parsed.pages == 0, "negative pages default to 0");
    CHECK(downloads::itemFromJson("{\"site\":\"nhentai\",\"id\":\"1\"}", parsed),
          "minimal item must parse");
    CHECK(parsed.pages == 0 && parsed.ts == 0 && parsed.note.empty() &&
          parsed.state == "active", "missing fields must default");

    // escaping: quotes, backslashes and control characters survive a round-trip
    downloads::Item weird = makeItem("nhentai", "w", 1, 1);
    weird.title = "quote \" backslash \\ newline \x0a end";
    downloads::Item weird2;
    CHECK(downloads::itemFromJson(downloads::itemToJson(weird), weird2), "escaped item must parse");
    CHECK(weird2.title == weird.title, "escaped title must round-trip exactly");
}

// ---------------------------------------------------------------------------
// 1b. Composition with the SHARED persistence layer (G0 spec section 1,
// rework card t_5641a061): downloads.json rows ride the shared envelope,
// the shared corruption rules and the shared newest-first ordering, and a
// file written by the previous version still loads.
// ---------------------------------------------------------------------------
static void testPersistComposition() {
    // item strings ride the shared envelope round-trip unchanged
    std::vector<downloads::Item> items;
    downloads::Item a = makeItem("e-hentai", "4398039", 24, 1797012345);
    a.token = "1a2b3c";
    a.note = "rate-limited (HTTP 429) - retry later";
    downloads::Item b = makeItem("nhentai", "721177", 12, 1797012300);
    b.state = "paused";
    items.push_back(a);
    items.push_back(b);
    std::vector<std::string> itemStrings;
    for (size_t i = 0; i < items.size(); i++)
        itemStrings.push_back(downloads::itemToJson(items[i]));
    std::string envelope = persist::serializeEnvelope(itemStrings);
    persist::document doc;
    CHECK(persist::parseEnvelope(envelope, doc), "shared envelope must parse the manifest bytes");
    CHECK(doc.items.size() == 2, "envelope must carry both rows, got %zu", doc.items.size());
    if (doc.items.size() == 2) {
        CHECK(doc.items[0] == itemStrings[0], "envelope must re-emit item 0 (compact, deterministic)");
        CHECK(doc.items[1] == itemStrings[1], "envelope must re-emit item 1");
    }
    // every row reloads as the EXACT item (schema and note field included)
    bool allEqual = doc.items.size() == items.size();
    for (size_t i = 0; allEqual && i < doc.items.size(); i++) {
        downloads::Item back;
        if (!downloads::itemFromJson(doc.items[i], back)) { allEqual = false; break; }
        if (!(back.site == items[i].site && back.id == items[i].id &&
              back.token == items[i].token && back.mediaId == items[i].mediaId &&
              back.title == items[i].title && back.pages == items[i].pages &&
              back.state == items[i].state && back.ts == items[i].ts &&
              back.note == items[i].note)) { allEqual = false; }
    }
    CHECK(allEqual, "manifest rows must survive the shared envelope round-trip exactly");

    // migration: a file written by the previous version (the same
    // {"schema":1,"items":[...]} envelope, spaced/pretty formatting) loads
    // through the shared parser unchanged
    std::string legacy =
        "{\"schema\": 1, \"items\": ["
        "{\"site\":\"nhentai\",\"id\":\"1\",\"token\":null,\"media_id\":null,"
        "\"title\":\"legacy\",\"pages\":3,\"state\":\"active\",\"ts\":7,\"note\":\"\"}"
        "]}";
    CHECK(persist::parseEnvelope(legacy, doc), "legacy-format manifest must parse via the shared layer");
    CHECK(doc.items.size() == 1, "legacy row count %zu", doc.items.size());
    if (doc.items.size() == 1) {
        downloads::Item legacyItem;
        CHECK(downloads::itemFromJson(doc.items[0], legacyItem), "legacy row must reload");
        CHECK(legacyItem.title == "legacy" && legacyItem.pages == 3 &&
              legacyItem.state == "active", "legacy row fields");
    }

    // the shared corruption rules apply to downloads.json exactly like to
    // every other store: a schema violation classifies CORRUPT (the shared
    // policy: EMPTY load + the original bytes kept as .bad.<n> before the
    // rewrite), a missing file classifies MISSING, valid bytes classify OK
    CHECK(!persist::parseEnvelope("{\"schema\":2,\"items\":[]}", doc), "schema 2 must fail the shared parser");
    CHECK(!persist::parseEnvelope("{\"schema\":\"1\",\"items\":[]}", doc), "string schema must fail the shared parser");
    CHECK(!persist::parseEnvelope("{\"schema\":1.5,\"items\":[]}", doc), "float schema must fail the shared parser");
    CHECK(!persist::parseEnvelope("{\"items\":[]}", doc), "missing schema must fail the shared parser");
    CHECK(!persist::parseEnvelope("{\"schema\":1}", doc), "missing items must fail the shared parser");
    CHECK(!persist::parseEnvelope("{\"schema\":1,\"items\":{}}", doc), "non-array items must fail the shared parser");
    CHECK(!persist::parseEnvelope("not json", doc), "garbage must fail the shared parser");
    CHECK(persist::classifyLoad(true, false) == persist::loadState::CORRUPT,
          "schema-invalid bytes must classify CORRUPT");
    CHECK(persist::classifyLoad(false, false) == persist::loadState::MISSING,
          "missing file must classify MISSING");
    CHECK(persist::classifyLoad(true, true) == persist::loadState::OK,
          "valid bytes must classify OK");

    // the shared ordering rule IS the downloads newest-first rule (one
    // implementation for every store): stable sort by ts desc
    std::vector<std::string> unsorted = {
        downloads::itemToJson(makeItem("nhentai", "a", 0, 5)),
        downloads::itemToJson(makeItem("nhentai", "b", 0, 9)),
        downloads::itemToJson(makeItem("nhentai", "c", 0, 7)),
        downloads::itemToJson(makeItem("nhentai", "d", 0, 9)),
    };
    persist::normalizeNewestFirst(unsorted);
    std::vector<std::string> ids;
    for (size_t i = 0; i < unsorted.size(); i++) {
        downloads::Item it;
        CHECK(downloads::itemFromJson(unsorted[i], it), "normalized row %zu must parse", i);
        ids.push_back(it.id);
    }
    CHECK(ids.size() == 4 && ids[0] == "b" && ids[1] == "d" && ids[2] == "c" && ids[3] == "a",
          "shared normalize must be the newest-first stable ts-desc rule");
    // and the shared ts reader agrees with the item schema's ts field
    CHECK(persist::itemTs(itemStrings[0]) == 1797012345LL,
          "shared itemTs must read the manifest ts");
    CHECK(persist::itemTs(itemStrings[1]) == 1797012300LL,
          "shared itemTs must read the paused item's ts");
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
    // the probe succeeds WITH learning a count: the learned count is a
    // session-scoped LOWER bound, never a final total (rework card
    // t_5641a061 gap 1): the manifest is NOT touched and planning
    // continues past the high-water mark (missing 1..bound batch + a
    // probe above the bound)
    downloads::Scheduler::Outcome learnOutcome;
    learnOutcome.ok = true;
    learnOutcome.learnedPages = 3;
    CHECK(!sched.onOutcome("e-hentai", "U", 2, learnOutcome), "a learned lower bound must not touch the manifest");
    downloads::Item *uIt = downloads::findItem(sched.items(), "e-hentai", "U");
    CHECK(uIt != nullptr && uIt->pages == 0, "the total must stay unknown after learning, pages=%d",
          uIt == nullptr ? -1 : uIt->pages);
    CHECK(sched.lowerBound("e-hentai", "U") == 3, "the bound must be 3, got %d", sched.lowerBound("e-hentai", "U"));
    cache.markCached(unk, 2);
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.pages.size() == 2 && plan.pages[0] == 3 && plan.pages[1] == 4,
          "must continue past the high-water mark (miss batch + probe above the bound), got %zu pages",
          plan.pages.size());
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

    // end-of-gallery proof (rework cards t_5641a061 gap 1 + t_78b5136b):
    // a pages == 0 item settles ONLY when the outcome carries the adapter's
    // explicit clamp proof: the failed page is BEYOND the learned bound,
    // with no higher count learned, so pages := the bound (active +
    // complete). A double failure WITHIN the bound is a real failure:
    // pause, never a proof - even when the outcome carries proof state
    // from an earlier clamp, because the failed page sits inside the
    // proven territory (a within-bound failure must pause, guard test).
    downloads::Item u = makeItem("e-hentai", "U", 0, 50);
    u.token = "tokU";
    sched.setItems(std::vector<downloads::Item>{u});
    // page 1 succeeds and teaches the bound of 1 (manifest untouched)
    downloads::Scheduler::Outcome ok1;
    ok1.ok = true;
    ok1.learnedPages = 1;
    CHECK(!sched.onOutcome("e-hentai", "U", 1, ok1), "a learned bound must not touch the manifest");
    cache.markCached(u, 1); // page 1 succeeded earlier in the run
    CHECK(sched.lowerBound("e-hentai", "U") == 1, "bound must be 1");
    // page 2 fails twice beyond the bound of 1, carrying the parse-proven
    // clamp: no higher count learned, so the bound IS the proven count
    downloads::Scheduler::Outcome f1;
    f1.ok = false;
    f1.transportOk = true;
    f1.httpStatus = 404;
    f1.endProofCount = 1; // explicit proof bound to the current bound of 1
    CHECK(!sched.onOutcome("e-hentai", "U", 2, f1), "first beyond-end proof failure must not change the manifest");
    downloads::Scheduler::Outcome f2 = f1;
    CHECK(sched.onOutcome("e-hentai", "U", 2, f2), "beyond-end second proof failure must settle the manifest");
    downloads::Item *uIt = downloads::findItem(sched.items(), "e-hentai", "U");
    CHECK(uIt != nullptr && uIt->pages == 1, "end-of-gallery must settle pages := the bound 1, got %d", uIt == nullptr ? -1 : uIt->pages);
    CHECK(uIt != nullptr && uIt->state == "active" && uIt->note.empty(),
          "end-of-gallery is completion, not an error");
    downloads::Scheduler::Plan uplan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(uplan.pages.empty(), "a settled end-of-gallery item must plan nothing");

    // a double failure WITHIN the bound: a real failure - pause with the
    // note, the total stays unknown (no proof happened)
    downloads::Item v = makeItem("e-hentai", "V", 0, 49);
    v.token = "tokV";
    sched.setItems(std::vector<downloads::Item>{v});
    downloads::Scheduler::Outcome okV;
    okV.ok = true;
    okV.learnedPages = 5; // bound 5
    CHECK(!sched.onOutcome("e-hentai", "V", 1, okV), "a learned bound must not touch the manifest");
    cache.markCached(v, 1);
    downloads::Scheduler::Outcome vf = f1; // 404 on page 2, within the bound of 5
    CHECK(!sched.onOutcome("e-hentai", "V", 2, vf), "first in-bound failure must not change the manifest");
    CHECK(sched.onOutcome("e-hentai", "V", 2, vf), "second in-bound failure must change the manifest");
    downloads::Item *vIt = downloads::findItem(sched.items(), "e-hentai", "V");
    CHECK(vIt != nullptr && vIt->state == "paused" && vIt->pages == 0,
          "an in-bound double failure must pause without settling, state=%s pages=%d",
          vIt == nullptr ? "?" : vIt->state.c_str(), vIt == nullptr ? -1 : vIt->pages);
    CHECK(vIt != nullptr && vIt->note == "server error (HTTP 404)",
          "an in-bound pause must record the note: %s", vIt == nullptr ? "" : vIt->note.c_str());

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
// 5b. Generic failures are NOT end-of-gallery proof (rework card t_78b5136b):
// a transport/HTTP failure beyond the learned bound must follow the
// retry-once-then-pause-with-note path - it must NEVER convert the learned
// lower bound (or a higher count observed during the failed request) into a
// final total. Only the parsed grid-chain clamp proof settles an unknown
// total (see the U case in testSchedulerOutcomes and the full settle flow in
// testUnknown40PageGallery).
// ---------------------------------------------------------------------------
static void testFailuresAreNotEndProof() {
    downloads::Scheduler::Outstanding none;

    // transport failure beyond the bound: retry once, then PAUSE at 20
    {
        downloads::Scheduler sched;
        FakeCache cache;
        downloads::Item a = makeItem("e-hentai", "T", 0, 70);
        sched.setItems(std::vector<downloads::Item>{a});
        downloads::Scheduler::Outcome ok1;
        ok1.ok = true;
        ok1.learnedPages = 20; // grid batch 1 taught the bound of 20
        CHECK(!sched.onOutcome("e-hentai", "T", 1, ok1), "learning the bound must not touch the manifest");
        cache.markCached(a, 1);
        CHECK(sched.lowerBound("e-hentai", "T") == 20, "bound must be 20");
        downloads::Scheduler::Outcome tf;
        tf.ok = false;
        tf.transportOk = false;
        tf.transportError = "Operation timedout";
        CHECK(!sched.onOutcome("e-hentai", "T", 21, tf), "first transport failure beyond the bound must not settle");
        CHECK(sched.onOutcome("e-hentai", "T", 21, tf), "second transport failure must change the manifest (pause)");
        downloads::Item *tIt = downloads::findItem(sched.items(), "e-hentai", "T");
        CHECK(tIt != nullptr && tIt->pages == 0, "a transport failure beyond bound 20 must NOT settle at 20, got %d",
              tIt == nullptr ? -1 : tIt->pages);
        CHECK(tIt != nullptr && tIt->state == "paused", "the no-proof transport failure must pause the item");
        CHECK(tIt != nullptr && tIt->note == "network error - connection stalled or lost: Operation timedout",
              "the pause must carry the transport note: %s", tIt == nullptr ? "" : tIt->note.c_str());
    }

    // HTTP failure (429) beyond the bound: same retry-once-then-pause path
    {
        downloads::Scheduler sched;
        FakeCache cache;
        downloads::Item a = makeItem("e-hentai", "R", 0, 71);
        sched.setItems(std::vector<downloads::Item>{a});
        downloads::Scheduler::Outcome ok1;
        ok1.ok = true;
        ok1.learnedPages = 20;
        CHECK(!sched.onOutcome("e-hentai", "R", 1, ok1), "learning the bound must not touch the manifest");
        cache.markCached(a, 1);
        downloads::Scheduler::Outcome f429;
        f429.ok = false;
        f429.transportOk = true;
        f429.httpStatus = 429;
        CHECK(!sched.onOutcome("e-hentai", "R", 21, f429), "first 429 beyond the bound must not settle");
        CHECK(sched.onOutcome("e-hentai", "R", 21, f429), "second 429 must change the manifest (pause)");
        downloads::Item *rIt = downloads::findItem(sched.items(), "e-hentai", "R");
        CHECK(rIt != nullptr && rIt->pages == 0, "a 429 beyond bound 20 must NOT settle at 20, got %d",
              rIt == nullptr ? -1 : rIt->pages);
        CHECK(rIt != nullptr && rIt->state == "paused", "the no-proof HTTP failure must pause the item");
        CHECK(rIt != nullptr && rIt->note == "rate-limited (HTTP 429) - retry later",
              "the pause must carry the HTTP note: %s", rIt == nullptr ? "" : rIt->note.c_str());
    }

    // failure beyond the OLD bound while a HIGHER count was observed during
    // the failed request: settles at neither 20 nor 40 - pause without
    // converting any bound into a final total
    {
        downloads::Scheduler sched;
        FakeCache cache;
        downloads::Item a = makeItem("e-hentai", "H", 0, 72);
        sched.setItems(std::vector<downloads::Item>{a});
        downloads::Scheduler::Outcome ok1;
        ok1.ok = true;
        ok1.learnedPages = 20; // bound 20 learned cleanly
        CHECK(!sched.onOutcome("e-hentai", "H", 1, ok1), "learning the bound must not touch the manifest");
        cache.markCached(a, 1);
        CHECK(sched.lowerBound("e-hentai", "H") == 20, "bound must be 20");
        downloads::Scheduler::Outcome tf;
        tf.ok = false;
        tf.transportOk = false;
        tf.transportError = "Transfer closed with outstanding read data";
        tf.learnedPages = 40; // the failed request's resolve saw a higher count
        CHECK(!sched.onOutcome("e-hentai", "H", 21, tf), "first failure observing 40 must not settle");
        CHECK(sched.onOutcome("e-hentai", "H", 21, tf), "second failure observing 40 must change the manifest (pause)");
        downloads::Item *hIt = downloads::findItem(sched.items(), "e-hentai", "H");
        CHECK(hIt != nullptr && hIt->pages == 0, "a failure observing a higher count must NOT settle at 40 (or 20), got %d",
              hIt == nullptr ? -1 : hIt->pages);
        CHECK(hIt != nullptr && hIt->state == "paused", "the higher-count failure must pause the item");
        CHECK(hIt != nullptr && hIt->note == "network error - connection stalled or lost: Transfer closed with outstanding read data",
              "the pause must carry the transport note: %s", hIt == nullptr ? "" : hIt->note.c_str());
        // a resumed run keeps working: the bound still plans its batch (the
        // 8-job window fills before the probe page is reached)
        CHECK(sched.resumeItem("e-hentai", "H"), "resume must find H");
        downloads::Scheduler::Plan plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
        CHECK(plan.id == "H" && !plan.pages.empty() && plan.pages[0] == 2 &&
              plan.pages.size() == downloads::MAX_PENDING_DOWNLOAD_JOBS,
              "a resumed no-proof failure must keep planning past the high-water mark");
    }
}

// ---------------------------------------------------------------------------
// 5b2. Stale end proof from a LOWER count is rejected (rework card
// t_269bace8): the proof must be bound to the CURRENT high-water count.
// Exact review reproduction: lower bound 20 with a valid clamp proof at 20,
// then the chain successfully learns 40, then page-41 failures carry the
// now-stale proof (count 20). The scheduler must REJECT that proof: the
// double failure retries once, then pauses with the failure note, and the
// total stays UNKNOWN (pages == 0) - never settled at 40 on a proof that
// was invalidated by the advance. A genuine fresh proof may settle only at
// the exact count it proved (covered by testUnknown40PageGallery).
// ---------------------------------------------------------------------------
static void testStaleProofFromLowerCountIsRejected() {
    // HTTP variant: the review's exact reproduction (429 pair, stale proof)
    {
        downloads::Scheduler sched;
        downloads::Item a = makeItem("e-hentai", "X", 0, 74);
        a.token = "tokX";
        sched.setItems(std::vector<downloads::Item>{a});
        downloads::Scheduler::Outcome ok;
        ok.ok = true;
        ok.learnedPages = 20; // grid batch 1: bound 20, clamp proven at 20
        CHECK(!sched.onOutcome("e-hentai", "X", 1, ok), "learning bound 20 must not touch the manifest");
        ok.learnedPages = 40; // a later grid fetch ADVANCES the high-water
        CHECK(!sched.onOutcome("e-hentai", "X", 2, ok), "learning bound 40 must not touch the manifest");
        CHECK(sched.lowerBound("e-hentai", "X") == 40, "bound must be 40, got %d",
              sched.lowerBound("e-hentai", "X"));
        downloads::Scheduler::Outcome f429;
        f429.ok = false;
        f429.transportOk = true;
        f429.httpStatus = 429;
        f429.learnedPages = 40;               // fresh count observed at the failure
        f429.endProofCount = 20;             // STALE proof from the superseded clamp
        CHECK(!sched.onOutcome("e-hentai", "X", 41, f429),
              "first page-41 failure with stale proof must retry, not settle");
        CHECK(sched.onOutcome("e-hentai", "X", 41, f429),
              "second page-41 failure with stale proof must change the manifest (pause)");
        downloads::Item *xIt = downloads::findItem(sched.items(), "e-hentai", "X");
        CHECK(xIt != nullptr && xIt->pages == 0,
              "stale proof from count 20 must NOT settle the item at 40, got %d",
              xIt == nullptr ? -1 : xIt->pages);
        CHECK(xIt != nullptr && xIt->state == "paused",
              "the stale-proof double failure must pause the item");
        CHECK(xIt != nullptr && xIt->note == "rate-limited (HTTP 429) - retry later",
              "the pause must carry the failure note: %s", xIt == nullptr ? "" : xIt->note.c_str());
    }
    // transport variant: same sequence, transport failure instead of 429
    {
        downloads::Scheduler sched;
        downloads::Item a = makeItem("e-hentai", "Y", 0, 75);
        a.token = "tokY";
        sched.setItems(std::vector<downloads::Item>{a});
        downloads::Scheduler::Outcome ok;
        ok.ok = true;
        ok.learnedPages = 20;
        CHECK(!sched.onOutcome("e-hentai", "Y", 1, ok), "learning bound 20 must not touch the manifest");
        ok.learnedPages = 40;
        CHECK(!sched.onOutcome("e-hentai", "Y", 2, ok), "learning bound 40 must not touch the manifest");
        downloads::Scheduler::Outcome tf;
        tf.ok = false;
        tf.transportOk = false;
        tf.transportError = "Operation timedout";
        tf.learnedPages = 40;
        tf.endProofCount = 20; // STALE proof from the superseded clamp
        CHECK(!sched.onOutcome("e-hentai", "Y", 41, tf),
              "first page-41 transport failure with stale proof must retry, not settle");
        CHECK(sched.onOutcome("e-hentai", "Y", 41, tf),
              "second page-41 transport failure with stale proof must change the manifest (pause)");
        downloads::Item *yIt = downloads::findItem(sched.items(), "e-hentai", "Y");
        CHECK(yIt != nullptr && yIt->pages == 0,
              "stale proof from count 20 must NOT settle the item at 40, got %d",
              yIt == nullptr ? -1 : yIt->pages);
        CHECK(yIt != nullptr && yIt->state == "paused",
              "the stale-proof double failure must pause the item");
        CHECK(yIt != nullptr && yIt->note == "network error - connection stalled or lost: Operation timedout",
              "the pause must carry the failure note: %s", yIt == nullptr ? "" : yIt->note.c_str());
    }
    // fresh proof AT the current high-water still settles after the normal
    // retry policy (guard: the rejection is staleness, not the gate itself)
    {
        downloads::Scheduler sched;
        downloads::Item a = makeItem("e-hentai", "Z", 0, 76);
        a.token = "tokZ";
        sched.setItems(std::vector<downloads::Item>{a});
        downloads::Scheduler::Outcome ok;
        ok.ok = true;
        ok.learnedPages = 40; // current high-water, freshly proven clamp
        CHECK(!sched.onOutcome("e-hentai", "Z", 1, ok), "learning bound 40 must not touch the manifest");
        downloads::Scheduler::Outcome fp;
        fp.ok = false;
        fp.transportOk = true;
        fp.httpStatus = 429;
        fp.learnedPages = 40;
        fp.endProofCount = 40; // proof bound to the CURRENT count: genuine
        CHECK(!sched.onOutcome("e-hentai", "Z", 41, fp),
              "first failure with FRESH proof must still retry");
        CHECK(sched.onOutcome("e-hentai", "Z", 41, fp),
              "second failure with fresh proof must settle the manifest");
        downloads::Item *zIt = downloads::findItem(sched.items(), "e-hentai", "Z");
        CHECK(zIt != nullptr && zIt->pages == 40,
              "fresh proof must settle pages := 40, got %d", zIt == nullptr ? -1 : zIt->pages);
        CHECK(zIt != nullptr && zIt->state == "active" && zIt->note.empty(),
              "a proven clamp is completion, not an error");
    }
}

// ---------------------------------------------------------------------------
// 5c. Unknown 40-page gallery: continuation past the high-water mark and
// completion ONLY after end-of-gallery is proven (rework card t_5641a061
// gap 1 - the card's required regression test; the old truncation bug
// stopped such an item at the first grid batch of 20)
// ---------------------------------------------------------------------------
static void testUnknown40PageGallery() {
    downloads::Scheduler sched;
    FakeCache cache;
    downloads::Item u = makeItem("e-hentai", "G", 0, 80); // total unknown at add
    u.token = "tokG";
    sched.setItems(std::vector<downloads::Item>{u});
    downloads::Scheduler::Outstanding none;
    downloads::Scheduler::Outcome ok;
    ok.ok = true;

    // phase 1: sequential probe - page 1 resolves and the grid chain's
    // first batch teaches the high-water mark of 20
    downloads::Scheduler::Plan plan =
        sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.id == "G" && plan.pages.size() == 1 && plan.pages[0] == 1,
          "must probe page 1 first");
    ok.learnedPages = 20; // first grid batch: pages 1..20 exist
    CHECK(!sched.onOutcome("e-hentai", "G", 1, ok), "the bound must not touch the manifest");
    cache.markCached(u, 1);
    CHECK(sched.lowerBound("e-hentai", "G") == 20, "bound must be 20, got %d",
          sched.lowerBound("e-hentai", "G"));
    downloads::Item *gIt = downloads::findItem(sched.items(), "e-hentai", "G");
    CHECK(gIt != nullptr && gIt->pages == 0,
          "the total must stay unknown after learning 20, got %d", gIt == nullptr ? -1 : gIt->pages);

    // phase 2: continuation - re-plan and complete pages until the plan
    // reaches past the high-water mark. Pages 1..20 resolve through grid
    // batch 1 (teaching 20); page 21 resolves through grid batch 2 (which
    // teaches 40). The old bug stopped the item at page 20 here.
    bool sawPastBound = false;
    int guard = 0;
    while (guard++ < 200) {
        plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
        if (plan.pages.empty()) break;          // nothing left to plan
        if (plan.pages[0] > 40) break;          // the end-probe: page 41+ does not exist
        for (size_t i = 0; i < plan.pages.size(); i++) {
            int page = plan.pages[i];
            if (page > 40) break; // the end-probe page: it does not exist (phase 3 fails it)
            if (page > 20) sawPastBound = true;
            ok.learnedPages = page <= 20 ? 20 : 40;
            CHECK(!sched.onOutcome("e-hentai", "G", page, ok),
                  "a bound update must not touch the manifest");
            cache.markCached(u, page);
        }
    }
    CHECK(sawPastBound, "planning must continue past the high-water mark of 20");
    gIt = downloads::findItem(sched.items(), "e-hentai", "G");
    CHECK(gIt != nullptr && gIt->pages == 0,
          "the total must STILL be unknown (the end is not proven), got %d",
          gIt == nullptr ? -1 : gIt->pages);
    CHECK(sched.lowerBound("e-hentai", "G") == 40, "bound must be 40, got %d",
          sched.lowerBound("e-hentai", "G"));
    // pages 1..40 all cached, bound 40: the plan must probe page 41 - the
    // item is NOT complete yet (the end is not proven)
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.id == "G" && plan.pages.size() == 1 && plan.pages[0] == 41,
          "must probe page 41 beyond the bound of 40, got %zu pages", plan.pages.size());

    // phase 3: page 41 does not exist - the double failure beyond the bound
    // carries the grid chain's explicit end-of-gallery proof (rework card
    // t_78b5136b) and settles the total at the proven count of 40
    downloads::Scheduler::Outcome f;
    f.ok = false;
    f.transportOk = true;
    f.httpStatus = 404;
    f.learnedPages = 40; // the chain's high-water mark at the proof moment
    f.endProofCount = 40; // genuine parsed-clamp proof, bound to count 40
    CHECK(!sched.onOutcome("e-hentai", "G", 41, f),
          "first beyond-end failure must not change the manifest");
    CHECK(sched.onOutcome("e-hentai", "G", 41, f),
          "beyond-end second failure must settle the manifest");
    gIt = downloads::findItem(sched.items(), "e-hentai", "G");
    CHECK(gIt != nullptr && gIt->pages == 40,
          "end-of-gallery must settle pages := 40, got %d", gIt == nullptr ? -1 : gIt->pages);
    CHECK(gIt != nullptr && gIt->state == "active" && gIt->note.empty(),
          "completion must not be an error");
    plan = sched.plan(cache.probe(), downloads::MAX_PENDING_DOWNLOAD_JOBS, none);
    CHECK(plan.pages.empty(), "a settled 40-page gallery must plan nothing");
    // and it is now provably complete: the cache-only open decision fires
    CHECK(gIt != nullptr &&
          downloads::openModeFor(*gIt, cache.probe()) == downloads::OpenMode::kCacheOnly,
          "a settled complete gallery must open cache-only");
}

// ---------------------------------------------------------------------------
// 5d. Open-path decision (rework card t_5641a061 gap 2): a COMPLETED
// gallery (known total, every page on disk) opens cache-only - zero
// network requests; anything else may use the network
// ---------------------------------------------------------------------------
static void testOpenModeFor() {
    FakeCache cache;
    downloads::Item done = makeItem("nhentai", "D", 4, 10);
    for (int p = 1; p <= 4; p++) cache.markCached(done, p);
    CHECK(downloads::openModeFor(done, cache.probe()) == downloads::OpenMode::kCacheOnly,
          "a fully cached gallery must open cache-only");

    downloads::Item partial = makeItem("nhentai", "P", 4, 10);
    for (int p = 1; p <= 3; p++) cache.markCached(partial, p);
    CHECK(downloads::openModeFor(partial, cache.probe()) == downloads::OpenMode::kNetwork,
          "an incomplete gallery must keep the network open path");

    downloads::Item unknown = makeItem("e-hentai", "U", 0, 10);
    for (int p = 1; p <= 100; p++) cache.markCached(unknown, p); // everything cached
    CHECK(downloads::openModeFor(unknown, cache.probe()) == downloads::OpenMode::kNetwork,
          "an unknown total can never be PROVEN complete: kNetwork");

    downloads::Item empty = makeItem("nhentai", "E", 4, 10);
    CHECK(downloads::openModeFor(empty, cache.probe()) == downloads::OpenMode::kNetwork,
          "nothing cached: kNetwork");

    // completion is page-based, not state-based: a paused item with every
    // page on disk still opens cache-only
    downloads::Item pausedDone = makeItem("nhentai", "Q", 2, 10, "paused");
    cache.markCached(pausedDone, 1);
    cache.markCached(pausedDone, 2);
    CHECK(downloads::openModeFor(pausedDone, cache.probe()) == downloads::OpenMode::kCacheOnly,
          "completion is page-based, not state-based");
}

// ---------------------------------------------------------------------------
// 6. Resume/replay across a simulated launch
// ---------------------------------------------------------------------------
static void testResumeReplay() {
    // "across a launch": the manifest is reloaded through the SHARED
    // persistence envelope (the device path: item strings -> envelope
    // bytes -> parse -> normalize -> items); nothing else survives (netq
    // queues are in-memory by design).
    std::vector<downloads::Item> items;
    downloads::Item a = makeItem("nhentai", "A", 10, 300); // first (newest)
    downloads::Item b = makeItem("e-hentai", "B", 6, 200);
    downloads::Item paused = makeItem("nhentai", "P", 4, 100, "paused");
    items.push_back(a);
    items.push_back(b);
    items.push_back(paused);
    std::vector<std::string> itemStrings;
    for (size_t i = 0; i < items.size(); i++)
        itemStrings.push_back(downloads::itemToJson(items[i]));
    std::string bytes = persist::serializeEnvelope(itemStrings);

    downloads::Scheduler sched;
    std::vector<downloads::Item> loaded;
    persist::document doc;
    CHECK(persist::parseEnvelope(bytes, doc), "manifest envelope must reload");
    persist::normalizeNewestFirst(doc.items); // the loadStore normalize step
    for (size_t i = 0; i < doc.items.size(); i++) {
        downloads::Item it;
        if (downloads::itemFromJson(doc.items[i], it)) loaded.push_back(it);
    }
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
    testItemJson();
    testPersistComposition();
    testManifestOps();
    testCacheProbing();
    testSchedulerPlan();
    testSchedulerOutcomes();
    testFailuresAreNotEndProof();
    testStaleProofFromLowerCountIsRejected();
    testUnknown40PageGallery();
    testOpenModeFor();
    testResumeReplay();
    printf("download_test: %d checks, %d failures\n", g_checks, g_failures);
    if (g_failures != 0) {
        printf("HOST TEST FAILED\n");
        return 1;
    }
    printf("HOST TEST PASSED\n");
    return 0;
}
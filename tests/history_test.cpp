// Host-side unit tests for the read-history store (source/history.cpp,
// card t_0e256f48, v2.0.0 design spec sections 1.2-1.3).
//
// The record shape, the (site, id) dedupe rule, the record flow and the
// reopen rebuild are pure C++17 + vendored rapidjson (the search_path /
// site_eh / persist pattern): these tests run the EXACT code that ships
// on the Switch, including the cross-module composition with the shared
// persistence layer (recordIn -> serializeEnvelope -> parseEnvelope) and
// the committed envelope fixtures (their items ARE valid history records).
//
// What this proves (the G1 history contract):
//  * entryToJson is deterministic and omits empty replay fields (the spec
//    section 1.3 record shape); jsonToEntry tolerates missing/null
//    token/media_id/title/ts and rejects unusable items;
//  * the dedupe key is (site, id); items without a usable key get the
//    empty key (never deduped against);
//  * recordIn inserts at index 0, moves re-opened galleries to the top
//    instead of duplicating them, and enforces the cap by dropping the
//    tail (oldest);
//  * comicFromEntry rebuilds the model::comic the existing open path
//    consumes (replay fields token/media_id; pages/timestamp stay 0);
//  * history items survive the shared envelope byte-exact.
//
// Build & run (host toolchain, from the repo root):
//   g++ -std=c++17 -Wall -Wextra -Iinclude -Itests/host_stub
//       tests/history_test.cpp source/history.cpp source/persist.cpp
//       -o build/history_test
//   ./build/history_test tests/fixtures
//
// Exit code 0 = all checks passed.
#include "history.hpp"
#include "persist.hpp"

#include <cstdio>
#include <string>
#include <vector>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond, msg)                                                    \
    do {                                                                    \
        ++g_checks;                                                         \
        if (!(cond)) {                                                      \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, (msg));     \
            ++g_failures;                                                   \
        } else {                                                            \
            std::printf("ok   %s\n", (msg));                                \
        }                                                                   \
    } while (0)

static bool readFile(const std::string& path, std::string& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[4096];
    size_t n;
    out.clear();
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    bool ok = (ferror(f) == 0);
    fclose(f);
    return ok;
}

// The canonical record of the committed envelope fixture (persist_test
// shares the same item strings): the device byte format IS a valid
// history record.
static const char* kFixtureItemEh =
    "{\"site\":\"e-hentai\",\"id\":\"4398039\",\"token\":\"1a2b3c\","
    "\"title\":\"Gallery Title\",\"ts\":1797012345}";
static const char* kFixtureItemNh =
    "{\"site\":\"nhentai\",\"id\":\"123456\",\"media_id\":\"2388209\","
    "\"title\":\"Another Gallery\",\"ts\":1797012000}";

static history::entry makeEh(const std::string& id, const std::string& title, long long ts) {
    history::entry e;
    e.site = "e-hentai";
    e.id = id;
    e.token = "tok" + id;
    e.title = title;
    e.ts = ts;
    return e;
}

static history::entry makeNh(const std::string& id, const std::string& title, long long ts) {
    history::entry e;
    e.site = "nhentai";
    e.id = id;
    e.mediaId = "med" + id;
    e.title = title;
    e.ts = ts;
    return e;
}

int main(int argc, char** argv) {
    std::string fixdir = (argc > 1) ? std::string(argv[1]) : std::string("tests/fixtures");

    // -------------------------------------------------------------------
    // record shape: entryToJson (deterministic, replay fields omitted
    // when empty - spec section 1.3)
    // -------------------------------------------------------------------
    {
        history::entry e;
        e.site = "e-hentai";
        e.id = "4398039";
        e.token = "1a2b3c";
        e.title = "Gallery Title";
        e.ts = 1797012345;
        std::string json = history::entryToJson(e);
        CHECK(json == kFixtureItemEh, "entryToJson: canonical e-hentai record (byte-exact)");
        CHECK(json.find("media_id") == std::string::npos, "entryToJson: empty media_id omitted");
    }
    {
        history::entry e;
        e.site = "nhentai";
        e.id = "123456";
        e.mediaId = "2388209";
        e.title = "Another Gallery";
        e.ts = 1797012000;
        std::string json = history::entryToJson(e);
        CHECK(json == kFixtureItemNh, "entryToJson: canonical nhentai record (byte-exact)");
        CHECK(json.find("\"token\"") == std::string::npos, "entryToJson: empty token omitted");
    }
    {
        // deterministic field order + escaping round-trip (quotes,
        // backslash, UTF-8 title bytes pass through)
        history::entry e;
        e.site = "e-hentai";
        e.id = "7";
        e.token = "t\"7";
        e.title = "quote\" back\\slash Gallérie 日本";
        e.ts = -5;
        std::string json = history::entryToJson(e);
        history::entry back;
        CHECK(history::jsonToEntry(json, back), "round-trip: escaped + UTF-8 record parses");
        CHECK(back.site == e.site && back.id == e.id && back.token == e.token &&
              back.title == e.title && back.ts == e.ts, "round-trip keeps every field byte-exact");
    }

    // -------------------------------------------------------------------
    // record shape: jsonToEntry tolerance + rejection
    // -------------------------------------------------------------------
    {
        history::entry out;
        CHECK(history::jsonToEntry(kFixtureItemEh, out), "fixture e-hentai item parses");
        CHECK(out.site == "e-hentai" && out.id == "4398039" && out.token == "1a2b3c" &&
              out.title == "Gallery Title" && out.ts == 1797012345 && out.mediaId.empty(),
              "fixture e-hentai item fields");
        CHECK(history::jsonToEntry(kFixtureItemNh, out), "fixture nhentai item parses");
        CHECK(out.site == "nhentai" && out.id == "123456" && out.mediaId == "2388209" &&
              out.token.empty() && out.title == "Another Gallery" && out.ts == 1797012000,
              "fixture nhentai item fields");
    }
    {
        history::entry out;
        // missing title/ts and null replay fields are tolerated
        CHECK(history::jsonToEntry("{\"site\":\"nhentai\",\"id\":\"9\",\"token\":null,\"media_id\":null}", out),
              "missing title/ts + null replay fields tolerated");
        CHECK(out.title.empty() && out.ts == 0 && out.token.empty() && out.mediaId.empty(),
              "tolerated fields load as empty/0");
        // rejections: no site, no id, empty id, non-object
        CHECK(!history::jsonToEntry("{\"id\":\"9\"}", out), "missing site rejected");
        CHECK(!history::jsonToEntry("{\"site\":\"nhentai\"}", out), "missing id rejected");
        CHECK(!history::jsonToEntry("{\"site\":\"nhentai\",\"id\":\"\"}", out), "empty id rejected");
        CHECK(!history::jsonToEntry("[]", out), "non-object item rejected");
        CHECK(!history::jsonToEntry("garbage", out), "unparseable item rejected");
        CHECK(!history::jsonToEntry("{\"site\":5,\"id\":\"9\"}", out), "non-string site rejected");
    }

    // -------------------------------------------------------------------
    // dedupe key: (site, id)
    // -------------------------------------------------------------------
    {
        history::entry a = makeEh("1", "A", 100);
        history::entry bSameId = makeNh("1", "B", 100); // same id, other site
        CHECK(history::dedupeKeyOf(a) != history::dedupeKeyOf(bSameId),
              "dedupe key includes the site (same id, different site)");
        history::entry a2 = a;
        a2.ts = 200;
        CHECK(history::dedupeKeyOf(a) == history::dedupeKeyOf(a2),
              "dedupe key ignores ts/title (re-open key)");
        history::entry noId = a;
        noId.id.clear();
        CHECK(history::dedupeKeyOf(noId).empty(), "missing id -> empty key");
        history::entry noSite = a;
        noSite.site.clear();
        CHECK(history::dedupeKeyOf(noSite).empty(), "missing site -> empty key");
        // the stored-item hook agrees with the entry form
        CHECK(history::dedupeKeyOfItem(history::entryToJson(a)) == history::dedupeKeyOf(a),
              "dedupeKeyOfItem matches dedupeKeyOf");
        CHECK(history::dedupeKeyOfItem("{\"title\":\"no key\"}").empty(),
              "dedupeKeyOfItem: item without site+id -> empty key");
        CHECK(history::dedupeKeyOfItem("garbage").empty(), "dedupeKeyOfItem: unparseable -> empty key");
    }

    // -------------------------------------------------------------------
    // row freshness label (pure)
    // -------------------------------------------------------------------
    {
        CHECK(history::formatAge(0, 1000) == "unknown", "formatAge: ts 0 -> unknown");
        CHECK(history::formatAge(-5, 1000) == "unknown", "formatAge: negative ts -> unknown");
        CHECK(history::formatAge(1000, 1000) == "just now", "formatAge: zero age -> just now");
        CHECK(history::formatAge(941, 1000) == "just now", "formatAge: 59 s -> just now");
        CHECK(history::formatAge(940, 1000) == "1 min ago", "formatAge: 60 s -> 1 min ago");
        CHECK(history::formatAge(100000 - 3599, 100000) == "59 min ago", "formatAge: 3599 s -> 59 min ago");
        CHECK(history::formatAge(200000 - 3600, 200000) == "1 h ago", "formatAge: 1 h -> 1 h ago");
        CHECK(history::formatAge(200000 - 86399, 200000) == "23 h ago", "formatAge: 86399 s -> 23 h ago");
        CHECK(history::formatAge(200000 - 86400, 200000) == "1 d ago", "formatAge: 24 h -> 1 d ago");
        CHECK(history::formatAge(1000 + 60, 1000) == "just now", "formatAge: clock skew -> just now");
    }

    // -------------------------------------------------------------------
    // record flow: insert, re-open move, cap
    // -------------------------------------------------------------------
    {
        std::vector<std::string> items;
        history::entry a = makeEh("1", "A", 100);
        history::entry b = makeEh("2", "B", 200);
        history::entry c = makeEh("3", "C", 300);
        history::recordIn(items, a, 10);
        history::recordIn(items, b, 10);
        history::recordIn(items, c, 10);
        CHECK(items.size() == 3, "recordIn: three distinct opens -> three items");
        CHECK(history::dedupeKeyOfItem(items[0]) == history::dedupeKeyOf(c),
              "recordIn: newest at index 0");
        // re-open 'a' with a fresh ts: moves to index 0, no duplicate
        history::entry aFresh = a;
        aFresh.ts = 400;
        history::recordIn(items, aFresh, 10);
        CHECK(items.size() == 3, "recordIn: re-open does not duplicate");
        CHECK(history::dedupeKeyOfItem(items[0]) == history::dedupeKeyOf(aFresh),
              "recordIn: re-opened item moves to index 0");
        history::entry back;
        CHECK(history::jsonToEntry(items[0], back) && back.ts == 400,
              "recordIn: re-open carries the fresh ts");
        // cap: tail (oldest) drops
        std::vector<std::string> capped;
        for (int i = 0; i < 6; i++)
            history::recordIn(capped, makeEh(std::to_string(i), "T", 1000 + i), 3);
        CHECK(capped.size() == 3, "recordIn: cap enforced");
        CHECK(history::dedupeKeyOfItem(capped[0]) == history::dedupeKeyOf(makeEh("5", "T", 0)),
              "recordIn: newest kept under cap");
        CHECK(history::dedupeKeyOfItem(capped[2]) == history::dedupeKeyOf(makeEh("3", "T", 0)),
              "recordIn: tail (oldest) dropped under cap");
    }

    // -------------------------------------------------------------------
    // reopen: siteIdFromName + comicFromEntry
    // -------------------------------------------------------------------
    {
        site::SiteId sid;
        CHECK(history::siteIdFromName("nhentai", sid) && sid == site::SITE_NHENTAI,
              "siteIdFromName: nhentai");
        CHECK(history::siteIdFromName("e-hentai", sid) && sid == site::SITE_EHENTAI,
              "siteIdFromName: e-hentai");
        CHECK(!history::siteIdFromName("E-HENTAI", sid), "siteIdFromName: case matters");
        CHECK(!history::siteIdFromName("", sid), "siteIdFromName: empty rejected");
        CHECK(!history::siteIdFromName("dmm", sid), "siteIdFromName: unknown site rejected");
    }
    {
        history::entry e = makeEh("4398039", "Gallery Title", 1797012345);
        model::comic c;
        CHECK(history::comicFromEntry(e, c), "comicFromEntry: e-hentai entry opens");
        CHECK(c.id == "4398039" && c.token == "tok4398039" && c.name == "Gallery Title" &&
              c.site == (int)site::SITE_EHENTAI && c.mediaId.empty(),
              "comicFromEntry: e-hentai replay fields (id/token/site)");
        CHECK(c.pages == 0 && c.timestamp == 0 && c.mediaFType.empty(),
              "comicFromEntry: pages/timestamp stay 0 (record shape carries neither)");
        history::entry n = makeNh("123456", "Another Gallery", 1797012000);
        CHECK(history::comicFromEntry(n, c), "comicFromEntry: nhentai entry opens");
        CHECK(c.id == "123456" && c.mediaId == "med123456" && c.name == "Another Gallery" &&
              c.site == (int)site::SITE_NHENTAI && c.token.empty(),
              "comicFromEntry: nhentai replay fields (id/media_id/site)");
        // unusable entries are rejected and leave out untouched
        model::comic sentinel;
        sentinel.id = "sentinel";
        history::entry bad = n;
        bad.site = "unknown-site";
        CHECK(!history::comicFromEntry(bad, sentinel) && sentinel.id == "sentinel",
              "comicFromEntry: unknown site rejected, out untouched");
        history::entry noId = n;
        noId.id.clear();
        CHECK(!history::comicFromEntry(noId, sentinel) && sentinel.id == "sentinel",
              "comicFromEntry: empty id rejected, out untouched");
    }

    // -------------------------------------------------------------------
    // cross-module composition: history items survive the shared envelope
    // byte-exact (recordIn -> serializeEnvelope -> parseEnvelope)
    // -------------------------------------------------------------------
    {
        std::vector<std::string> items;
        history::recordIn(items, makeEh("1", "A", 100), 1000);
        history::recordIn(items, makeNh("2", "B", 200), 1000);
        std::string envelope = persist::serializeEnvelope(items);
        persist::document doc;
        CHECK(persist::parseEnvelope(envelope, doc), "composed envelope parses");
        CHECK(doc.items.size() == items.size(), "composed envelope keeps the item count");
        bool same = (doc.items.size() == items.size());
        for (size_t i = 0; same && i < items.size(); i++)
            same = (doc.items[i] == items[i]);
        CHECK(same, "composed envelope keeps every item byte-exact");
    }

    // -------------------------------------------------------------------
    // fixture consistency: the committed envelope fixture items ARE valid
    // history records (the device byte format and the record shape agree)
    // -------------------------------------------------------------------
    {
        std::string bytes;
        if (readFile(fixdir + "/persist_envelope_v1.json", bytes)) {
            persist::document doc;
            CHECK(persist::parseEnvelope(bytes, doc) && doc.items.size() == 2,
                  "fixture envelope parses for the history consistency check");
            history::entry e1, e2;
            CHECK(history::jsonToEntry(doc.items[0], e1), "fixture item 0 is a valid history record");
            CHECK(e1.site == "e-hentai" && e1.id == "4398039" && e1.token == "1a2b3c",
                  "fixture item 0 fields");
            CHECK(history::jsonToEntry(doc.items[1], e2), "fixture item 1 is a valid history record");
            CHECK(e2.site == "nhentai" && e2.id == "123456" && e2.mediaId == "2388209",
                  "fixture item 1 fields");
            // and re-serializing the parsed records reproduces the fixture
            // items byte-exact (record shape <-> device format are the same)
            CHECK(history::entryToJson(e1) == doc.items[0], "e-hentai record re-serializes byte-exact");
            CHECK(history::entryToJson(e2) == doc.items[1], "nhentai record re-serializes byte-exact");
        } else {
            CHECK(false, "fixture persist_envelope_v1.json exists");
        }
    }

    if (g_failures == 0) {
        std::printf("history tests: ALL PASS (%d checks)\n", g_checks);
        return 0;
    }
    std::printf("history tests: %d FAILURE(S) of %d checks\n", g_failures, g_checks);
    return 1;
}
// Host-side unit tests for the saved-search store (source/searches.cpp,
// card t_cc2c8dc8, v2.0.0 design spec sections 1.2-1.3).
//
// The record shape, the (site, mode, query) dedupe rule, the record flow,
// the save-side builder and the open-side rebuild are pure C++17 +
// vendored rapidjson (the search_path / site_eh / persist / history
// pattern): these tests run the EXACT code that ships on the Switch,
// including the cross-module composition with the shared persistence
// layer (recordIn -> serializeEnvelope -> parseEnvelope) and the
// composition with the listing path (the round-trip through
// searchpath::listingRequestFor + the URL builders).
//
// What this proves (the G2 saved-search contract):
//  * entryToJson is deterministic and writes tag_id as null / integer per
//    the spec section 1.3 record shape; jsonToEntry tolerates missing/null
//    tag_id and rejects unusable items;
//  * the dedupe key is (site, mode, query); re-saving an existing search
//    moves it to the top instead of duplicating it; the cap drops the tail;
//  * entryFromState derives the record from the CURRENT MainLayout state
//    (SEARCH keeps the normalized wire query; TAG picked keeps name +
//    tag_id; TAG manual keeps the "tag:<name>" query) and rejects the
//    ALL browse (nothing to save);
//  * stateFromEntry fills mode/searchString/searchTag exactly as the
//    interactive path does, and the request round-trip holds:
//    listingRequestFor(stateFromEntry(entryFromState(st))) is
//    wire-equivalent to listingRequestFor(st) - byte-identical for SEARCH
//    and manual TAG (and picked tags without spaces), wire-equivalent for
//    picked tags with spaces (the nhentai tagged URL is byte-identical
//    because it keys on tag_id; the e-hentai f_search values decode to
//    the same query);
//  * saved searches survive the shared envelope byte-exact;
//  * saveDialogFor maps the recordSave commit outcome to the save-search
//    dialog: committed -> the "Search saved" success dialog (body
//    byte-identical to the pre-rework UI), failed -> an honest
//    session-only message that never claims persistence (the failure-path
//    pin for the UI decision, G2 rework card t_fa86478c);
//
// Build & run (host toolchain, from the repo root):
//   g++ -std=c++17 -Wall -Wextra -Iinclude -Itests/host_stub
//       tests/searches_test.cpp source/searches.cpp source/persist.cpp
//       source/search_path.cpp source/site_eh.cpp
//       -o build/searches_test
//   ./build/searches_test tests/fixtures
//
// Exit code 0 = all checks passed.
#include "searches.hpp"
#include "persist.hpp"
#include "search_path.hpp"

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

// ---------------------------------------------------------------------
// Round-trip helpers: the listing request the two states produce must be
// wire-equivalent (the spec section 1.3 open contract).
// ---------------------------------------------------------------------
static bool reqEqual(const searchpath::listingRequest &a,
                     const searchpath::listingRequest &b) {
    return a.query == b.query && a.pageNo == b.pageNo &&
           a.popular == b.popular && a.tagId == b.tagId;
}

// Wire-normalize an eh listing URL: both '+' and "%20" decode to space at
// e-hentai (the '+' wire form is the spec's normalization), so two URLs
// that differ only in that encoding are the same request.
static std::string wireNormalize(const std::string &url) {
    std::string out = url;
    for (size_t i = 0; i < out.size(); i++) {
        if (out.compare(i, 3, "%20") == 0) {
            out.replace(i, 3, " ");
            i += 2;
        } else if (out[i] == '+') {
            out[i] = ' ';
        }
    }
    return out;
}

// The canonical request pair for a state: build it the way the shipping
// path does (MainLayout::loadPage -> searchpath::listingRequestFor, then
// the two site URL builders).
static searchpath::listingRequest reqFor(const searches::searchState &st) {
    return searchpath::listingRequestFor(st.mode, st.searchString, st.searchTag);
}

static bool roundTripExact(const searches::searchState &st, const char *what) {
    searches::entry e;
    if (!searches::entryFromState("e-hentai", st.mode, st.searchString, st.searchTag, 1797012345, e)) {
        CHECK(false, what);
        return false;
    }
    searches::searchState back;
    if (!searches::stateFromEntry(e, back)) {
        CHECK(false, what);
        return false;
    }
    searchpath::listingRequest r1 = reqFor(st);
    searchpath::listingRequest r2 = reqFor(back);
    bool exact = reqEqual(r1, r2);
    CHECK(exact, what);
    if (exact) {
        CHECK(searchpath::nhentaiListingUrl(r1) == searchpath::nhentaiListingUrl(r2),
              (std::string(what) + ": nhentai URL byte-identical").c_str());
        CHECK(searchpath::ehListingUrl(r1, "") == searchpath::ehListingUrl(r2, ""),
              (std::string(what) + ": e-hentai URL byte-identical").c_str());
    }
    return exact;
}

// The canonical spec example (section 1.3): the device byte format.
static const char *kSpecItemSearch =
    "{\"site\":\"e-hentai\",\"mode\":\"search\",\"query\":\"hot+spring\","
    "\"tag_id\":null,\"ts\":1797012345}";
static const char *kSpecItemTag =
    "{\"site\":\"nhentai\",\"mode\":\"tag\",\"query\":\"ai+generated\","
    "\"tag_id\":145703,\"ts\":1797012345}";

int main(int argc, char **argv) {
    (void)argc; (void)argv;

    // -------------------------------------------------------------------
    // record shape: entryToJson (deterministic, spec section 1.3)
    // -------------------------------------------------------------------
    {
        searches::entry e;
        e.site = "e-hentai";
        e.mode = "search";
        e.query = "hot+spring";
        e.tagId = -1;
        e.ts = 1797012345;
        std::string json = searches::entryToJson(e);
        CHECK(json == kSpecItemSearch, "entryToJson: canonical search record (byte-exact, spec example)");
        CHECK(json.find("\"tag_id\":null") != std::string::npos,
              "entryToJson: no picked tag -> tag_id null");
    }
    {
        searches::entry e;
        e.site = "nhentai";
        e.mode = "tag";
        e.query = "ai+generated";
        e.tagId = 145703;
        e.ts = 1797012345;
        std::string json = searches::entryToJson(e);
        CHECK(json == kSpecItemTag, "entryToJson: canonical picked-tag record (byte-exact)");
        CHECK(json.find("\"tag_id\":145703") != std::string::npos,
              "entryToJson: picked tag -> tag_id integer");
    }
    {
        // deterministic field order + escaping round-trip (quotes,
        // backslash, UTF-8 query bytes pass through)
        searches::entry e;
        e.site = "e-hentai";
        e.mode = "search";
        e.query = "quote\" back\\slash Gallérie+日本";
        e.tagId = -1;
        e.ts = -5;
        std::string json = searches::entryToJson(e);
        searches::entry back;
        CHECK(searches::jsonToEntry(json, back), "round-trip: escaped + UTF-8 record parses");
        CHECK(back.site == e.site && back.mode == e.mode && back.query == e.query &&
              back.tagId == e.tagId && back.ts == e.ts,
              "round-trip keeps every field byte-exact");
    }

    // -------------------------------------------------------------------
    // record shape: jsonToEntry tolerance + rejection
    // -------------------------------------------------------------------
    {
        searches::entry e;
        CHECK(searches::jsonToEntry(kSpecItemSearch, e), "jsonToEntry: canonical search record parses");
        CHECK(e.site == "e-hentai" && e.mode == "search" && e.query == "hot+spring" &&
              e.tagId == -1 && e.ts == 1797012345,
              "jsonToEntry: search record fields (tag_id null -> -1)");
    }
    {
        searches::entry e;
        CHECK(searches::jsonToEntry(kSpecItemTag, e), "jsonToEntry: canonical tag record parses");
        CHECK(e.mode == "tag" && e.query == "ai+generated" && e.tagId == 145703,
              "jsonToEntry: tag record fields (tag_id integer)");
    }
    {
        // missing tag_id -> none (hand-edited / future files stay readable)
        const char *noTagId = "{\"site\":\"nhentai\",\"mode\":\"search\",\"query\":\"x\",\"ts\":7}";
        searches::entry e;
        CHECK(searches::jsonToEntry(noTagId, e), "jsonToEntry: missing tag_id tolerated");
        CHECK(e.tagId == -1, "jsonToEntry: missing tag_id -> no picked tag");
        // explicit null -> none
        CHECK(searches::jsonToEntry(kSpecItemSearch, e), "jsonToEntry: null tag_id tolerated");
        CHECK(e.tagId == -1, "jsonToEntry: null tag_id -> no picked tag");
        // missing ts -> 0 (the shared persist rule)
        const char *noTs = "{\"site\":\"nhentai\",\"mode\":\"tag\",\"query\":\"tag:yuri\",\"tag_id\":null}";
        CHECK(searches::jsonToEntry(noTs, e) && e.ts == 0, "jsonToEntry: missing ts -> 0");
    }
    {
        // rejections: unusable items never crash the view, they skip
        searches::entry e;
        CHECK(!searches::jsonToEntry("not json", e), "jsonToEntry: bad JSON rejected");
        CHECK(!searches::jsonToEntry("[]", e), "jsonToEntry: non-object rejected");
        CHECK(!searches::jsonToEntry("{\"mode\":\"search\",\"query\":\"x\"}", e),
              "jsonToEntry: missing site rejected");
        CHECK(!searches::jsonToEntry("{\"site\":\"\",\"mode\":\"search\",\"query\":\"x\"}", e),
              "jsonToEntry: empty site rejected");
        CHECK(!searches::jsonToEntry("{\"site\":\"nhentai\",\"query\":\"x\"}", e),
              "jsonToEntry: missing mode rejected");
        CHECK(!searches::jsonToEntry("{\"site\":\"nhentai\",\"mode\":\"browse\",\"query\":\"x\"}", e),
              "jsonToEntry: unknown mode rejected");
        CHECK(!searches::jsonToEntry("{\"site\":\"nhentai\",\"mode\":\"search\"}", e),
              "jsonToEntry: missing query rejected");
        CHECK(!searches::jsonToEntry("{\"site\":\"nhentai\",\"mode\":\"search\",\"query\":\"\"}", e),
              "jsonToEntry: empty query rejected");
        CHECK(!searches::jsonToEntry("{\"site\":\"nhentai\",\"mode\":\"tag\",\"query\":\"x\",\"tag_id\":-3}", e),
              "jsonToEntry: negative tag_id rejected");
        CHECK(!searches::jsonToEntry("{\"site\":\"nhentai\",\"mode\":\"tag\",\"query\":\"x\",\"tag_id\":\"7\"}", e),
              "jsonToEntry: string tag_id rejected");
    }

    // -------------------------------------------------------------------
    // dedupe: the key is (site, mode, query)
    // -------------------------------------------------------------------
    {
        searches::entry e;
        e.site = "e-hentai";
        e.mode = "search";
        e.query = "hot+spring";
        std::string key = searches::dedupeKeyOf(e);
        CHECK(key == "e-hentai\x1fsearch\x1fhot+spring", "dedupeKeyOf: (site, mode, query) key");
        e.mode = "tag";
        CHECK(searches::dedupeKeyOf(e) != key, "dedupeKeyOf: mode participates in the key");
        e.query = "hot+spring+girl";
        CHECK(searches::dedupeKeyOf(e) != key, "dedupeKeyOf: query participates in the key");
        e.site = "nhentai";
        CHECK(searches::dedupeKeyOf(e) != key, "dedupeKeyOf: site participates in the key");
        e.site = "";
        CHECK(searches::dedupeKeyOf(e).empty(), "dedupeKeyOf: unusable entry -> empty key");
    }
    {
        CHECK(searches::dedupeKeyOfItem(kSpecItemSearch) ==
                  searches::dedupeKeyOfItem(std::string("{\"query\":\"hot+spring\",\"mode\":\"search\",\"site\":\"e-hentai\"}")),
              "dedupeKeyOfItem: stored-item key matches the entry key (field order independent)");
        CHECK(searches::dedupeKeyOfItem("broken").empty(), "dedupeKeyOfItem: unparseable -> empty key");
    }

    // -------------------------------------------------------------------
    // record flow: insert at 0, re-save moves to top, cap drops the tail
    // -------------------------------------------------------------------
    {
        std::vector<std::string> items;
        searches::entry e;
        e.site = "e-hentai";
        e.mode = "search";
        e.query = "hot+spring";
        e.ts = 100;
        searches::recordIn(items, e, 100);
        CHECK(items.size() == 1, "recordIn: first save inserts one item");
        e.ts = 200;
        e.query = "cold+winter";
        searches::recordIn(items, e, 100);
        CHECK(items.size() == 2, "recordIn: a different query inserts a second item");
        CHECK(searches::dedupeKeyOfItem(items[0]) == "e-hentai\x1fsearch\x1f" "cold+winter",
              "recordIn: newest-first order (index 0 = the newest insert)");
        // re-save the EXISTING search: it moves to the top with a fresh
        // ts instead of duplicating (spec section 1.3 dedupe)
        e.query = "hot+spring";
        e.ts = 300;
        searches::recordIn(items, e, 100);
        CHECK(items.size() == 2, "recordIn: re-saving an existing search does not duplicate");
        CHECK(searches::dedupeKeyOfItem(items[0]) == "e-hentai\x1fsearch\x1fhot+spring",
              "recordIn: re-save moves the item to index 0");
        CHECK(persist::itemTs(items[0]) == 300, "recordIn: re-save carries the fresh ts");
    }
    {
        // the cap drops from the TAIL (oldest) - spec section 1.2
        std::vector<std::string> items;
        for (int i = 0; i < 4; i++) {
            searches::entry e;
            e.site = "nhentai";
            e.mode = "search";
            e.query = "q" + std::to_string(i);
            e.ts = 1000 + i;
            searches::recordIn(items, e, 3);
        }
        CHECK(items.size() == 3, "recordIn: cap enforced (4 inserts at cap 3 -> 3 items)");
        CHECK(searches::dedupeKeyOfItem(items[0]) == "nhentai\x1fsearch\x1fq3",
              "recordIn: the newest insert survives at index 0");
        CHECK(searches::dedupeKeyOfItem(items[2]) == "nhentai\x1fsearch\x1fq1",
              "recordIn: the oldest item (q0) was dropped from the tail");
    }

    // -------------------------------------------------------------------
    // save-side builder: the CURRENT state -> entry
    // -------------------------------------------------------------------
    {
        searches::entry e;
        // SEARCH: the raw input normalizes to the wire query
        model::tag noTag;
        noTag.id = -1;
        CHECK(searches::entryFromState("e-hentai", model::searchMode::SEARCH, "hot spring", noTag, 555, e),
              "entryFromState: SEARCH state saves");
        CHECK(e.site == "e-hentai" && e.mode == "search" && e.query == "hot+spring" &&
              e.tagId == -1 && e.ts == 555,
              "entryFromState: SEARCH keeps the normalized wire query, null tag_id");
        // idempotence: the interactive path's already-normalized value
        // passes through unchanged
        CHECK(searches::entryFromState("e-hentai", model::searchMode::SEARCH, "hot+spring", noTag, 555, e) &&
              e.query == "hot+spring",
              "entryFromState: normalizeInput idempotent on normalized input");
    }
    {
        searches::entry e;
        model::tag noTag;
        noTag.id = -1;
        CHECK(!searches::entryFromState("e-hentai", model::searchMode::ALL, "", noTag, 1, e),
              "entryFromState: ALL browse has nothing to save");
        CHECK(!searches::entryFromState("e-hentai", model::searchMode::SEARCH, "   ", noTag, 1, e),
              "entryFromState: empty/whitespace search rejected");
        CHECK(!searches::entryFromState("", model::searchMode::SEARCH, "x", noTag, 1, e),
              "entryFromState: empty site rejected");
    }
    {
        searches::entry e;
        model::tag picked;
        picked.name = "ai generated";
        picked.id = 145703;
        CHECK(searches::entryFromState("nhentai", model::searchMode::TAG, "", picked, 777, e),
              "entryFromState: picked-tag state saves");
        CHECK(e.mode == "tag" && e.query == "ai+generated" && e.tagId == 145703 && e.ts == 777,
              "entryFromState: picked tag keeps the normalized name + tag_id");
        model::tag manual;
        manual.name = "yuri";
        manual.id = -1;
        CHECK(searches::entryFromState("nhentai", model::searchMode::TAG, "", manual, 777, e),
              "entryFromState: manual-tag state saves");
        CHECK(e.mode == "tag" && e.query == "tag:yuri" && e.tagId == -1,
              "entryFromState: manual tag keeps the tag: query, null tag_id");
    }

    // -------------------------------------------------------------------
    // open-side rebuild: entry -> MainLayout state
    // -------------------------------------------------------------------
    {
        searches::entry e;
        e.site = "e-hentai";
        e.mode = "search";
        e.query = "hot+spring";
        e.tagId = -1;
        e.ts = 1;
        searches::searchState st;
        CHECK(searches::stateFromEntry(e, st), "stateFromEntry: search entry fills a state");
        CHECK(st.mode == model::searchMode::SEARCH && st.searchString == "hot+spring" &&
              st.searchTag.id == -1,
              "stateFromEntry: search fill (mode + searchString, no-tag placeholder)");
    }
    {
        searches::entry e;
        e.site = "nhentai";
        e.mode = "tag";
        e.query = "ai+generated";
        e.tagId = 145703;
        e.ts = 1;
        searches::searchState st;
        CHECK(searches::stateFromEntry(e, st), "stateFromEntry: picked-tag entry fills a state");
        CHECK(st.mode == model::searchMode::TAG && st.searchTag.name == "ai+generated" &&
              st.searchTag.id == 145703,
              "stateFromEntry: picked-tag fill (name + id from the record)");
    }
    {
        searches::entry e;
        e.site = "nhentai";
        e.mode = "tag";
        e.query = "tag:yuri";
        e.tagId = -1;
        e.ts = 1;
        searches::searchState st;
        CHECK(searches::stateFromEntry(e, st), "stateFromEntry: manual-tag entry fills a state");
        CHECK(st.mode == model::searchMode::TAG && st.searchTag.name == "yuri" &&
              st.searchTag.id == -1,
              "stateFromEntry: manual-tag fill (the tag: prefix stripped)");
        // tolerant: a hand-edited query without the prefix stays the name
        e.query = "yuri";
        CHECK(searches::stateFromEntry(e, st) && st.searchTag.name == "yuri",
              "stateFromEntry: prefix-less manual query tolerated (whole name)");
    }
    {
        searches::entry e;
        e.site = "nhentai";
        e.mode = "browse"; // unknown mode
        e.query = "x";
        searches::searchState st;
        CHECK(!searches::stateFromEntry(e, st), "stateFromEntry: unknown mode rejected");
        e.mode = "search";
        e.query = "";
        CHECK(!searches::stateFromEntry(e, st), "stateFromEntry: empty query rejected");
    }

    // -------------------------------------------------------------------
    // the open contract: the request round-trip through
    // searchpath::listingRequestFor (spec section 1.3)
    // -------------------------------------------------------------------
    {
        searches::searchState st;
        st.mode = model::searchMode::SEARCH;
        st.searchString = "hot+spring";
        st.searchTag.id = -1;
        roundTripExact(st, "round-trip: SEARCH request byte-identical");
    }
    {
        searches::searchState st;
        st.mode = model::searchMode::TAG;
        st.searchTag.name = "yuri";
        st.searchTag.id = -1;
        roundTripExact(st, "round-trip: manual-TAG request byte-identical");
    }
    {
        searches::searchState st;
        st.mode = model::searchMode::TAG;
        st.searchTag.name = "yuri";
        st.searchTag.id = 12345;
        roundTripExact(st, "round-trip: picked-TAG (no-space name) request byte-identical");
    }
    {
        // picked tag WITH spaces: the stored query is the '+'-normalized
        // name, so the rebuilt request differs only in that encoding.
        // Wire equivalence: the nhentai tagged URL keys on tag_id alone
        // (byte-identical); the e-hentai f_search values decode to the
        // same query ('+' and "%20" both mean space at e-hentai).
        searches::searchState st;
        st.mode = model::searchMode::TAG;
        st.searchTag.name = "ai generated";
        st.searchTag.id = 145703;
        searches::entry e;
        CHECK(searches::entryFromState("nhentai", st.mode, st.searchString, st.searchTag, 1, e),
              "round-trip(spaced): state saves");
        searches::searchState back;
        CHECK(searches::stateFromEntry(e, back), "round-trip(spaced): entry fills a state");
        searchpath::listingRequest r1 = reqFor(st);
        searchpath::listingRequest r2 = reqFor(back);
        CHECK(r1.tagId == 145703 && r2.tagId == 145703,
              "round-trip(spaced): tag_id survives byte-exact");
        CHECK(searchpath::nhentaiListingUrl(r1) == searchpath::nhentaiListingUrl(r2),
              "round-trip(spaced): nhentai tagged URL byte-identical (keys on tag_id)");
        CHECK(wireNormalize(searchpath::ehListingUrl(r1, "")) ==
                  wireNormalize(searchpath::ehListingUrl(r2, "")),
              "round-trip(spaced): e-hentai f_search wire-equivalent (+ vs %20)");
        CHECK(r1.query == "ai generated" && r2.query == "ai+generated",
              "round-trip(spaced): the only difference is the space encoding");
    }

    // -------------------------------------------------------------------
    // composition with the shared envelope (spec section 1.2): items
    // survive serializeEnvelope -> parseEnvelope byte-exact
    // -------------------------------------------------------------------
    {
        std::vector<std::string> items;
        searches::entry a;
        a.site = "e-hentai";
        a.mode = "search";
        a.query = "hot+spring";
        a.ts = 100;
        searches::recordIn(items, a, 100);
        searches::entry b;
        b.site = "nhentai";
        b.mode = "tag";
        b.query = "tag:yuri";
        b.ts = 200;
        searches::recordIn(items, b, 100);
        std::string envelope = persist::serializeEnvelope(items);
        persist::document doc;
        CHECK(persist::parseEnvelope(envelope, doc), "envelope: serialized document parses");
        CHECK(doc.items.size() == 2, "envelope: both items survive");
        CHECK(doc.items[0] == items[0], "envelope: item 0 byte-exact after the round-trip");
        CHECK(doc.items[1] == items[1], "envelope: item 1 byte-exact after the round-trip");
        // and every stored item is a valid record (the view parses rows
        // with the same function)
        for (size_t i = 0; i < doc.items.size(); i++) {
            searches::entry parsed;
            CHECK(searches::jsonToEntry(doc.items[i], parsed),
                  "envelope: stored item parses as a record");
        }
    }

    // -------------------------------------------------------------------
    // display helper
    // -------------------------------------------------------------------
    {
        CHECK(searches::displayQuery("hot+spring") == "hot spring",
              "displayQuery: '+' back to space");
        CHECK(searches::displayQuery("tag:yuri") == "tag:yuri",
              "displayQuery: untouched when there is no '+'");
        CHECK(searches::displayQuery("") == "", "displayQuery: empty stays empty");
    }

    // -------------------------------------------------------------------
    // save-result dialog decision (G2 rework, card t_fa86478c): the UI
    // shows the success dialog ONLY after a successful commit; the
    // failure path is an honest session-only message (the failure-path
    // pin for the UI decision)
    // -------------------------------------------------------------------
    {
        searches::entry e;
        e.site = "e-hentai";
        e.mode = "search";
        e.query = "hot+spring";
        // committed: the success dialog, byte-identical to the pre-rework
        // UI's "Search saved" dialog (the rework keeps it for success)
        searches::saveDialog ok = searches::saveDialogFor(true, e);
        CHECK(ok.title == "Search saved", "saveDialogFor(committed): success title");
        CHECK(ok.body == "e-hentai / search: hot spring",
              "saveDialogFor(committed): success body byte-exact (site / mode: display query)");
        // failed: NOT the success dialog, and honest about persistence
        searches::saveDialog bad = searches::saveDialogFor(false, e);
        CHECK(bad.title != "Search saved", "saveDialogFor(failed): not the success title");
        CHECK(bad.body == "e-hentai / search: hot spring was not written to searches.json: it stays available for this session only",
              "saveDialogFor(failed): session-only body byte-exact (never claims persistence)");
        CHECK(bad.body.find("Search saved") == std::string::npos,
              "saveDialogFor(failed): body never claims the search is saved");
    }
    {
        // tag mode + the 48-char display bound apply to BOTH branches
        // identically (the bound moved from the UI into the decision)
        searches::entry e;
        e.site = "nhentai";
        e.mode = "tag";
        // no '+': the display form equals the query; 51 chars > the 48 bound
        e.query = "q01 q02 q03 q04 q05 q06 q07 q08 q09 q10 q11 q12 q13";
        std::string shown = e.query;
        CHECK(shown.size() > 48, "dialog decision: fixture query exceeds the 48-char bound");
        std::string cut = shown.substr(0, 47) + "...";
        searches::saveDialog ok = searches::saveDialogFor(true, e);
        searches::saveDialog bad = searches::saveDialogFor(false, e);
        CHECK(ok.body.find("nhentai / tag: ") == 0,
              "saveDialogFor: tag-mode prefix (site / mode)");
        CHECK(ok.body.find(cut) != std::string::npos && ok.body.find(shown) == std::string::npos,
              "saveDialogFor(committed): display query bounded at 47 chars + marker");
        CHECK(bad.body.find(cut) != std::string::npos && bad.body.find(shown) == std::string::npos,
              "saveDialogFor(failed): the same bound, identical truncation");
    }

    // -------------------------------------------------------------------
    // store registry: the searches store is wired per spec section 1.2
    // -------------------------------------------------------------------
    {
        CHECK(persist::storeCap(persist::STORE_SEARCHES) == 100,
              "registry: searches cap is 100 (spec section 1.2)");
        CHECK(std::string(persist::storeFileName(persist::STORE_SEARCHES)) == "searches.json",
              "registry: searches file is searches.json (spec section 1.2)");
    }

    std::printf("searches store: %d checks, %d failures\n", g_checks, g_failures);
    if (g_failures == 0) {
        std::printf("ALL PASS\n");
        return 0;
    }
    std::printf("FAILURES: %d\n", g_failures);
    return 1;
}
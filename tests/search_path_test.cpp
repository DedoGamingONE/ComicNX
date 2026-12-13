// Host unit tests for the pure search/listing path (source/search_path.cpp).
//
// D1 (card t_1f847469) root-cause reproduction. The fixtures in tests/fixtures/
// prefixed nh_* / eh_lofi_* are VERBATIM captures of live API responses from
// 2026-12-09 (anonymous; sha256 in tests/README.md), frozen so these tests are
// deterministic. They exercise the exact C++ that ships on the Switch: the
// search-path module is pure std C++ + vendored rapidjson by design (no
// libnx/swurl/Plutonium), so it builds and runs on a host toolchain.
//
// What this proves (the D1 contract):
//  * a recorded live nhentai v2 /search response, run through the REAL parser
//    (parseGalleryListBody -> getComicListItem), yields renderable comics;
//  * the manual "tag:<name>" query the app builds for a tag search produces
//    the exact wire URL both sites accept;
//  * every failure mode (transport error, 429, 4xx/5xx, bad JSON, empty
//    envelope) is classified into a DISTINCT explicit status — no more silent
//    empty page (RC-2);
//  * the display header is derived correctly (and without the old
//    sizeof(std::string) UB);
//  * G4 (card t_509ca024): the hide-AI f_search builder (server-side
//    exclusion term, alone and combined, cursor join rule), the v2 list
//    mapper's tag_ids capture, and the filter predicate in both forms
//    (e-hentai tag-name backstop, nhentai pinned-id 145703) against the
//    recorded live fixtures, including 0-false-drop negative controls.
//
// Build & run (host toolchain, from the repo root):
//   g++ -std=c++17 -Wall -Wextra -I include -I tests/host_stub
//       tests/search_path_test.cpp source/search_path.cpp source/site_eh.cpp
//       -o build/search_path_test
//   ./build/search_path_test tests/fixtures
//
// Exit code 0 = all checks passed.
#include "search_path.hpp"
#include "site_eh.hpp"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond, ...) do { \
    g_checks++; \
    if (!(cond)) { g_failures++; printf("FAIL (%s:%d): ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

static std::string readFile(const std::string& path) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f) { printf("ERROR: cannot open %s\n", path.c_str()); exit(2); }
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int main(int argc, char** argv) {
    std::string dir = (argc > 1) ? argv[1] : "tests/fixtures";
    std::string nhSearch   = readFile(dir + "/nh_search_yuri.json");
    std::string nhEmpty    = readFile(dir + "/nh_search_empty.json");
    std::string nhTagged   = readFile(dir + "/nh_tagged.json");
    std::string nhDetail   = readFile(dir + "/nh_detail.json");
    std::string ehTagYuri  = readFile(dir + "/eh_lofi_tag_yuri.html");
    std::string ehEmpty    = readFile(dir + "/eh_lofi_empty.html");
    std::string lofiSearch = readFile(dir + "/lofi_search.html"); // G4: recorded AI-tagged rows

    // ---- input normalization ---------------------------------------------
    {
        std::string out;
        CHECK(searchpath::normalizeInput("yuri", out) && out == "yuri", "plain tag passthrough");
        CHECK(searchpath::normalizeInput("female protagonists", out) && out == "female+protagonists", "spaces -> '+'");
        CHECK(searchpath::normalizeInput("  padded  ", out) && out == "padded", "leading/trailing ws trimmed");
        CHECK(!searchpath::normalizeInput("", out), "empty rejected");
        CHECK(!searchpath::normalizeInput("   ", out), "whitespace-only rejected");
        CHECK(searchpath::manualTagQuery("yuri") == "tag:yuri", "manual tag query syntax");
    }

    // ---- listing request construction ------------------------------------
    {
        model::tag picked; picked.name = "yuri"; picked.id = 35766; picked.type = "tag";
        model::tag manual; manual.name = "yuri"; manual.id = -1; manual.type = "manual";

        auto all = searchpath::listingRequestFor(model::searchMode::ALL, "", picked);
        CHECK(all.query.empty() && all.tagId == -1, "ALL mode -> empty query, no tagId");

        auto srch = searchpath::listingRequestFor(model::searchMode::SEARCH, "hot+spring", manual);
        CHECK(srch.query == "hot+spring" && srch.tagId == -1, "SEARCH mode -> raw query");

        auto pick = searchpath::listingRequestFor(model::searchMode::TAG, "", picked);
        CHECK(pick.query == "yuri" && pick.tagId == 35766, "picked TAG -> name + id");

        auto man = searchpath::listingRequestFor(model::searchMode::TAG, "", manual);
        CHECK(man.query == "tag:yuri" && man.tagId == -1, "manual TAG -> tag: syntax, no id");
    }

    // ---- URL builders (exact wire format) --------------------------------
    {
        searchpath::listingRequest r;
        r.query = "tag:yuri"; r.pageNo = 1; r.popular = false; r.tagId = -1;
        CHECK(searchpath::nhentaiListingUrl(r) ==
              "https://nhentai.net/api/v2/search?query=tag:yuri&page=1",
              "nhentai manual-tag search URL");

        r.query = ""; r.tagId = 35766; r.pageNo = 2;
        CHECK(searchpath::nhentaiListingUrl(r) ==
              "https://nhentai.net/api/v2/galleries/tagged?tag_id=35766&page=2&per_page=25",
              "nhentai picked-tag URL");

        r.query = ""; r.tagId = -1; r.pageNo = 3;
        CHECK(searchpath::nhentaiListingUrl(r) ==
              "https://nhentai.net/api/v2/galleries?page=3&per_page=25",
              "nhentai browse-all URL");

        r.query = "hot+spring"; r.popular = true; r.pageNo = 1;
        CHECK(searchpath::nhentaiListingUrl(r) ==
              "https://nhentai.net/api/v2/search?query=hot+spring&page=1&sort=popular",
              "nhentai popular search URL");

        // e-hentai lo-fi
        r.query = "tag:yuri"; r.pageNo = 1; r.popular = false;
        CHECK(searchpath::ehListingUrl(r, "") ==
              "https://e-hentai.org/lofi/?f_search=tag%3Ayuri",
              "e-hentai manual-tag URL (colon percent-encoded)");
        r.query = ""; r.pageNo = 1;
        CHECK(searchpath::ehListingUrl(r, "") == "https://e-hentai.org/lofi/",
              "e-hentai browse-all URL");
        r.query = "yuri"; r.pageNo = 2;
        CHECK(searchpath::ehListingUrl(r, "4391940") ==
              "https://e-hentai.org/lofi/?f_search=yuri&next=4391940",
              "e-hentai cursor replay URL");
    }

    // ---- RC-2: failure classification is explicit, never silent ----------
    {
        using model::fetchStatus;
        CHECK(searchpath::classifyFetch(true, 200) == fetchStatus::OK, "200 -> OK");
        CHECK(searchpath::classifyFetch(true, 429) == fetchStatus::RATE_LIMITED, "429 -> RATE_LIMITED");
        CHECK(searchpath::classifyFetch(true, 403) == fetchStatus::HTTP_ERROR, "403 -> HTTP_ERROR");
        CHECK(searchpath::classifyFetch(true, 404) == fetchStatus::HTTP_ERROR, "404 -> HTTP_ERROR");
        CHECK(searchpath::classifyFetch(true, 500) == fetchStatus::HTTP_ERROR, "500 -> HTTP_ERROR");
        // the old code read an UNINITIALIZED statusCode after a curl transport
        // error; now it is an explicit, distinct state
        CHECK(searchpath::classifyFetch(false, 0) == fetchStatus::TRANSPORT_ERROR, "transport err -> TRANSPORT_ERROR");
        CHECK(searchpath::classifyFetch(false, 200) == fetchStatus::TRANSPORT_ERROR, "transport err wins over stale status");

        CHECK(searchpath::statusMessage(fetchStatus::OK, 200).empty(), "OK message empty");
        CHECK(searchpath::statusMessage(fetchStatus::RATE_LIMITED, 429).find("429") != std::string::npos, "rate-limit message cites 429");
        CHECK(searchpath::statusMessage(fetchStatus::HTTP_ERROR, 404).find("404") != std::string::npos, "http-error message cites status");
        CHECK(!searchpath::statusMessage(fetchStatus::TRANSPORT_ERROR, 0).empty(), "transport-error message non-empty");
        CHECK(!searchpath::statusMessage(fetchStatus::NO_RESULTS, 200).empty(), "no-results message non-empty");
    }

    // ---- RECORDED LIVE nhentai /search response -> renderable comics -----
    {
        model::page p = searchpath::parseGalleryListBody(nhSearch);
        CHECK(p.status == model::fetchStatus::OK, "live search body -> OK");
        CHECK(p.comics.size() == 25, "live search body -> 25 comics (got %d)", (int)p.comics.size());
        CHECK(p.maxPages == 1552, "live search num_pages parsed (got %d)", p.maxPages);
        if (p.comics.size() == 25) {
            const model::comic& c = p.comics[0];
            CHECK(c.id == "704319", "item0 id (got %s)", c.id.c_str());
            CHECK(c.mediaId == "4390616", "item0 media_id (got %s)", c.mediaId.c_str());
            CHECK(c.name == "Wife vs. Mistress: Hot Spring Edition (Complete Version)",
                  "item0 english_title (got %s)", c.name.c_str());
            CHECK(c.thumbnailPath == "galleries/4390616/thumb.webp",
                  "item0 thumbnail path (got %s)", c.thumbnailPath.c_str());
            CHECK(c.pages == 42, "item0 num_pages (got %d)", c.pages);
            // list mapper keeps mediaFType size 1 (thumbnail only)
            CHECK(c.mediaFType.size() == 1, "item0 mediaFType size 1 (got %d)", (int)c.mediaFType.size());
            CHECK(c.mediaFType.size() == 1 && c.mediaFType[0] == (int)model::WEBP,
                  "item0 thumbnail FType is WEBP");
        }
    }

    // ---- empty envelope -> explicit NO_RESULTS (not a silent empty page) --
    {
        model::page p = searchpath::parseGalleryListBody(nhEmpty);
        CHECK(p.status == model::fetchStatus::NO_RESULTS, "empty envelope -> NO_RESULTS");
        CHECK(p.comics.empty(), "empty envelope -> 0 comics");
        CHECK(p.maxPages == 1, "empty envelope clamps maxPages to 1");
    }

    // ---- /galleries/tagged (total:null) parses like /search --------------
    {
        model::page p = searchpath::parseGalleryListBody(nhTagged);
        CHECK(p.status == model::fetchStatus::OK, "tagged body -> OK");
        CHECK(p.comics.size() == 25, "tagged body -> 25 comics (got %d)", (int)p.comics.size());
        CHECK(p.maxPages == 535, "tagged num_pages parsed (got %d)", p.maxPages);
        if (p.comics.size())
            CHECK(p.comics[0].id == "704337", "tagged item0 id (got %s)", p.comics[0].id.c_str());
    }

    // ---- bad JSON / error document -> PARSE_ERROR -------------------------
    {
        model::page bad = searchpath::parseGalleryListBody("{not json");
        CHECK(bad.status == model::fetchStatus::PARSE_ERROR, "malformed JSON -> PARSE_ERROR");
        model::page err = searchpath::parseGalleryListBody("{\"error\":\"nope\"}");
        CHECK(err.status == model::fetchStatus::PARSE_ERROR, "error member -> PARSE_ERROR");
        model::page emptyBody = searchpath::parseGalleryListBody("");
        CHECK(emptyBody.status == model::fetchStatus::PARSE_ERROR, "empty body -> PARSE_ERROR");
    }

    // ---- RECORDED LIVE nhentai detail response -> enriched comic ----------
    {
        model::comic c;
        bool ok = searchpath::parseGalleryDetailBody(nhDetail, c);
        CHECK(ok, "detail body parses");
        CHECK(c.id == "704319", "detail id (got %s)", c.id.c_str());
        CHECK(c.mediaId == "4390616", "detail media_id (got %s)", c.mediaId.c_str());
        // title.pretty wins over english/japanese
        CHECK(c.name == "Wife vs. Mistress: Hot Spring Edition",
              "detail name = title.pretty (got %s)", c.name.c_str());
        CHECK(c.coverPath == "galleries/4390616/cover.webp.webp",
              "detail cover path (got %s)", c.coverPath.c_str());
        CHECK(c.thumbnailPath == "galleries/4390616/thumb.webp",
              "detail thumbnail path (got %s)", c.thumbnailPath.c_str());
        CHECK(c.timestamp == 1796832572ULL, "detail upload_date (got %llu)", (unsigned long long)c.timestamp);
        CHECK(c.pages == 42, "detail num_pages (got %d)", c.pages);
        CHECK(c.favorites == 273, "detail num_favorites (got %d)", c.favorites);
        // mediaFType layout [cover, thumbnail, page1..pageN]
        CHECK(c.mediaFType.size() == 44, "detail mediaFType size num_pages+2 (got %d)", (int)c.mediaFType.size());
        if (c.mediaFType.size() == 44) {
            CHECK(c.mediaFType[0] == (int)model::WEBP, "cover FType WEBP (double-ext .webp.webp)");
            CHECK(c.mediaFType[1] == (int)model::WEBP, "thumbnail FType WEBP");
            CHECK(c.mediaFType[2] == (int)model::WEBP, "page1 FType WEBP");
        }
        CHECK(!c.tags.empty(), "detail tags non-empty");
        CHECK(c.tags.size() == 23, "detail tag count (got %d)", (int)c.tags.size());
        // 'english' language tag present -> CLang::UK
        CHECK(c.language == (int)model::CLang::UK, "detail language detected as UK (got %d)", c.language);
    }

    // ---- detail merge: detail wins, list data is the fallback -------------
    {
        model::comic base;
        base.id = "704319"; base.mediaId = "4390616";
        base.name = "list title"; base.timestamp = 0; base.pages = 0;
        base.mediaFType.assign(1, (int)model::WEBP);
        model::comic detail;
        detail.name = "pretty title"; detail.mediaId = ""; detail.coverPath = "galleries/4390616/cover.webp";
        detail.timestamp = 1796832572ULL; detail.pages = 42;
        detail.mediaFType.assign(44, (int)model::WEBP);
        model::tag t; t.name = "yuri"; t.type = "tag"; t.id = 1;
        detail.tags.push_back(t);
        searchpath::mergeComicDetail(base, detail);
        CHECK(base.name == "pretty title", "merge: detail name wins");
        CHECK(base.mediaId == "4390616", "merge: empty detail mediaId keeps base");
        CHECK(base.coverPath == "galleries/4390616/cover.webp", "merge: cover path filled");
        CHECK(base.timestamp == 1796832572ULL, "merge: timestamp filled");
        CHECK(base.pages == 42, "merge: pages filled");
        CHECK(base.mediaFType.size() == 44, "merge: mediaFType replaced when detail has pages");
        CHECK(base.tags.size() == 1 && base.tags[0].name == "yuri", "merge: tags replaced");
    }

    // ---- RECORDED LIVE e-hentai lo-fi tag-search page -> comics -----------
    {
        std::vector<model::comic> comics;
        int rows = site::eh::parseSearchPage(ehTagYuri, comics);
        CHECK(rows == 25, "live EH tag-search page -> 25 rows (got %d)", rows);
        CHECK((int)comics.size() == rows, "EH row count matches comics");
        if (comics.size()) {
            const model::comic& c = comics[0];
            CHECK(c.id == "4391939", "EH row0 gid (got %s)", c.id.c_str());
            CHECK(!c.token.empty(), "EH row0 token present");
            CHECK(!c.thumb.empty() && c.thumb.find("http") == 0, "EH row0 cover thumb URL");
            CHECK(!c.name.empty(), "EH row0 title present");
            CHECK(c.pages > 0, "EH row0 page count parsed (got %d)", c.pages);
        }
        // every row must carry a usable id + token for the reader path
        bool allValid = true;
        for (size_t i = 0; i < comics.size(); i++)
            if (comics[i].id.empty() || comics[i].token.empty()) allValid = false;
        CHECK(allValid, "all EH rows carry id+token");
    }

    // ---- EH empty page -> 0 rows (explicit, parses cleanly) ---------------
    {
        std::vector<model::comic> comics;
        int rows = site::eh::parseSearchPage(ehEmpty, comics);
        CHECK(rows == 0, "EH empty page -> 0 rows (got %d)", rows);
        CHECK(comics.empty(), "EH empty page -> no comics");
    }

    // ---- display header derivation (and the old sizeof UB, fixed) ---------
    {
        model::tag manual; manual.name = "yuri"; manual.id = -1;
        CHECK(searchpath::listingHeader(model::searchMode::ALL, "", manual, false, 1, 5)
                  == "all sort by: date (page: 1/5)",
              "ALL header");
        CHECK(searchpath::listingHeader(model::searchMode::SEARCH, "hot+spring", manual, true, 2, 10)
                  == "hot spring sort by: popular (page: 2/10)",
              "SEARCH header converts '+' to space for display");
        CHECK(searchpath::listingHeader(model::searchMode::TAG, "", manual, false, 1, 1)
                  == "yuri sort by: date (page: 1/1)",
              "TAG header shows bare tag name");
        CHECK(searchpath::listingHeader(model::searchMode::ALL, "", manual, false, 3, 0)
                  == "all sort by: date (page: 3)",
              "loading header omits total (maxPage 0)");
        // ALL mode ignores the popular hint (toggle is blocked for 'all')
        CHECK(searchpath::listingHeader(model::searchMode::ALL, "", manual, true, 1, 5)
                  == "all sort by: date (page: 1/5)",
              "ALL header ignores popular");
    }

    // ---- G4 (t_509ca024): hide-AI f_search builder -----------------------
    {
        searchpath::listingRequest r;
        // toggle OFF must stay byte-identical to the pre-G4 wire format
        r.query = ""; r.pageNo = 1; r.aiExclude = false;
        CHECK(searchpath::ehListingUrl(r, "") == "https://e-hentai.org/lofi/",
              "G4: aiExclude off -> browse-all URL unchanged");
        r.query = "yuri"; r.pageNo = 2;
        CHECK(searchpath::ehListingUrl(r, "4391940") ==
                  "https://e-hentai.org/lofi/?f_search=yuri&next=4391940",
              "G4: aiExclude off -> cursor replay URL unchanged");
        // toggle ON: empty-query browse gets the exclusion term alone
        // (G0 appendix B probe 2: "?f_search=-ai_generated" is honored)
        r.query = ""; r.pageNo = 1; r.aiExclude = true;
        CHECK(searchpath::ehListingUrl(r, "") ==
                  "https://e-hentai.org/lofi/?f_search=-ai_generated",
              "G4: aiExclude on -> f_search=-ai_generated alone");
        // combined with a positive term (appendix B probe 4 shape)
        r.query = "language:english";
        CHECK(searchpath::ehListingUrl(r, "") ==
                  "https://e-hentai.org/lofi/?f_search=language%3Aenglish+-ai_generated",
              "G4: aiExclude on -> combined query+-term, colon still encoded");
        // cursor replay: '&' joins the SAME query string, both shapes
        r.query = "tag:yuri"; r.pageNo = 2;
        CHECK(searchpath::ehListingUrl(r, "4391940") ==
                  "https://e-hentai.org/lofi/?f_search=tag%3Ayuri+-ai_generated&next=4391940",
              "G4: aiExclude on -> combined + &next cursor");
        r.query = ""; r.pageNo = 2;
        CHECK(searchpath::ehListingUrl(r, "4391940") ==
                  "https://e-hentai.org/lofi/?f_search=-ai_generated&next=4391940",
              "G4: aiExclude on -> exclusion-only + &next cursor (not ?next)");
    }

    // ---- G4: v2 LIST mapper captures tag_ids (recorded live shape) --------
    {
        model::page p = searchpath::parseGalleryListBody(nhSearch);
        CHECK(p.comics.size() == 25 && !p.comics[0].tagIds.empty(),
              "G4: live list body parses tag_ids");
        if (p.comics.size() == 25) {
            // recorded item0 carries 23 ids, first 683 / last 141098 (frozen fixture)
            CHECK(p.comics[0].tagIds.size() == 23,
                  "G4: item0 tag_ids size 23 (got %d)", (int)p.comics[0].tagIds.size());
            CHECK(p.comics[0].tagIds.front() == 683 && p.comics[0].tagIds.back() == 141098,
                  "G4: item0 tag_ids keep recorded order (first/last)");
        }
        // the detail mapper keeps its split: named tags in `tags`, no tagIds
        model::comic detail;
        CHECK(searchpath::parseGalleryDetailBody(nhDetail, detail), "G4: detail body parses");
        CHECK(detail.tagIds.empty(), "G4: detail mapper leaves tagIds empty (split preserved)");
        CHECK(!detail.tags.empty(), "G4: detail mapper still fills named tags");
    }

    // ---- G4: the filter predicate, both forms (name + pinned id) ----------
    {
        using searchpath::kAiGeneratedTagId;
        CHECK(kAiGeneratedTagId == 145703, "G4: pinned nhentai tag id is 145703");

        // name form: exact tag name, any namespace, trimmed + case-insensitive
        model::comic c;
        CHECK(!searchpath::hasAiTagByName(c), "G4-name: no tags -> false");
        model::tag yuri; yuri.name = "yuri"; yuri.type = "tag";
        c.tags.push_back(yuri);
        CHECK(!searchpath::hasAiTagByName(c), "G4-name: unrelated tag -> false");
        model::tag ai; ai.name = "ai generated"; ai.type = "other";
        c.tags.push_back(ai);
        CHECK(searchpath::hasAiTagByName(c), "G4-name: 'ai generated' in namespace other -> true");
        c.tags[1].name = "AI Generated";
        CHECK(searchpath::hasAiTagByName(c), "G4-name: case variant -> true (backstop fold)");
        c.tags[1].name = " ai generated ";
        CHECK(searchpath::hasAiTagByName(c), "G4-name: padded variant -> true (trim)");
        c.tags[1].name = "ai-generated";
        CHECK(!searchpath::hasAiTagByName(c), "G4-name: hyphenated slug is NOT the tag name -> false");
        c.tags[1].name = "ai generated x";
        CHECK(!searchpath::hasAiTagByName(c), "G4-name: near-miss longer name -> false");

        // id form: list tag_ids OR enriched named tags carrying the pinned id
        model::comic n;
        CHECK(!searchpath::hasAiTagById(n), "G4-id: empty item -> false");
        n.tagIds = {683, 1643};
        CHECK(!searchpath::hasAiTagById(n), "G4-id: unrelated tag_ids -> false");
        n.tagIds.push_back(kAiGeneratedTagId);
        CHECK(searchpath::hasAiTagById(n), "G4-id: tag_ids contains 145703 -> true");
        model::comic e; // enriched detail shape: id on a NAMED tag
        model::tag aiTag; aiTag.name = "ai generated"; aiTag.id = kAiGeneratedTagId;
        e.tags.push_back(aiTag);
        CHECK(searchpath::hasAiTagById(e), "G4-id: enriched tag id 145703 -> true");
        // uniform predicate: either form fires
        CHECK(searchpath::isAiGenerated(n) && searchpath::isAiGenerated(e),
              "G4-uni: isAiGenerated fires on either form");
        // c currently carries yuri + the near-miss name: neither form fires
        CHECK(!searchpath::isAiGenerated(c), "G4-uni: name-form near-miss comic -> false");
        CHECK(!searchpath::isAiGenerated(model::comic()), "G4-uni: bare comic -> false");

        // in-place filters: stable order, honest drop counts
        std::vector<model::comic> v;
        auto mk = [](const char* id, bool aiByName, int extraTagId) {
            model::comic x; x.id = id;
            if (aiByName) { model::tag t; t.name = "ai generated"; t.type = "other"; x.tags.push_back(t); }
            if (extraTagId > 0) x.tagIds.push_back(extraTagId);
            return x;
        };
        v.push_back(mk("a", false, 0));
        v.push_back(mk("b", true, 0));
        v.push_back(mk("c", false, kAiGeneratedTagId));
        v.push_back(mk("d", true, kAiGeneratedTagId));
        v.push_back(mk("e", false, 0));
        std::vector<model::comic> byName = v;
        CHECK(searchpath::filterAiGeneratedByName(byName) == 2, "G4-filter: name form drops 2");
        CHECK(byName.size() == 3 && byName[0].id == "a" && byName[1].id == "c" && byName[2].id == "e",
              "G4-filter: name form keeps survivor order");
        std::vector<model::comic> byId = v;
        CHECK(searchpath::filterAiGeneratedById(byId) == 2, "G4-filter: id form drops 2 (c via tag_ids, d via tag_ids)");
        CHECK(byId.size() == 3 && byId[0].id == "a" && byId[1].id == "b" && byId[2].id == "e",
              "G4-filter: id form keeps survivor order (name-only b survives)");
        std::vector<model::comic> empty;
        CHECK(searchpath::filterAiGeneratedByName(empty) == 0 && empty.empty(),
              "G4-filter: empty vector is safe");
    }

    // ---- G4: predicate against the RECORDED LIVE lo-fi pages --------------
    {
        // lofi_search.html: 25 rows, exactly 4 carry the ai generated tag
        // (frozen 2026-12-11 capture; the namespaced tag table is what the
        // backstop consumes, not the "[AI Generated]" title text)
        std::vector<model::comic> comics;
        int rows = site::eh::parseSearchPage(lofiSearch, comics);
        CHECK(rows == 25 && (int)comics.size() == 25, "G4-live: lofi_search parses 25 rows");
        int dropped = searchpath::filterAiGeneratedByName(comics);
        CHECK(dropped == 4, "G4-live: name filter drops exactly 4 AI rows (got %d)", dropped);
        CHECK((int)comics.size() == 21, "G4-live: 21 rows survive");
        // the dropped set must be exactly the recorded AI gids
        std::string survivors;
        for (size_t i = 0; i < comics.size(); i++) survivors += comics[i].id + ",";
        bool noAiLeft = true;
        for (size_t i = 0; i < comics.size(); i++)
            if (searchpath::isAiGenerated(comics[i])) noAiLeft = false;
        CHECK(noAiLeft, "G4-live: no AI row survives the filter");
        CHECK(survivors.find("4390278") == std::string::npos &&
                  survivors.find("4390207") == std::string::npos &&
                  survivors.find("4390193") == std::string::npos &&
                  survivors.find("4390189") == std::string::npos,
              "G4-live: the 4 recorded AI gids are the dropped ones");
        // the yuri tag-search capture: 8 of 25 rows are AI-tagged
        std::vector<model::comic> yuriComics;
        rows = site::eh::parseSearchPage(ehTagYuri, yuriComics);
        CHECK(rows == 25, "G4-live: eh_lofi_tag_yuri parses 25 rows");
        dropped = searchpath::filterAiGeneratedByName(yuriComics);
        CHECK(dropped == 8, "G4-live: yuri page drops 8 AI rows (got %d)", dropped);
    }

    // ---- G4: id-form negative controls on the recorded nh fixtures --------
    {
        // neither recording contains the pinned id: the toggle must be a
        // verified no-op on non-AI content (no false drops)
        model::page p = searchpath::parseGalleryListBody(nhSearch);
        CHECK(searchpath::filterAiGeneratedById(p.comics) == 0,
              "G4-live: nh search fixture -> 0 false drops");
        p = searchpath::parseGalleryListBody(nhTagged);
        CHECK(searchpath::filterAiGeneratedById(p.comics) == 0,
              "G4-live: nh tagged fixture -> 0 false drops");
    }

    // ---- global sort toggle decision (v2.1.0, card t_e6a4c12c) -----------
    {
        // Live re-probe 2026-12-13 (tools/probe_sort_support.py, evidence
        // on-card): neither site's empty-query browse honors sort. nhentai
        // /api/v2/galleries ignores every sort value (its OpenAPI spec
        // lists only page/per_page) and /api/v2/search rejects an empty
        // query (HTTP 400); e-hentai lo-fi ignores orderby/sort (7 variants,
        // identical gid sequences). So there is nothing to wire for the
        // browse: the ALL-mode toggle stays blocked with an honest per-site
        // statement, and no client-side fake sort over paginated results.
        // Positive control: nhentai /search and /galleries/tagged DO honor
        // the documented sort enum (live reorder verified), so SEARCH/TAG
        // pass the toggle through.
        const char *kTitle = "not possible for all";
        auto nhAll = searchpath::sortToggleFor(model::searchMode::ALL, site::SITE_NHENTAI);
        CHECK(nhAll.blocked, "sort-toggle: ALL mode blocks on nhentai");
        CHECK(nhAll.title == kTitle, "sort-toggle: blocked dialog title is stable");
        CHECK(nhAll.body ==
              "the 'all' browse has no sort parameter (re-probed 2026-12-13).\n"
              "/api/v2/galleries ignores sort; /search needs a query.\n"
              "sort still works inside searches and tag listings.",
              "sort-toggle: nhentai body is the pinned honest text");
        auto ehAll = searchpath::sortToggleFor(model::searchMode::ALL, site::SITE_EHENTAI);
        CHECK(ehAll.blocked, "sort-toggle: ALL mode blocks on e-hentai");
        CHECK(ehAll.title == kTitle, "sort-toggle: blocked dialog title is stable (eh)");
        CHECK(ehAll.body ==
              "the 'all' browse has no sort parameter (re-probed 2026-12-13).\n"
              "lo-fi ignores sort and orderby; listings are newest first.",
              "sort-toggle: e-hentai body is the pinned honest text");
        // The bodies stay ASCII-only (the card rule: no em dashes in
        // committed content) and inside the line budget the shipping dialog
        // geometry pins (tests/test_dialog_layout.cpp): longest line <= 64
        // chars, at most 3 lines (the hide-ai-toggle dialog precedent).
        const searchpath::sortToggleDecision *bodies[] = {&nhAll, &ehAll};
        for(size_t i = 0; i < 2; i++) {
            bool ascii = true;
            size_t worst = 0, run = 0;
            int lines = 1;
            for(char c : bodies[i]->body) {
                if((unsigned char)c > 127) ascii = false;
                if(c == '\n') { if(run > worst) worst = run; run = 0; lines++; }
                else run++;
            }
            if(run > worst) worst = run;
            CHECK(ascii, "sort-toggle: body is ASCII-only (no em dashes)");
            CHECK(worst <= 64, "sort-toggle: longest body line is <= 64 chars");
            CHECK(lines <= 3, "sort-toggle: body is at most 3 lines");
        }
        // Pass-through modes never block and carry no dialog text (the
        // toggle proceeds exactly as it shipped).
        for(int site = 0; site <= 1; site++) {
            auto s = searchpath::sortToggleFor(model::searchMode::SEARCH, (site::SiteId)site);
            CHECK(!s.blocked && s.title.empty() && s.body.empty(),
                  "sort-toggle: SEARCH passes through (site %d)", site);
            auto t = searchpath::sortToggleFor(model::searchMode::TAG, (site::SiteId)site);
            CHECK(!t.blocked && t.title.empty() && t.body.empty(),
                  "sort-toggle: TAG passes through (site %d)", site);
        }
    }

    printf("%s: %d checks, %d failures\n",
           g_failures == 0 ? "PASSED" : "FAILED", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
// Host unit tests for the E-Hentai lo-fi parser (source/site_eh.cpp).
//
// The fixtures in tests/fixtures/ are verbatim captures of live e-hentai.org
// lo-fi pages (anonymous, 2026-12-08; sha256 in tests/README.md), frozen so
// these tests are deterministic. They exercise the exact C++ that ships on the
// Switch — the parser module is pure std C++ by design (no libnx/swurl).
//
// Build & run (host toolchain, from the repo root):
//   g++ -std=c++17 -I include -I tests/host_stub tests/site_eh_test.cpp source/site_eh.cpp -o build/site_eh_test
//   ./build/site_eh_test tests/fixtures
//
// Exit code 0 = all checks passed.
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

static bool hasTag(const std::vector<model::tag>& tags, const char* type, const char* name) {
    for (size_t i = 0; i < tags.size(); i++)
        if (tags[i].type == type && tags[i].name == name) return true;
    return false;
}

int main(int argc, char** argv) {
    std::string dir = (argc > 1) ? argv[1] : "tests/fixtures";
    std::string searchHtml  = readFile(dir + "/lofi_search.html");
    std::string galleryHtml = readFile(dir + "/lofi_gallery.html");
    std::string showHtml    = readFile(dir + "/lofi_show1.html");

    // ---- search page: row extraction ------------------------------------
    std::vector<model::comic> comics;
    int rows = site::eh::parseSearchPage(searchHtml, comics);
    CHECK(rows == 25, "expected 25 rows, got %d", rows);
    CHECK((int)comics.size() == rows, "comic vector size %zu != rows %d", comics.size(), rows);
    if ((int)comics.size() != rows) return 1;

    // every row must carry the fields the app needs
    std::vector<std::string> seenIds;
    for (size_t i = 0; i < comics.size(); i++) {
        const model::comic& c = comics[i];
        CHECK(!c.id.empty(), "row %zu: empty id", i);
        CHECK(!c.token.empty(), "row %zu (gid %s): empty token", i, c.id.c_str());
        CHECK(!c.name.empty(), "row %zu: empty name", i);
        CHECK(c.thumb.rfind("https://ehgt.org/", 0) == 0, "row %zu: bad thumb %s", i, c.thumb.c_str());
        CHECK(c.pages > 0, "row %zu (gid %s): pages == %d", i, c.id.c_str(), c.pages);
        CHECK(c.timestamp > 1600000000ULL, "row %zu (gid %s): bad timestamp %llu", i, c.id.c_str(), (unsigned long long)c.timestamp);
        seenIds.push_back(c.id);
    }
    // ids unique on the page
    for (size_t i = 0; i < seenIds.size(); i++)
        for (size_t k = i + 1; k < seenIds.size(); k++)
            CHECK(seenIds[i] != seenIds[k], "duplicate gid %s at %zu/%zu", seenIds[i].c_str(), i, k);

    // first row of the fixture (verbatim, verified against the live capture)
    const model::comic& c0 = comics[0];
    CHECK(c0.id == "4390306", "row0 id = %s", c0.id.c_str());
    CHECK(c0.token == "9d0af4691c", "row0 token = %s", c0.token.c_str());
    CHECK(c0.name == "[Alessandro Amoruso] Man Hor 1 [English] (Digital)", "row0 name = %s", c0.name.c_str());
    CHECK(c0.pages == 40, "row0 pages = %d", c0.pages);
    CHECK(c0.timestamp == 1796764500ULL, "row0 timestamp = %llu (want 1796764500 = 2026-12-08T21:15Z)", (unsigned long long)c0.timestamp);
    CHECK(c0.language == model::CLang::UK, "row0 language != UK (%d)", (int)c0.language);
    CHECK(hasTag(c0.tags, "language", "english"), "row0 missing language:english tag");
    CHECK(hasTag(c0.tags, "male", "muscle"), "row0 missing male:muscle tag");
    CHECK(hasTag(c0.tags, "other", "comic"), "row0 missing other:comic tag");
    CHECK(hasTag(c0.tags, "other", "full color"), "row0 missing other:full color tag");
    CHECK(c0.mediaId.empty(), "row0 mediaId should stay empty for EH");

    // last row of the fixture: multi-value language tag ("english, translated")
    const model::comic& cN = comics[comics.size() - 1];
    CHECK(cN.id == "4390176", "last row id = %s", cN.id.c_str());
    CHECK(cN.pages == 30, "last row pages = %d", cN.pages);
    CHECK(cN.language == model::CLang::UK, "last row language != UK (%d)", (int)cN.language);
    CHECK(hasTag(cN.tags, "language", "translated"), "last row missing language:translated tag");
    CHECK(hasTag(cN.tags, "parody", "kampfer"), "last row missing parody:kampfer tag");

    // ---- pagination: footer cursor, NOT the <head> canonical next= -------
    CHECK(site::eh::hasNextPage(searchHtml), "hasNextPage false on a paged result");
    std::string cursor;
    CHECK(site::eh::nextPageCursor(searchHtml, cursor), "nextPageCursor failed");
    // fixture footer: <a href="...&amp;next=4390176">Next Page ></a>
    // (the canonical link in <head> carries next=4390307 — a decoy this test guards)
    CHECK(cursor == "4390176", "cursor = %s (want 4390176, not the canonical's 4390307)", cursor.c_str());
    CHECK(!site::eh::hasNextPage("Invalid page."), "hasNextPage true on a page without Next Page");

    // ---- gallery grid: per-page show tokens ------------------------------
    std::vector<std::string> tokens;
    int maxSeen = 0;
    site::eh::parseGalleryPageTokens(galleryHtml, 4390306, tokens, &maxSeen);
    CHECK(maxSeen == 20, "gallery maxSeen = %d (want 20)", maxSeen);
    CHECK((int)tokens.size() == 20, "gallery tokens = %zu (want 20)", tokens.size());
    if ((int)tokens.size() == 20) {
        CHECK(tokens[0] == "be131f9254", "token[page1] = %s (want be131f9254)", tokens[0].c_str());
        // page-2 token cross-checked against the show page's "Next Page" link
        CHECK(tokens[1] == "35ba948c81", "token[page2] = %s (want 35ba948c81)", tokens[1].c_str());
    }
    // wrong gid must yield nothing (gid filter)
    std::vector<std::string> wrongGidTokens;
    site::eh::parseGalleryPageTokens(galleryHtml, 999999999, wrongGidTokens, &maxSeen);
    CHECK(wrongGidTokens.empty(), "gid filter leaked %zu tokens", wrongGidTokens.size());

    // ---- show page: signed image URL -------------------------------------
    std::string url;
    CHECK(site::eh::parseShowPageImage(showHtml, url), "parseShowPageImage failed on valid show page");
    CHECK(url.rfind("https://", 0) == 0, "show url scheme wrong: %s", url.substr(0, 40).c_str());
    CHECK(url.find("/h/") != std::string::npos, "show url missing /h/ segment");
    CHECK(site::eh::extFromUrl(url) == ".webp", "show url ext = %s", site::eh::extFromUrl(url).c_str());
    CHECK(!url.empty() && url[url.size() - 5] == '.', "show url does not end with an extension: %s", url.c_str());
    // error body -> false
    url.clear();
    CHECK(!site::eh::parseShowPageImage("Invalid page.", url), "parseShowPageImage accepted an error body");
    CHECK(!site::eh::parseShowPageImage("<html><body>nothing here</body></html>", url), "parseShowPageImage accepted a page without img#sm");

    // ---- helpers ----------------------------------------------------------
    CHECK(site::eh::parsePostedDate("2026-12-08 21:15") == 1796764500ULL, "parsePostedDate wrong");
    CHECK(site::eh::parsePostedDate("garbage") == 0, "parsePostedDate accepted garbage");
    CHECK(site::eh::encodeQuery("one piece") == "one%20piece", "encodeQuery space wrong");
    CHECK(site::eh::encodeQuery("a+b-c_d.e~f") == "a+b-c_d.e~f", "encodeQuery unreserved set wrong");
    CHECK(site::eh::encodeQuery("100%&x=1") == "100%25%26x%3D1", "encodeQuery specials wrong");
    CHECK(site::eh::extFromUrl("https://i.nhentai.net/galleries/123/4.jpg") == ".jpg", "extFromUrl jpg wrong");
    CHECK(site::eh::extFromUrl("https://x.example/y.png?a=b") == ".png", "extFromUrl query wrong");
    CHECK(site::eh::extFromUrl("https://x.example/y.JPEG") == ".jpg", "extFromUrl JPEG wrong");
    CHECK(site::eh::extFromUrl("https://x.example/noext") == ".webp", "extFromUrl fallback wrong");
    CHECK(site::eh::decodeEntities("a&amp;b&#039;c&#x27;d&quot;e&lt;f&gt;g") == "a&b'c'd\"e<f>g",
          "decodeEntities wrong: %s", site::eh::decodeEntities("a&amp;b&#039;c&#x27;d&quot;e&lt;f&gt;g").c_str());
    CHECK(site::eh::decodeEntities("plain") == "plain", "decodeEntities mangled plain text");
    CHECK(site::eh::trim("  x  ") == "x", "trim wrong");

    printf("%s: %d checks, %d failures\n", g_failures ? "FAILED" : "PASSED", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
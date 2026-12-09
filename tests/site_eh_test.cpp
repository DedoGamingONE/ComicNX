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
#include <set>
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

    // ---- C8-fix (t_c1af1465): pacing + cache-first helpers ----------------
    // The pure decisions that HttpAdapterBase::throttle()/pace() and
    // web::getPath()/web::downloadFile() now share. This runs the exact
    // host-compilable code that ships on the Switch (source/site_eh.cpp).

    // -- pacing decision (review finding 1) ---------------------------------
    // unthrottled adapters (interval <= 0) never sleep
    CHECK(site::eh::throttleSleepMicroseconds(0.0, 0.0) == 0, "nhentai-style interval 0 must not sleep");
    CHECK(site::eh::throttleSleepMicroseconds(0.0, -1.0) == 0, "negative interval must not sleep");
    // first request / interval already elapsed -> go now
    CHECK(site::eh::throttleSleepMicroseconds(5.0, 1.0) == 0, "elapsed past interval must not sleep");
    CHECK(site::eh::throttleSleepMicroseconds(1.0, 1.0) == 0, "exactly at the interval must not sleep");
    // exact replica of the original on-device formula: floor + 1000us slack
    CHECK(site::eh::throttleSleepMicroseconds(0.0, 1.0) == 1001000, "fresh-request sleep wrong");
    CHECK(site::eh::throttleSleepMicroseconds(0.5, 1.0) == 501000, "mid-interval sleep wrong");
    CHECK(site::eh::throttleSleepMicroseconds(0.25, 2.0) == 1751000, "2s-interval sleep wrong");
    // sub-millisecond remainder still yields the 1ms slack (never 0 mid-interval)
    long long tiny = site::eh::throttleSleepMicroseconds(0.9999999, 1.0);
    CHECK(tiny > 0 && tiny <= 1001, "near-boundary sleep out of range: %lld", tiny);

    // Simulated e-hentai open-gallery flow, paced with the shipped decision
    // (EhAdapter interval = 1.0s). Attempts are the moments the app fires a
    // request: listing GET, grid-page GET, show-page GET, then the signed
    // image GET from web::downloadFile IMMEDIATELY after resolution returned
    // the URL — the back-to-back case the review flagged. The throttle state
    // is shared, so effective issue times must end up >= 1s apart.
    {
        const double interval = 1.0;
        double attempts[] = {0.0, 0.4, 1.2, 2.31}; // listing, grid, show, image
        double lastStart = -1e9;                   // adapter starts with "no request yet"
        std::vector<double> starts;
        for (int i = 0; i < 4; i++) {
            double us = (double)site::eh::throttleSleepMicroseconds(attempts[i] - lastStart, interval);
            starts.push_back(attempts[i] + us / 1e6);
            lastStart = starts.back(); // throttle() re-reads the clock after sleeping
        }
        for (int i = 1; i < 4; i++) {
            CHECK(starts[i] >= starts[i - 1] + interval - 1e-9,
                  "request %d issued %f s after %d, below the %f s interval",
                  i, starts[i] - starts[i - 1], i - 1, interval);
            CHECK(starts[i] >= attempts[i] - 1e-9, "request %d issued before its attempt", i);
        }
        // the image GET must actually WAIT behind the show-page GET (pre-fix
        // it fired at 2.31, only 0.31s after the show page) — and the wait
        // stays far below the ~10 min signed-URL TTL
        CHECK(starts[3] - starts[2] >= interval - 1e-9, "image GET not paced behind show-page GET");
        CHECK(starts[3] - attempts[3] > 0.5, "image GET did not wait out the interval");
        // sparse usage is never slowed down
        double sparse[] = {0.0, 5.0};
        double last2 = -1e9;
        bool sparseOk = true;
        for (int i = 0; i < 2; i++) {
            double us = (double)site::eh::throttleSleepMicroseconds(sparse[i] - last2, interval);
            if (us != 0) sparseOk = false;
            last2 = sparse[i] + us / 1e6;
        }
        CHECK(sparseOk, "pacing delayed a request that was already past the interval");
    }

    // -- cache-first lookup (review finding 2) ------------------------------
    {
        const std::string dir = "sdmc:/switch/ComicNX/comics/ehentai/4390306/";
        // candidate naming + deterministic probe order
        std::vector<std::string> cands = site::eh::cacheCandidates(dir, "12");
        CHECK(cands.size() == site::eh::cacheExtensions().size(), "candidate count != extension count");
        CHECK(cands.size() == 5, "expected 5 probe extensions, got %zu", cands.size());
        CHECK(cands[0] == dir + "12.jpg", "candidate[0] = %s", cands[0].c_str());
        CHECK(cands[1] == dir + "12.jpeg", "candidate[1] = %s", cands[1].c_str());
        CHECK(cands[2] == dir + "12.png", "candidate[2] = %s", cands[2].c_str());
        CHECK(cands[3] == dir + "12.gif", "candidate[3] = %s", cands[3].c_str());
        CHECK(cands[4] == dir + "12.webp", "candidate[4] = %s", cands[4].c_str());
        // dir without a trailing '/' gets one appended (same candidates)
        std::vector<std::string> candsNoSlash =
            site::eh::cacheCandidates(dir.substr(0, dir.size() - 1), "12");
        CHECK(candsNoSlash == cands, "trailing-slash handling changed the candidates");
        // thumbnail slot ("3t") must not collide with page slot ("3")
        std::vector<std::string> thumbCands = site::eh::cacheCandidates(dir, "3t");
        CHECK(thumbCands[0] == dir + "3t.jpg", "thumb candidate[0] = %s", thumbCands[0].c_str());

        // write-path/read-path consistency: EVERY extension extFromUrl can
        // emit (the name downloads are written under) must be probed, or a
        // cached file could become unreachable. Guards against future drift.
        const char* probeUrls[] = {"https://a.example/b.jpg", "https://a.example/b.png",
                                   "https://a.example/b.gif", "https://a.example/b.webp",
                                   "https://a.example/noext"};
        for (size_t i = 0; i < sizeof(probeUrls) / sizeof(probeUrls[0]); i++) {
            std::string ext = site::eh::extFromUrl(probeUrls[i]);
            bool covered = false;
            for (size_t k = 0; k < site::eh::cacheExtensions().size(); k++)
                if (site::eh::cacheExtensions()[k] == ext) covered = true;
            CHECK(covered, "extFromUrl can emit %s but the cache probe misses it", ext.c_str());
        }

        // EH pages cache as .webp: the lookup must find it WITHOUT any URL
        // resolution — this is the offline / repeat-open case
        std::set<std::string> webpOnly = {dir + "12.webp"};
        auto existsWebp = [&webpOnly](const std::string& p) { return webpOnly.count(p) > 0; };
        CHECK(site::eh::findCachedPath(dir, "12", existsWebp) == dir + "12.webp",
              "cached webp page not found cache-first");
        // a cached thumbnail must not satisfy a full-page request, and vice versa
        std::set<std::string> thumbOnly = {dir + "1t.webp"};
        auto existsThumb = [&thumbOnly](const std::string& p) { return thumbOnly.count(p) > 0; };
        CHECK(site::eh::findCachedPath(dir, "1", existsThumb).empty(),
              "thumbnail file leaked into the page lookup");
        CHECK(site::eh::findCachedPath(dir, "1t", existsWebp).empty(),
              "page file leaked into the thumbnail lookup");
        // deterministic order: with several files present, the first probe
        // extension that exists wins (jpg before webp)
        std::set<std::string> multi = {dir + "12.webp", dir + "12.jpg"};
        auto existsMulti = [&multi](const std::string& p) { return multi.count(p) > 0; };
        CHECK(site::eh::findCachedPath(dir, "12", existsMulti) == dir + "12.jpg",
              "probe order is not deterministic");
        // legacy .jpeg alias is honored
        std::set<std::string> jpegOnly = {dir + "12.jpeg"};
        auto existsJpeg = [&jpegOnly](const std::string& p) { return jpegOnly.count(p) > 0; };
        CHECK(site::eh::findCachedPath(dir, "12", existsJpeg) == dir + "12.jpeg",
              "legacy .jpeg cache file not found");
        // nothing cached -> empty string (caller proceeds to resolve + download)
        std::set<std::string> none;
        auto existsNone = [&none](const std::string& p) { return none.count(p) > 0; };
        CHECK(site::eh::findCachedPath(dir, "12", existsNone).empty(),
              "findCachedPath invented a hit on an empty cache");
    }

    printf("%s: %d checks, %d failures\n", g_failures ? "FAILED" : "PASSED", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
// Host unit tests for the pure listing-thumbnail policy module
// (source/thumb_policy.cpp). G3 (t_50b5ae3b), docs/feature_design_v2.md
// section 2: the cache-keying rules and the eligibility/fallback decisions
// that unify the e-hentai list view with the nhentai cover-grid path.
// The module is pure std C++ by design (no libnx/swurl), so these tests
// run on a host toolchain against the exact code that ships on the Switch.
//
// Build & run (host toolchain, from the repo root):
//   g++ -std=c++17 -Wall -I include -I tests/host_stub tests/thumb_policy_test.cpp source/thumb_policy.cpp source/site_eh.cpp source/search_path.cpp -o build/thumb_policy_test
//   ./build/thumb_policy_test tests/fixtures
//
// Exit code 0 = all checks passed.
#include "thumb_policy.hpp"
#include "site_eh.hpp"
#include "search_path.hpp"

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

static model::comic makeEh(const std::string& id, const std::string& token, const std::string& thumb) {
    model::comic c;
    c.site = (int)site::SITE_EHENTAI;
    c.id = id;
    c.token = token;
    c.thumb = thumb;
    return c;
}

static model::comic makeNh(const std::string& id, const std::string& thumbnailPath,
                           const std::string& mediaId, const std::vector<int>& mediaFType) {
    model::comic c;
    c.site = (int)site::SITE_NHENTAI;
    c.id = id;
    c.thumbnailPath = thumbnailPath;
    c.mediaId = mediaId;
    c.mediaFType = mediaFType;
    return c;
}

int main(int argc, char** argv) {
    std::string dir = (argc > 1) ? argv[1] : "tests/fixtures";
    const int NH = (int)site::SITE_NHENTAI;
    const int EH = (int)site::SITE_EHENTAI;

    // ---- slot-base rule (cache keying) ----------------------------------
    CHECK(thumbpolicy::cacheSlotBase(1, true) == "1t", "page-1 thumb base: got %s",
          thumbpolicy::cacheSlotBase(1, true).c_str());
    CHECK(thumbpolicy::cacheSlotBase(1, false) == "1", "page-1 base: got %s",
          thumbpolicy::cacheSlotBase(1, false).c_str());
    CHECK(thumbpolicy::cacheSlotBase(3, true) == "3t", "page-3 thumb base: got %s",
          thumbpolicy::cacheSlotBase(3, true).c_str());
    CHECK(thumbpolicy::cacheSlotBase(12, false) == "12", "page-12 base: got %s",
          thumbpolicy::cacheSlotBase(12, false).c_str());
    CHECK(thumbpolicy::cacheSlotBase(0, true) == "1t", "page-0 clamp: got %s",
          thumbpolicy::cacheSlotBase(0, true).c_str());
    CHECK(thumbpolicy::cacheSlotBase(-2, false) == "1", "negative clamp: got %s",
          thumbpolicy::cacheSlotBase(-2, false).c_str());
    CHECK(std::string(thumbpolicy::LISTING_THUMB_BASE) == thumbpolicy::cacheSlotBase(1, true),
          "LISTING_THUMB_BASE must equal cacheSlotBase(1, true)");
    // listing thumbs and reader pages never collide in one gallery dir
    CHECK(thumbpolicy::cacheSlotBase(1, true) != thumbpolicy::cacheSlotBase(1, false),
          "thumb and page bases must differ");

    // ---- cache-dir keying ------------------------------------------------
    CHECK(std::string(thumbpolicy::siteCacheDirName(EH)) == "ehentai",
          "siteCacheDirName(EHENTAI): got %s", thumbpolicy::siteCacheDirName(EH));
    CHECK(std::string(thumbpolicy::siteCacheDirName(NH)) == "nhentai",
          "siteCacheDirName(NHENTAI): got %s", thumbpolicy::siteCacheDirName(NH));
    // every non-e-hentai value shares the nhentai dir (historical siteDir mapping)
    CHECK(std::string(thumbpolicy::siteCacheDirName(9)) == "nhentai",
          "siteCacheDirName(unknown): got %s", thumbpolicy::siteCacheDirName(9));
    model::comic ehRow = makeEh("4398039", "9d0af4691c", "https://ehgt.org/w/02/861/73519-8asoz2h7.webp");
    CHECK(thumbpolicy::comicCacheDir(ehRow) == "sdmc:/switch/ComicNX/comics/ehentai/4398039/",
          "eh cache dir: got %s", thumbpolicy::comicCacheDir(ehRow).c_str());
    model::comic nhRow = makeNh("2388209", "galleries/2388209/thumb.webp", "2388209",
                                std::vector<int>());
    CHECK(thumbpolicy::comicCacheDir(nhRow) == "sdmc:/switch/ComicNX/comics/nhentai/2388209/",
          "nh cache dir: got %s", thumbpolicy::comicCacheDir(nhRow).c_str());
    // an e-hentai comic and an nhentai comic never share a cache dir
    CHECK(thumbpolicy::comicCacheDir(ehRow) != thumbpolicy::comicCacheDir(nhRow),
          "per-site dirs must keep the two sites apart");

    // ---- listingThumbCachePath + extension selection ---------------------
    CHECK(thumbpolicy::listingThumbCachePath(ehRow, ehRow.thumb) ==
              "sdmc:/switch/ComicNX/comics/ehentai/4398039/1t.webp",
          "eh listing thumb path: got %s",
          thumbpolicy::listingThumbCachePath(ehRow, ehRow.thumb).c_str());
    CHECK(thumbpolicy::listingThumbCachePath(nhRow, "https://t.nhentai.net/galleries/2388209/thumb.webp") ==
              "sdmc:/switch/ComicNX/comics/nhentai/2388209/1t.webp",
          "nh listing thumb path: got %s",
          thumbpolicy::listingThumbCachePath(nhRow, "https://t.nhentai.net/galleries/2388209/thumb.webp").c_str());

    // extension matrix: what extFromUrl decides at download time, incl. the
    // double-extension nh v2 shapes, the .jpeg legacy alias, query strings,
    // casing and the .webp fallback for URLs without a known extension
    struct UrlCase { const char* url; const char* ext; };
    const UrlCase urlCases[] = {
        {"https://ehgt.org/w/02/861/73519-8asoz2h7.webp", ".webp"},
        {"https://t.nhentai.net/galleries/9/thumb.jpg.webp", ".webp"},  // double extension
        {"https://t.nhentai.net/galleries/9/1t.jpg", ".jpg"},
        {"https://example.com/a/b.png", ".png"},
        {"https://example.com/a/b.gif", ".gif"},
        {"https://example.com/a/b.jpeg", ".jpg"},   // legacy alias normalizes
        {"https://example.com/a/b.WEBP", ".webp"},  // case-insensitive
        {"https://example.com/a/b.webp?token=***", ".webp"}, // query stripped
        {"https://ehgt.org/w/02/861/73519-8asoz2h7", ".webp"}, // no extension
        {"https://example.com/a/b.tiff", ".webp"},  // unknown extension falls back
    };
    const std::vector<std::string>& probeExts = site::eh::cacheExtensions();
    for (size_t i = 0; i < sizeof(urlCases) / sizeof(urlCases[0]); i++) {
        std::string ext = site::eh::extFromUrl(urlCases[i].url);
        CHECK(ext == urlCases[i].ext, "extFromUrl(%s): got %s, want %s",
              urlCases[i].url, ext.c_str(), urlCases[i].ext);
        bool probed = false;
        for (size_t j = 0; j < probeExts.size(); j++)
            if (probeExts[j] == ext) probed = true;
        CHECK(probed, "extFromUrl(%s) = %s must be a cacheExtensions() probe target",
              urlCases[i].url, ext.c_str());
    }

    // ---- probe/downloader agreement (the keying contract) ----------------
    // Whatever path listingThumbCachePath designates must be exactly the
    // path site::eh::findCachedPath probes for, so a file the downloader
    // wrote is always found by the cache probe (and vice versa).
    for (size_t i = 0; i < sizeof(urlCases) / sizeof(urlCases[0]); i++) {
        model::comic c = makeEh("4398039", "9d0af4691c", urlCases[i].url);
        std::string written = thumbpolicy::listingThumbCachePath(c, urlCases[i].url);
        std::set<std::string> files;
        files.insert(written);
        std::string probedPath = site::eh::findCachedPath(
            thumbpolicy::comicCacheDir(c), thumbpolicy::LISTING_THUMB_BASE,
            [&](const std::string& p) { return files.count(p) > 0; });
        CHECK(probedPath == written, "probe must find the downloader's file for %s: got %s",
              urlCases[i].url, probedPath.c_str());
        // and with nothing on disk the probe is empty (miss -> async fetch)
        std::set<std::string> empty;
        std::string miss = site::eh::findCachedPath(
            thumbpolicy::comicCacheDir(c), thumbpolicy::LISTING_THUMB_BASE,
            [&](const std::string& p) { return empty.count(p) > 0; });
        CHECK(miss.empty(), "empty cache must probe as a miss for %s", urlCases[i].url);
    }

    // ---- eligibility: e-hentai -------------------------------------------
    // thumb non-empty: eligible with zero requests (id/token irrelevant)
    CHECK(thumbpolicy::resolveListThumbEligibility(makeEh("", "", "https://ehgt.org/x/a.webp")),
          "eh thumb-only row must be eligible");
    CHECK(thumbpolicy::resolveListThumbEligibility(makeEh("4398039", "9d0af4691c", "https://ehgt.org/x/a.webp")),
          "eh full row must be eligible");
    // thumb empty: the page-1 chain needs a positive integer gid AND a token
    CHECK(thumbpolicy::resolveListThumbEligibility(makeEh("4398039", "9d0af4691c", "")),
          "eh chain row (gid+token) must be eligible");
    CHECK(thumbpolicy::resolveListThumbEligibility(makeEh("004398039", "tok", "")),
          "eh zero-padded gid is still a positive integer");
    CHECK(!thumbpolicy::resolveListThumbEligibility(makeEh("4398039", "", "")),
          "eh row without thumb or token must be ineligible");
    CHECK(!thumbpolicy::resolveListThumbEligibility(makeEh("abc", "9d0af4691c", "")),
          "eh row with non-numeric id must be ineligible");
    CHECK(!thumbpolicy::resolveListThumbEligibility(makeEh("", "9d0af4691c", "")),
          "eh row with empty id must be ineligible");
    CHECK(!thumbpolicy::resolveListThumbEligibility(makeEh("0", "9d0af4691c", "")),
          "eh gid 0 is not positive (parseGid parity)");
    CHECK(!thumbpolicy::resolveListThumbEligibility(makeEh("43a98039", "9d0af4691c", "")),
          "eh id with one non-digit must be ineligible");

    // ---- eligibility: nhentai --------------------------------------------
    CHECK(thumbpolicy::resolveListThumbEligibility(
              makeNh("2388209", "galleries/2388209/thumb.webp", "", std::vector<int>())),
          "nh v2 thumbnailPath row must be eligible");
    CHECK(thumbpolicy::resolveListThumbEligibility(
              makeNh("9", "", "9", std::vector<int>{(int)model::FType::JPG, (int)model::FType::WEBP, (int)model::FType::JPG})),
          "nh legacy row (mediaId + mediaFType[2]) must be eligible");
    // the UNSUPPORTED value check: the adapter would build a dead
    // ".unsupported" URL, so the gate must not enqueue it
    CHECK(!thumbpolicy::resolveListThumbEligibility(
              makeNh("9", "", "9", std::vector<int>{(int)model::FType::JPG, (int)model::FType::WEBP, (int)model::FType::UNSUPPORTED})),
          "nh legacy row with UNSUPPORTED mediaFType[2] must be ineligible");
    CHECK(!thumbpolicy::resolveListThumbEligibility(
              makeNh("9", "", "9", std::vector<int>{(int)model::FType::JPG, (int)model::FType::WEBP})),
          "nh legacy row with mediaFType size 2 must be ineligible");
    CHECK(!thumbpolicy::resolveListThumbEligibility(
              makeNh("9", "", "9", std::vector<int>())),
          "nh legacy row with empty mediaFType must be ineligible");
    CHECK(!thumbpolicy::resolveListThumbEligibility(makeNh("9", "", "", std::vector<int>())),
          "nh row with no thumb data must be ineligible");
    // the v2 path wins even when the legacy fields are absent/unusable
    CHECK(thumbpolicy::resolveListThumbEligibility(
              makeNh("9", "galleries/9/thumb.webp", "", std::vector<int>{(int)model::FType::UNSUPPORTED})),
          "nh thumbnailPath outranks an unusable legacy field");
    // the model default (site unset = 0) follows the nhentai rules
    model::comic defaultSite;
    defaultSite.thumbnailPath = "galleries/1/thumb.jpg";
    CHECK(thumbpolicy::resolveListThumbEligibility(defaultSite),
          "default-site comic with thumbnailPath must be eligible");
    CHECK(!thumbpolicy::resolveListThumbEligibility(model::comic()),
          "empty default-site comic must be ineligible");

    // ---- decisions (fallback) --------------------------------------------
    model::comic ehGood = makeEh("4398039", "9d0af4691c", "https://ehgt.org/x/a.webp");
    model::comic ehBad = makeEh("4398039", "", "");
    CHECK(thumbpolicy::listThumbDecision(ehGood, false) == thumbpolicy::ListThumbDecision::FETCH,
          "eligible + cache miss must FETCH");
    CHECK(thumbpolicy::listThumbDecision(ehGood, true) == thumbpolicy::ListThumbDecision::SHOW_CACHED,
          "eligible + cache hit must SHOW_CACHED");
    CHECK(thumbpolicy::listThumbDecision(ehBad, false) == thumbpolicy::ListThumbDecision::TEXT_ONLY,
          "ineligible must be TEXT_ONLY (the graceful fallback)");
    CHECK(thumbpolicy::listThumbDecision(ehBad, true) == thumbpolicy::ListThumbDecision::TEXT_ONLY,
          "ineligible beats a stale cache file (render gate would not draw it)");
    model::comic nhGood = makeNh("9", "galleries/9/thumb.webp", "9", std::vector<int>());
    model::comic nhBad = makeNh("9", "", "9", std::vector<int>());
    CHECK(thumbpolicy::listThumbDecision(nhGood, false) == thumbpolicy::ListThumbDecision::FETCH,
          "nh eligible + miss must FETCH");
    CHECK(thumbpolicy::listThumbDecision(nhBad, false) == thumbpolicy::ListThumbDecision::TEXT_ONLY,
          "nh ineligible must be TEXT_ONLY");

    // ---- image signatures and async application order ---------------------
    const std::string webp = std::string("RIFF", 4) + "0000" + "WEBP" + "VP8 ";
    const std::string png("\x89PNG\r\n\x1a\n", 8);
    const std::string jpg("\xff\xd8\xff", 3);
    const std::string gif("GIF89a", 6);
    CHECK(thumbpolicy::hasImageMagic(webp), "WEBP payload has image magic");
    CHECK(thumbpolicy::hasImageMagic(png), "PNG payload has image magic");
    CHECK(thumbpolicy::hasImageMagic(jpg), "JPEG payload has image magic");
    CHECK(thumbpolicy::hasImageMagic(gif), "GIF payload has image magic");
    CHECK(!thumbpolicy::hasImageMagic(""), "empty payload is not an image");
    CHECK(!thumbpolicy::hasImageMagic("<html>404</html>"), "HTML error body is not an image");
    CHECK(!thumbpolicy::imageResponseAccepted(false, 0, ""),
          "transport failure cannot create an image cache file");
    CHECK(!thumbpolicy::imageResponseAccepted(true, 404, "<html>404</html>"),
          "HTTP error body cannot create an image cache file");
    CHECK(!thumbpolicy::imageResponseAccepted(true, 200, "<html>challenge</html>"),
          "HTTP 200 HTML challenge cannot create an image cache file");
    CHECK(thumbpolicy::imageResponseAccepted(true, 200, webp),
          "HTTP 200 image payload is cacheable");

    // Reproduce the shipping order: listing policy enqueues a v2 thumbnail;
    // a failed CDN response must leave the cache as a miss and reject its UI
    // result, while a valid detail-cover response applies on the first open
    // and becomes a synchronous cache hit on a later open.
    model::page parsedNh = searchpath::parseGalleryListBody(readFile(dir + "/nh_search_yuri.json"));
    CHECK(!parsedNh.comics.empty(), "application-order fixture has a listing row");
    if (!parsedNh.comics.empty()) {
        const model::comic& row = parsedNh.comics[0];
        CHECK(thumbpolicy::listThumbDecision(row, false) == thumbpolicy::ListThumbDecision::FETCH,
              "eligible cold nh row enqueues async thumbnail");
        CHECK(searchpath::nhentaiThumbUrl(row.thumbnailPath) ==
                  "https://t.nhentai.net/galleries/4390616/thumb.webp",
              "async thumbnail uses the API path exactly once");

        std::string thumbCachePayload;
        bool failedDownloadAccepted = thumbpolicy::imageResponseAccepted(false, 0, "");
        if (failedDownloadAccepted) thumbCachePayload = "";
        CHECK(!thumbpolicy::shouldApplyImageResult(true, true, failedDownloadAccepted,
                                                   thumbpolicy::hasImageMagic(thumbCachePayload)),
              "failed thumbnail result is not applied");
        CHECK(thumbpolicy::listThumbDecision(row, thumbpolicy::hasImageMagic(thumbCachePayload)) ==
                  thumbpolicy::ListThumbDecision::FETCH,
              "failed download leaves row eligible for a retry, not a poisoned cache hit");
        bool thumbDownloadAccepted = thumbpolicy::imageResponseAccepted(true, 200, webp);
        if (thumbDownloadAccepted) thumbCachePayload = webp;
        CHECK(thumbpolicy::shouldApplyImageResult(true, true, thumbDownloadAccepted,
                                                  thumbpolicy::hasImageMagic(thumbCachePayload)),
              "valid async thumbnail result applies to its pending row");
        CHECK(thumbpolicy::listThumbDecision(row, thumbpolicy::hasImageMagic(thumbCachePayload)) ==
                  thumbpolicy::ListThumbDecision::SHOW_CACHED,
              "valid thumbnail cache is a hit after application");
        CHECK(!thumbpolicy::shouldApplyImageResult(true, false, thumbDownloadAccepted,
                                                   thumbpolicy::hasImageMagic(thumbCachePayload)),
              "out-of-sequence thumbnail result is ignored");

        model::comic detail;
        CHECK(searchpath::parseGalleryDetailBody(readFile(dir + "/nh_detail.json"), detail),
              "first-open detail response supplies cover path");
        CHECK(searchpath::nhentaiThumbUrl(detail.coverPath) ==
                  "https://t.nhentai.net/galleries/4390616/cover.webp.webp",
              "first-open cover request uses the API path exactly once");
        bool coverPending = true; // detail result has queued its first cover job
        bool coverDownloadAccepted = thumbpolicy::imageResponseAccepted(true, 200, webp);
        std::string coverCachePayload;
        if (coverDownloadAccepted) coverCachePayload = webp;
        CHECK(thumbpolicy::shouldApplyImageResult(coverPending, true, coverDownloadAccepted,
                                                  thumbpolicy::hasImageMagic(coverCachePayload)),
              "valid first-open cover result applies while its job is pending");
        coverPending = false;
        CHECK(!thumbpolicy::shouldApplyImageResult(coverPending, true, coverDownloadAccepted,
                                                   thumbpolicy::hasImageMagic(coverCachePayload)),
              "duplicate cover result after completion is ignored");
        CHECK(thumbpolicy::hasImageMagic(coverCachePayload),
              "valid cover response is a cache hit on re-entry");
    }

    // ---- fixture parity: real parsed rows ---------------------------------
    // e-hentai: every row the shipping parser emits carries a thumb URL, so
    // the whole listing page becomes eligible for the async fill path.
    std::vector<model::comic> ehComics;
    int rows = site::eh::parseSearchPage(readFile(dir + "/lofi_search.html"), ehComics);
    CHECK(rows == 25, "fixture parse: expected 25 rows, got %d", rows);
    // the parser leaves site at the model default; EhAdapter::search stamps
    // SITE_EHENTAI on every parsed row on the device - mirror that here
    for (size_t i = 0; i < ehComics.size(); i++)
        ehComics[i].site = EH;
    CHECK((int)ehComics.size() == rows, "fixture parse: vector size %zu != %d", ehComics.size(), rows);
    if ((int)ehComics.size() == rows && rows > 0) {
        int eligible = 0;
        for (size_t i = 0; i < ehComics.size(); i++) {
            if (thumbpolicy::resolveListThumbEligibility(ehComics[i])) eligible++;
            CHECK(!ehComics[i].thumb.empty(), "fixture row %zu must carry a thumb URL", i);
        }
        CHECK(eligible == rows, "all %d parsed rows must be eligible, got %d", rows, eligible);
        // decisions on real rows: nothing cached yet -> FETCH for all
        int fetches = 0;
        for (size_t i = 0; i < ehComics.size(); i++)
            if (thumbpolicy::listThumbDecision(ehComics[i], false) == thumbpolicy::ListThumbDecision::FETCH) fetches++;
        CHECK(fetches == rows, "all parsed rows must FETCH on a cold cache, got %d", fetches);
        // degrade a row: keep the chain (gid+token) eligible, then break it
        model::comic chainOnly = ehComics[0];
        chainOnly.thumb.clear();
        CHECK(thumbpolicy::resolveListThumbEligibility(chainOnly),
              "row with thumb cleared must stay eligible via the page-1 chain");
        chainOnly.token.clear();
        CHECK(!thumbpolicy::resolveListThumbEligibility(chainOnly),
              "row with thumb AND token cleared must be ineligible");
        CHECK(thumbpolicy::listThumbDecision(chainOnly, false) == thumbpolicy::ListThumbDecision::TEXT_ONLY,
              "broken row must fall back to TEXT_ONLY");
    }
    // nhentai: the shipping v2 mapper fills thumbnailPath on list items, so
    // parsed rows are eligible through the v2 path.
    model::page nhPage = searchpath::parseGalleryListBody(readFile(dir + "/nh_search_yuri.json"));
    CHECK(nhPage.comics.size() > 0, "nh fixture must parse to comics");
    if (!nhPage.comics.empty()) {
        int eligible = 0;
        for (size_t i = 0; i < nhPage.comics.size(); i++) {
            if (thumbpolicy::resolveListThumbEligibility(nhPage.comics[i])) eligible++;
            CHECK(!nhPage.comics[i].thumbnailPath.empty(),
                  "nh fixture row %zu must carry a thumbnailPath", i);
        }
        CHECK(eligible == (int)nhPage.comics.size(),
              "all %zu nh fixture rows must be eligible, got %d", nhPage.comics.size(), eligible);
    }

    printf("thumb_policy_test: %d checks, %d failures\n", g_checks, g_failures);
    return (g_failures == 0) ? 0 : 1;
}
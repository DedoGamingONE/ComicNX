// Host-side unit tests for the shared SD persistence layer
// (source/persist.cpp, card t_0e256f48, v2.0.0 design spec section 1).
//
// The layer is pure C++17 + vendored rapidjson by design (the search_path /
// site_eh pattern): these tests run the EXACT code that ships on the Switch
// against byte fixtures of the envelope format (tests/fixtures/persist_*)
// and against hand-built violation cases. No libnx/swurl/Plutonium needed.
//
// What this proves (the G1 storage contract):
//  * the store registry (file names, paths, caps) matches the spec table;
//  * envelope parse/serialize is deterministic and round-trips byte-exact;
//  * every schema violation (missing/non-integer/> 1 schema, missing or
//    non-array items, non-object element, bad JSON) is rejected so the
//    corruption policy can load EMPTY + dirty + .bad backup instead of
//    silently truncating;
//  * unknown root keys are tolerated (forward compatibility);
//  * the corruption-policy decision table (classifyLoad);
//  * the ordering rule (stable ts-desc normalize), the dedupe+insert rule
//    (index 0, drop matches, tail-drop overflow) and the item ts reader.
//
// Build & run (host toolchain, from the repo root):
//   g++ -std=c++17 -Wall -Wextra -Iinclude
//       tests/persist_test.cpp source/persist.cpp -o build/persist_test
//   ./build/persist_test tests/fixtures
//
// Exit code 0 = all checks passed.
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

static bool strEq(const std::string& a, const std::string& b) { return a == b; }

static bool itemsEq(const std::vector<std::string>& got,
                    const std::vector<std::string>& want) {
    if (got.size() != want.size()) return false;
    for (size_t i = 0; i < got.size(); i++)
        if (got[i] != want[i]) return false;
    return true;
}

// A rejected envelope must ALSO leave `out` untouched (the caller applies
// the corruption policy to its own empty document, not to half-parsed
// items), so every violation case is checked for both outcomes.
static void checkRejects(const std::string& json, const char* msg) {
    ++g_checks;
    persist::document doc;
    doc.items.push_back("sentinel");
    bool rejected = !persist::parseEnvelope(json, doc);
    bool untouched = (doc.items.size() == 1 && doc.items[0] == "sentinel");
    if (rejected && untouched) {
        std::printf("ok   %s\n", msg);
    } else {
        std::printf("FAIL %s:%d: %s (rejected=%d untouched=%d)\n",
                    __FILE__, __LINE__, msg, (int)rejected, (int)untouched);
        ++g_failures;
    }
}

// read a whole file; false when missing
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

// The canonical items used by the byte fixtures (the exact history record
// shape of spec section 1.3, in the serializer's deterministic field order).
static const char* kItemEh =
    "{\"site\":\"e-hentai\",\"id\":\"4398039\",\"token\":\"1a2b3c\","
    "\"title\":\"Gallery Title\",\"ts\":1797012345}";
static const char* kItemNh =
    "{\"site\":\"nhentai\",\"id\":\"123456\",\"media_id\":\"2388209\","
    "\"title\":\"Another Gallery\",\"ts\":1797012000}";

// dedupe-key stand-in for the insert-rule tests (the real history key lives
// in the history module; the layer only sees the key function). Items
// without a usable site+id yield the EMPTY key, which the layer never
// dedupes against (same contract as history::dedupeKeyOfItem).
static std::string siteIdKey(const std::string& itemJson) {
    // naive "site" + "id" extraction good enough for opaque test items
    std::string site, id;
    size_t p = itemJson.find("\"site\":\"");
    if (p != std::string::npos) {
        p += 8;
        size_t q = itemJson.find('"', p);
        site = itemJson.substr(p, q - p);
    }
    p = itemJson.find("\"id\":\"");
    if (p != std::string::npos) {
        p += 6;
        size_t q = itemJson.find('"', p);
        id = itemJson.substr(p, q - p);
    }
    if (site.empty() || id.empty()) return std::string();
    return site + "\x1f" + id;
}

int main(int argc, char** argv) {
    std::string fixdir = (argc > 1) ? std::string(argv[1]) : std::string("tests/fixtures");

    // -------------------------------------------------------------------
    // store registry (spec section 1.2)
    // -------------------------------------------------------------------
    CHECK(strEq(persist::storeRootDir(), "sdmc:/switch/ComicNX"), "storage root");
    CHECK(strEq(persist::storeFileName(persist::STORE_HISTORY), "history.json"), "history file name");
    CHECK(strEq(persist::storeFileName(persist::STORE_SEARCHES), "searches.json"), "searches file name");
    CHECK(strEq(persist::storeFileName(persist::STORE_SETTINGS), "settings.json"), "settings file name");
    CHECK(strEq(persist::storeFileName(persist::STORE_DOWNLOADS), "downloads.json"), "downloads file name");
    CHECK(strEq(persist::storePath(persist::STORE_HISTORY), "sdmc:/switch/ComicNX/history.json"), "history path");
    CHECK(persist::storePath((persist::StoreId)99).empty(), "out-of-range store path is empty");
    CHECK(persist::storeCap(persist::STORE_HISTORY) == 1000, "history cap 1000");
    CHECK(persist::storeCap(persist::STORE_SEARCHES) == 100, "searches cap 100");
    CHECK(persist::storeCap(persist::STORE_SETTINGS) == 0, "settings uncapped");
    CHECK(persist::storeCap(persist::STORE_DOWNLOADS) == 0, "downloads uncapped");
    CHECK(persist::kSchemaVersion == 1, "schema version is 1");

    // -------------------------------------------------------------------
    // envelope: serialize is deterministic and compact
    // -------------------------------------------------------------------
    std::vector<std::string> items;
    items.push_back(kItemEh);
    items.push_back(kItemNh);
    std::string ser = persist::serializeEnvelope(items);
    std::string wantSer = std::string("{\"schema\":1,\"items\":[") + kItemEh + "," + kItemNh + "]}";
    CHECK(strEq(ser, wantSer), "serialize: deterministic compact envelope");
    CHECK(ser.find('\n') == std::string::npos, "serialize: single line (256 KB cap discipline)");

    // round-trip: serialize -> parse -> same items
    {
        persist::document doc;
        CHECK(persist::parseEnvelope(ser, doc) && !doc.dirty && !doc.corrupt, "round-trip parse OK");
        CHECK(itemsEq(doc.items, items), "round-trip keeps items byte-exact");
    }

    // -------------------------------------------------------------------
    // envelope: recorded byte fixtures
    // -------------------------------------------------------------------
    {
        std::string bytes;
        CHECK(readFile(fixdir + "/persist_envelope_v1.json", bytes), "fixture persist_envelope_v1.json exists");
        persist::document doc;
        CHECK(persist::parseEnvelope(bytes, doc), "fixture v1 parses");
        std::vector<std::string> want;
        want.push_back(kItemEh);
        want.push_back(kItemNh);
        CHECK(itemsEq(doc.items, want), "fixture v1 items (byte-exact device format)");
        // the committed fixture IS the serializer output: format pin
        CHECK(strEq(bytes, persist::serializeEnvelope(doc.items)), "fixture v1 bytes == serializeEnvelope output");
    }
    {
        std::string bytes;
        CHECK(readFile(fixdir + "/persist_envelope_v1_pretty.json", bytes), "fixture pretty variant exists");
        persist::document doc;
        CHECK(persist::parseEnvelope(bytes, doc), "pretty-printed envelope parses (whitespace tolerant)");
        std::vector<std::string> want;
        want.push_back(kItemEh);
        want.push_back(kItemNh);
        CHECK(itemsEq(doc.items, want), "pretty variant yields the same items");
    }
    {
        std::string bytes;
        CHECK(readFile(fixdir + "/persist_envelope_schema2.json", bytes), "fixture schema2 exists");
        persist::document doc;
        doc.items.push_back("sentinel");
        CHECK(!persist::parseEnvelope(bytes, doc), "schema 2 rejected");
        CHECK(doc.items.size() == 1 && doc.items[0] == "sentinel", "failed parse leaves out untouched");
    }
    {
        // empty items array is valid (a fresh store that never committed)
        persist::document doc;
        CHECK(persist::parseEnvelope("{\"schema\":1,\"items\":[]}", doc), "empty items array parses");
        CHECK(doc.items.empty(), "empty items array yields no items");
    }

    // -------------------------------------------------------------------
    // envelope: schema violations (all -> false + out untouched; the caller
    // applies the EMPTY + dirty + .bad-backup corruption policy)
    // -------------------------------------------------------------------
    checkRejects("", "empty string rejected");
    checkRejects("not json", "bad JSON rejected");
    checkRejects("[]", "non-object root rejected");
    checkRejects("{\"items\":[]}", "missing schema rejected");
    checkRejects("{\"schema\":0,\"items\":[]}", "schema 0 rejected");
    checkRejects("{\"schema\":2,\"items\":[]}", "schema 2 rejected");
    checkRejects("{\"schema\":\"1\",\"items\":[]}", "string schema rejected");
    checkRejects("{\"schema\":1.0,\"items\":[]}", "double schema rejected");
    checkRejects("{\"schema\":true,\"items\":[]}", "bool schema rejected");
    checkRejects("{\"schema\":1}", "missing items rejected");
    checkRejects("{\"schema\":1,\"items\":{}}", "non-array items rejected");
    checkRejects("{\"schema\":1,\"items\":[1]}", "non-object element rejected");
    checkRejects("{\"schema\":1,\"items\":[null]}", "null element rejected");
    checkRejects("{\"schema\":1,\"items\":[\"x\"]}", "string element rejected");
    // truncated document (a partial write) is rejected, never half-loaded
    checkRejects("{\"schema\":1,\"items\":[{\"site\":", "truncated document rejected");

    // -------------------------------------------------------------------
    // envelope: forward compatibility
    // -------------------------------------------------------------------
    {
        // unknown root keys are tolerated (ignored on parse; the next
        // serialize normalizes them away - documented in persist.hpp)
        persist::document doc;
        CHECK(persist::parseEnvelope("{\"schema\":1,\"items\":[],\"future\":42}", doc), "unknown root key tolerated");
        CHECK(doc.items.empty(), "unknown root key does not affect items");
        CHECK(strEq(persist::serializeEnvelope(doc.items), "{\"schema\":1,\"items\":[]}"), "serialize drops unknown root keys");
    }

    // -------------------------------------------------------------------
    // serialize defensiveness: a malformed item string must never corrupt
    // the envelope (the layer never emits a file it could not read back)
    // -------------------------------------------------------------------
    {
        std::vector<std::string> bad;
        bad.push_back("{\"site\":\"x\"}");
        bad.push_back("not-an-item");
        std::string s = persist::serializeEnvelope(bad);
        persist::document doc;
        CHECK(persist::parseEnvelope(s, doc), "envelope with a malformed item still parses");
        CHECK(doc.items.size() == 2 && doc.items[1] == "{}", "malformed item degrades to an empty object");
    }

    // -------------------------------------------------------------------
    // corruption policy decision table (spec section 1.2)
    // -------------------------------------------------------------------
    using persist::loadState;
    CHECK(persist::classifyLoad(true, true) == loadState::OK, "read+parse OK -> OK");
    CHECK(persist::classifyLoad(true, false) == loadState::CORRUPT, "read+parse fail -> CORRUPT");
    CHECK(persist::classifyLoad(false, true) == loadState::MISSING, "no file -> MISSING");
    CHECK(persist::classifyLoad(false, false) == loadState::MISSING, "no file -> MISSING (parse irrelevant)");

    // -------------------------------------------------------------------
    // item ts reader
    // -------------------------------------------------------------------
    CHECK(persist::itemTs("{\"ts\":1797012345}") == 1797012345, "ts int");
    CHECK(persist::itemTs("{\"ts\":-5}") == -5, "ts negative int");
    CHECK(persist::itemTs("{\"ts\":0}") == 0, "ts zero");
    CHECK(persist::itemTs("{\"site\":\"x\"}") == 0, "ts missing -> 0");
    CHECK(persist::itemTs("{\"ts\":\"123\"}") == 0, "ts string -> 0");
    CHECK(persist::itemTs("{\"ts\":1.5}") == 0, "ts double -> 0");
    CHECK(persist::itemTs("{\"ts\":null}") == 0, "ts null -> 0");
    CHECK(persist::itemTs("garbage") == 0, "ts unparseable -> 0");
    CHECK(persist::itemTs("{\"ts\":18446744073709551615}") == 0x7FFFFFFFFFFFFFFFll, "ts huge uint clamps (no sign flip)");

    // -------------------------------------------------------------------
    // ordering rule: stable ts-desc normalize
    // -------------------------------------------------------------------
    {
        std::vector<std::string> v;
        v.push_back("{\"id\":\"a\",\"ts\":100}");
        v.push_back("{\"id\":\"b\",\"ts\":300}");
        v.push_back("{\"id\":\"c\",\"ts\":200}");
        v.push_back("{\"id\":\"d\",\"ts\":300}"); // tie with b: stored order kept
        persist::normalizeNewestFirst(v);
        std::vector<std::string> want;
        want.push_back("{\"id\":\"b\",\"ts\":300}");
        want.push_back("{\"id\":\"d\",\"ts\":300}");
        want.push_back("{\"id\":\"c\",\"ts\":200}");
        want.push_back("{\"id\":\"a\",\"ts\":100}");
        CHECK(itemsEq(v, want), "normalize: stable ts-desc order");
        // idempotent
        persist::normalizeNewestFirst(v);
        CHECK(itemsEq(v, want), "normalize is idempotent");
        // missing ts sorts last (ts 0), stable among themselves
        std::vector<std::string> w;
        w.push_back("{\"id\":\"x\"}");
        w.push_back("{\"id\":\"y\",\"ts\":5}");
        persist::normalizeNewestFirst(w);
        CHECK(w[0] == "{\"id\":\"y\",\"ts\":5}" && w[1] == "{\"id\":\"x\"}", "normalize: ts-missing sorts last");
    }

    // -------------------------------------------------------------------
    // insert rule: index 0, dedupe removal, tail-drop overflow
    // -------------------------------------------------------------------
    {
        std::vector<std::string> v;
        std::string a = "{\"site\":\"e-hentai\",\"id\":\"1\",\"ts\":1}";
        std::string b = "{\"site\":\"e-hentai\",\"id\":\"2\",\"ts\":2}";
        std::string a2 = "{\"site\":\"e-hentai\",\"id\":\"1\",\"ts\":3}"; // same (site,id) as a
        persist::insertNewest(v, a, 0, siteIdKey);
        persist::insertNewest(v, b, 0, siteIdKey);
        CHECK(v.size() == 2 && v[0] == b && v[1] == a, "insert: newest at index 0");
        // re-insert a2: the old 'a' is removed (re-open moves, never duplicates)
        persist::insertNewest(v, a2, 0, siteIdKey);
        CHECK(v.size() == 2, "insert: dedupe removes the old match");
        CHECK(v[0] == a2 && v[1] == b, "insert: re-opened item moves to index 0");
        // cap: overflow drops from the tail (oldest)
        std::vector<std::string> capped;
        for (int i = 0; i < 5; i++)
            persist::insertNewest(capped, "{\"site\":\"s\",\"id\":\"" + std::to_string(i) + "\",\"ts\":" + std::to_string(i) + "}", 3, siteIdKey);
        CHECK(capped.size() == 3, "insert: cap enforced");
        CHECK(capped[0].find("\"id\":\"4\"") != std::string::npos, "insert: newest kept under cap");
        CHECK(capped[2].find("\"id\":\"2\"") != std::string::npos, "insert: tail (oldest) dropped under cap");
        // empty dedupe key never matches (items without a usable key)
        std::vector<std::string> nk;
        std::string noKey1 = "{\"title\":\"no site or id\"}";
        std::string noKey2 = "{\"title\":\"also no key\"}";
        persist::insertNewest(nk, noKey1, 0, siteIdKey);
        persist::insertNewest(nk, noKey2, 0, siteIdKey);
        CHECK(nk.size() == 2, "insert: empty keys are never deduped against");
    }

    if (g_failures == 0) {
        std::printf("persist tests: ALL PASS (%d checks)\n", g_checks);
        return 0;
    }
    std::printf("persist tests: %d FAILURE(S) of %d checks\n", g_failures, g_checks);
    return 1;
}
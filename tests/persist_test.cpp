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
// Rework additions (card t_6dfad69f), the failure-path commit contract:
//  * the injectable commit flow (persist_io.hpp commitStoreWithOps) run
//    against an in-memory filesystem with fault injection, proving that a
//    failed tmp-to-target rename NEVER overwrites the prior target (no
//    direct-write fallback) and a failed .bad backup write NEVER clears
//    the pending original or rewrites the target.
//
// Build & run (host toolchain, from the repo root):
//   g++ -std=c++17 -Wall -Wextra -Iinclude
//       tests/persist_test.cpp source/persist.cpp -o build/persist_test
//   ./build/persist_test tests/fixtures
//
// Exit code 0 = all checks passed.
#include "persist.hpp"
#include "persist_io.hpp"

#include <cstdint>
#include <cstdio>
#include <map>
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

// -------------------------------------------------------------------
// In-memory filesystem + fault injection for the failure-path commit
// tests (rework card t_6dfad69f). The commitOps function table binds
// these statics, so persist::commitStoreWithOps (the EXACT flow the
// device commitStore runs) executes against this fs and every injected
// fault is observable: which paths were written (in order), which were
// removed, how many renames were attempted, and the final file map.
// -------------------------------------------------------------------
struct MemFs {
    std::map<std::string, std::string> files; // path -> bytes
    std::vector<std::string> writes;          // writeFile paths, in order
    std::vector<std::string> removes;         // removeFile paths, in order
    int renameCalls = 0;
    bool failRename = false;                  // rename always fails
    bool failRenameOnce = false;              // fail the matching destination once
    std::string failRenameTo;                 // fail rename to this exact path
    std::string failWritePath;                // writeFile fails on this exact path
    std::string failWritePrefix;              // writeFile fails on this prefix
};

static MemFs* g_memfs = nullptr;

static bool memMkpath(const std::string& path) {
    (void)path; // informational on the device; always "succeeds" here
    return true;
}

static bool memWriteFile(const std::string& path, const std::string& bytes) {
    g_memfs->writes.push_back(path);
    if (path == g_memfs->failWritePath) return false;
    if (!g_memfs->failWritePrefix.empty() &&
        path.compare(0, g_memfs->failWritePrefix.size(), g_memfs->failWritePrefix) == 0)
        return false;
    g_memfs->files[path] = bytes;
    return true;
}

static bool memFileExists(const std::string& path) {
    return g_memfs->files.count(path) != 0;
}

static int memRename(const std::string& from, const std::string& to) {
    ++g_memfs->renameCalls;
    if (g_memfs->failRename || to == g_memfs->failRenameTo) {
        if (g_memfs->failRenameOnce) g_memfs->failRenameTo.clear();
        return -1;
    }
    std::map<std::string, std::string>::iterator it = g_memfs->files.find(from);
    if (it == g_memfs->files.end() || g_memfs->files.count(to)) return -1;
    g_memfs->files[to] = it->second;
    g_memfs->files.erase(it);
    return 0;
}

static void memRemove(const std::string& path) {
    g_memfs->removes.push_back(path);
    g_memfs->files.erase(path);
}

static const persist::commitOps kMemOps = {
    memMkpath, memWriteFile, memFileExists, memRename, memRemove
};

// was writeFile ever called on this exact path? (the direct-write-fallback
// proof: a failed rename must leave ZERO write calls on the target)
static bool memWroteTo(const std::string& path) {
    for (size_t i = 0; i < g_memfs->writes.size(); i++)
        if (g_memfs->writes[i] == path) return true;
    return false;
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
    CHECK(strEq(persist::storePath(persist::STORE_SETTINGS), "sdmc:/switch/ComicNX/settings.json"), "settings path");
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

    // -------------------------------------------------------------------
    // failure-path commit mechanics: the injectable commit flow runs against
    // the in-memory fs above with fault injection. The SD rename operation
    // does not replace an existing target, so commits move the old target to
    // a recovery name before installing the tmp. On install failure, the old
    // target is restored or retained for startup recovery. The .bad backup
    // flow still aborts without clearing the original when its write fails.
    // -------------------------------------------------------------------
    {
        using namespace persist;
        const std::string target = storePath(STORE_HISTORY);
        const std::string tmpPath = target + ".tmp";
        const std::string replaceOldPath = target + ".replace-old";
        const std::string bad1 = target + ".bad.1";
        const std::string oldBytes = "{\"schema\":1,\"items\":[\"PRIOR\"]}";

        // Existing SD targets cannot be overwritten by rename. Move the old
        // file aside, install the tmp, and then remove the rollback file.
        {
            MemFs fs; g_memfs = &fs;
            fs.files[target] = oldBytes;
            corruptState state; // no pending event
            std::vector<std::string> items;
            items.push_back(kItemEh);
            commitOutcome oc = commitStoreWithOps(STORE_HISTORY, items, state, kMemOps);
            CHECK(oc == commitOutcome::OK, "commit: happy path outcome OK");
            CHECK(fs.files.count(target) == 1 && fs.files[target] == serializeEnvelope(items),
                  "commit: happy path target holds the new envelope");
            CHECK(fs.writes.size() == 1 && fs.writes[0] == tmpPath,
                  "commit: happy path writes only the tmp");
            CHECK(fs.renameCalls == 2 && !fs.files.count(tmpPath),
                  "commit: replacement moves old target then installs tmp");
            CHECK(!fs.files.count(replaceOldPath),
                  "commit: successful replacement removes rollback file");
            CHECK(!state.pending, "commit: happy path leaves no pending event");
        }

        // contract 1: a failed rename NEVER overwrites the prior target
        {
            MemFs fs; g_memfs = &fs;
            fs.files[target] = oldBytes;
            fs.failRename = true; // inject: rename always fails
            corruptState state;
            std::vector<std::string> items;
            items.push_back(kItemEh);
            commitOutcome oc = commitStoreWithOps(STORE_HISTORY, items, state, kMemOps);
            CHECK(oc == commitOutcome::RENAME_FAILED, "commit: failed rename reports RENAME_FAILED");
            CHECK(fs.files.count(target) == 1 && fs.files[target] == oldBytes,
                  "commit: failed rename leaves the prior target byte-intact");
            CHECK(!memWroteTo(target),
                  "commit: failed rename never writes the target (no direct-write fallback)");
            CHECK(fs.renameCalls == 1, "commit: failed rename attempted exactly once");
            CHECK(!fs.files.count(tmpPath) && !fs.removes.empty() && fs.removes[0] == tmpPath,
                  "commit: failed rename cleans the tmp up");
        }

        // A failed install restores the old target. If restoration also
        // fails, the next load recovers the complete old file.
        {
            MemFs fs; g_memfs = &fs;
            fs.files[target] = oldBytes;
            fs.failRenameTo = target;
            fs.failRenameOnce = true;
            corruptState state;
            std::vector<std::string> items;
            items.push_back(kItemEh);
            commitOutcome oc = commitStoreWithOps(STORE_HISTORY, items, state, kMemOps);
            CHECK(oc == commitOutcome::RENAME_FAILED,
                  "commit: failed install rename reports RENAME_FAILED");
            CHECK(fs.files.count(target) == 1 && fs.files[target] == oldBytes,
                  "commit: failed install restores the prior target");
            CHECK(!fs.files.count(replaceOldPath) && !fs.files.count(tmpPath),
                  "commit: successful rollback removes temporary files");
        }
        {
            MemFs fs; g_memfs = &fs;
            fs.files[target] = oldBytes;
            fs.failRenameTo = target;
            corruptState state;
            std::vector<std::string> items;
            items.push_back(kItemEh);
            CHECK(commitStoreWithOps(STORE_HISTORY, items, state, kMemOps) ==
                      commitOutcome::RENAME_FAILED,
                  "commit: failed rollback leaves commit failed");
            CHECK(!fs.files.count(target) && fs.files[replaceOldPath] == oldBytes,
                  "commit: failed rollback retains old bytes under recovery name");
            fs.failRenameTo.clear();
            CHECK(recoverStoreWithOps(STORE_HISTORY, kMemOps),
                  "recovery: restores the old target after an interrupted replacement");
            CHECK(fs.files.count(target) == 1 && fs.files[target] == oldBytes &&
                  !fs.files.count(replaceOldPath),
                  "recovery: old target is restored and recovery file is consumed");
        }
        {
            MemFs fs; g_memfs = &fs;
            fs.files[target] = "NEW-ENVELOPE";
            fs.files[replaceOldPath] = oldBytes;
            CHECK(recoverStoreWithOps(STORE_HISTORY, kMemOps),
                  "recovery: accepts installed target with stale rollback copy");
            CHECK(fs.files[target] == "NEW-ENVELOPE" && !fs.files.count(replaceOldPath),
                  "recovery: keeps installed target and removes stale rollback copy");
        }

        // contract 2: a failed .bad backup write NEVER clears the pending
        // original and NEVER continues with the rewrite
        {
            MemFs fs; g_memfs = &fs;
            fs.files[target] = oldBytes;
            const std::string original = "CORRUPT-ORIGINAL-BYTES";
            corruptState state;
            state.pending = true;
            state.originalBytes = original;
            fs.failWritePrefix = target + ".bad."; // inject: .bad backup writes fail
            std::vector<std::string> items;
            items.push_back(kItemEh);
            commitOutcome oc = commitStoreWithOps(STORE_HISTORY, items, state, kMemOps);
            CHECK(oc == commitOutcome::BACKUP_FAILED, "commit: failed backup reports BACKUP_FAILED");
            CHECK(state.pending, "commit: failed backup keeps the event pending");
            CHECK(state.originalBytes == original, "commit: failed backup preserves the original bytes");
            CHECK(fs.renameCalls == 0, "commit: failed backup aborts before any rename");
            CHECK(!memWroteTo(target) && !memWroteTo(tmpPath),
                  "commit: failed backup never rewrites the target or the tmp");
            CHECK(fs.files.count(target) == 1 && fs.files[target] == oldBytes,
                  "commit: failed backup leaves the prior target byte-intact");

            // the next commit RETRIES the backup: with the fault cleared,
            // the original lands as .bad.1 FIRST, then the atomic rewrite
            // happens and the event clears
            fs.failWritePrefix.clear();
            oc = commitStoreWithOps(STORE_HISTORY, items, state, kMemOps);
            CHECK(oc == commitOutcome::OK, "commit: retry after backup recovery succeeds");
            CHECK(fs.files.count(bad1) == 1 && fs.files[bad1] == original,
                  "commit: recovered backup lands as .bad.1 with the original bytes");
            CHECK(!state.pending && state.originalBytes.empty(),
                  "commit: successful backup clears the pending event");
            CHECK(fs.files.count(target) == 1 && fs.files[target] == serializeEnvelope(items),
                  "commit: retry rewrites the target with the new envelope");
            size_t badIdx = SIZE_MAX, tmpIdx = SIZE_MAX;
            for (size_t i = 0; i < fs.writes.size(); i++) {
                if (fs.writes[i] == bad1 && badIdx == SIZE_MAX) badIdx = i;
                if (fs.writes[i] == tmpPath && tmpIdx == SIZE_MAX) tmpIdx = i;
            }
            CHECK(badIdx != SIZE_MAX && tmpIdx != SIZE_MAX && badIdx < tmpIdx,
                  "commit: the backup write is recorded before the tmp write");
        }

        // backup slot exhaustion: all 64 slots taken -> the backup write
        // fails -> the commit aborts with the event STILL pending (the
        // original is preserved; the 64 existing backups stay untouched)
        {
            MemFs fs; g_memfs = &fs;
            fs.files[target] = oldBytes;
            for (int n = 1; n <= 64; n++)
                fs.files[target + ".bad." + std::to_string(n)] = "taken-" + std::to_string(n);
            corruptState state;
            state.pending = true;
            state.originalBytes = "ORIGINAL";
            std::vector<std::string> items;
            items.push_back(kItemEh);
            commitOutcome oc = commitStoreWithOps(STORE_HISTORY, items, state, kMemOps);
            CHECK(oc == commitOutcome::BACKUP_FAILED, "commit: exhausted backup slots report BACKUP_FAILED");
            CHECK(state.pending && state.originalBytes == "ORIGINAL",
                  "commit: exhausted backup slots keep the event pending");
            CHECK(fs.renameCalls == 0 && !memWroteTo(target),
                  "commit: exhausted backup slots abort before any rewrite");
            bool intact = true;
            for (int n = 1; n <= 64; n++)
                if (fs.files[target + ".bad." + std::to_string(n)] != "taken-" + std::to_string(n))
                    intact = false;
            CHECK(intact, "commit: exhausted backup slots never overwrite an existing backup");
        }

        // tmp write failure: the target is untouched and the rename is
        // never attempted
        {
            MemFs fs; g_memfs = &fs;
            fs.files[target] = oldBytes;
            fs.failWritePath = tmpPath; // inject: the tmp write fails
            corruptState state;
            std::vector<std::string> items;
            items.push_back(kItemEh);
            commitOutcome oc = commitStoreWithOps(STORE_HISTORY, items, state, kMemOps);
            CHECK(oc == commitOutcome::TMP_WRITE_FAILED, "commit: failed tmp write reports TMP_WRITE_FAILED");
            CHECK(fs.renameCalls == 0, "commit: failed tmp write never attempts the rename");
            CHECK(fs.files[target] == oldBytes && !memWroteTo(target),
                  "commit: failed tmp write leaves the prior target byte-intact");
        }
    }

    if (g_failures == 0) {
        std::printf("persist tests: ALL PASS (%d checks)\n", g_checks);
        return 0;
    }
    std::printf("persist tests: %d FAILURE(S) of %d checks\n", g_failures, g_checks);
    return 1;
}
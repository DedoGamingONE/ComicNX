// Shared SD persistence layer - see include/persist.hpp for the contract
// (G1, card t_0e256f48, v2.0.0 design spec section 1). The pure half below
// is the exact C++ that ships on the Switch and is host-tested by
// tests/persist_test.cpp; the device half (guarded by __SWITCH__) is the
// thin file-I/O edge every store's commit goes through. The commit
// mechanics are the injectable seam of include/persist_io.hpp (rework card
// t_6dfad69f): one pure decision function (commitStoreWithOps) that the
// host suite runs with injected I/O faults.
#include "persist.hpp"
#include "persist_io.hpp"

#include "rapidjson/document.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace persist {

    using namespace rapidjson;

    // ---------------------------------------------------------------------
    // Store registry
    // ---------------------------------------------------------------------
    const char* storeRootDir() { return "sdmc:/switch/ComicNX"; }

    const char* storeFileName(StoreId id) {
        switch (id) {
            case STORE_HISTORY:   return "history.json";
            case STORE_SEARCHES:  return "searches.json";
            case STORE_SETTINGS:  return "settings.json";
            case STORE_DOWNLOADS: return "downloads.json";
            default:              return "";
        }
    }

    std::string storePath(StoreId id) {
        std::string name = storeFileName(id);
        if (name.empty()) return std::string();
        return std::string(storeRootDir()) + "/" + name;
    }

    std::size_t storeCap(StoreId id) {
        switch (id) {
            case STORE_HISTORY:  return 1000;  // spec section 1.2
            case STORE_SEARCHES: return 100;   // spec section 1.2
            default:             return 0;     // settings/downloads: uncapped
        }
    }

    // ---------------------------------------------------------------------
    // Envelope
    // ---------------------------------------------------------------------
    namespace {
        // Re-emit one parsed JSON value as its own compact string. Used to
        // slice the items array into per-item storage without re-scanning
        // the source bytes (which would have to track brace/escape state).
        std::string valueToJson(const Value& v) {
            StringBuffer sb;
            Writer<StringBuffer> w(sb);
            v.Accept(w);
            return std::string(sb.GetString(), sb.GetSize());
        }
    }

    bool parseEnvelope(const std::string& json, document& out) {
        Document d;
        // length-explicit parse: embedded NULs cannot truncate the document
        d.Parse(json.c_str(), json.size());
        if (d.HasParseError()) return false;
        if (!d.IsObject()) return false;

        // schema: integer, exactly the current version. Missing, non-integer
        // or > 1 (or < 1) loads as EMPTY + dirty (spec section 1.2).
        if (!d.HasMember("schema")) return false;
        const Value& schema = d["schema"];
        if (!schema.IsInt()) return false;
        if (schema.GetInt() != kSchemaVersion) return false;

        // items: array of objects (strict: one non-object element invalidates
        // the whole file and routes it to the corruption policy).
        if (!d.HasMember("items")) return false;
        const Value& items = d["items"];
        if (!items.IsArray()) return false;

        std::vector<std::string> parsed;
        parsed.reserve(items.Size());
        for (Value::ConstValueIterator it = items.Begin(); it != items.End(); ++it) {
            if (!it->IsObject()) return false;
            parsed.push_back(valueToJson(*it));
        }

        out.items = parsed;
        out.dirty = false;
        out.corrupt = false;
        return true;
    }

    std::string serializeEnvelope(const std::vector<std::string>& items) {
        StringBuffer sb;
        Writer<StringBuffer> w(sb);
        w.StartObject();
        w.Key("schema");
        w.Int(kSchemaVersion);
        w.Key("items");
        w.StartArray();
        for (std::size_t i = 0; i < items.size(); i++) {
            Document d;
            d.Parse(items[i].c_str(), items[i].size());
            if (!d.HasParseError() && d.IsObject()) {
                d.Accept(w);
            } else {
                // defensive: the pure rules only hand over validated items,
                // but a malformed one must never corrupt the whole envelope
                w.StartObject();
                w.EndObject();
            }
        }
        w.EndArray();
        w.EndObject();
        return std::string(sb.GetString(), sb.GetSize());
    }

    // ---------------------------------------------------------------------
    // Corruption policy
    // ---------------------------------------------------------------------
    loadState classifyLoad(bool fileOk, bool parseOk) {
        if (!fileOk) return loadState::MISSING;
        return parseOk ? loadState::OK : loadState::CORRUPT;
    }

    // ---------------------------------------------------------------------
    // Item rules
    // ---------------------------------------------------------------------
    long long itemTs(const std::string& itemJson) {
        Document d;
        d.Parse(itemJson.c_str(), itemJson.size());
        if (d.HasParseError() || !d.IsObject() || !d.HasMember("ts")) return 0;
        const Value& v = d["ts"];
        if (v.IsInt64()) return (long long)v.GetInt64();
        if (v.IsUint64()) {
            // clamp rather than wrap: a hostile huge value must not flip the
            // ordering sign
            const uint64_t kMax = 0x7FFFFFFFFFFFFFFFull;
            uint64_t u = v.GetUint64();
            return (long long)(u > kMax ? kMax : u);
        }
        return 0; // missing, non-integer (string/double/bool), out of range
    }

    void normalizeNewestFirst(std::vector<std::string>& items) {
        // Schwartzian transform: one parse per item, then a stable sort on
        // (ts desc, stored index). Equal ts keep stored order (stable), and
        // the index tiebreak makes the order deterministic even for a
        // non-stable comparator.
        std::vector<std::pair<long long, std::size_t>> keyed;
        keyed.reserve(items.size());
        for (std::size_t i = 0; i < items.size(); i++)
            keyed.push_back(std::make_pair(itemTs(items[i]), i));
        std::stable_sort(keyed.begin(), keyed.end(),
                         [](const std::pair<long long, std::size_t>& a,
                            const std::pair<long long, std::size_t>& b) {
            return a.first > b.first;
        });
        std::vector<std::string> ordered;
        ordered.reserve(items.size());
        for (std::size_t i = 0; i < keyed.size(); i++)
            ordered.push_back(items[keyed[i].second]);
        items.swap(ordered);
    }

    void insertNewest(std::vector<std::string>& items,
                      const std::string& itemJson,
                      std::size_t cap,
                      std::string (*keyOf)(const std::string&)) {
        std::string key = keyOf(itemJson);
        if (!key.empty()) {
            // drop EVERY existing item with the same dedupe key: re-opening
            // (or re-saving) moves the item to the top instead of adding a
            // duplicate (spec section 1.3)
            std::vector<std::string> kept;
            kept.reserve(items.size());
            for (std::size_t i = 0; i < items.size(); i++)
                if (keyOf(items[i]) != key) kept.push_back(items[i]);
            items.swap(kept);
        }
        items.insert(items.begin(), itemJson);
        if (cap > 0 && items.size() > cap)
            items.resize(cap); // overflow drops from the tail (oldest)
    }

    // ---------------------------------------------------------------------
    // Commit mechanics (pure + injectable; rework card t_6dfad69f). The
    // device commitStore delegates to commitStoreWithOps below; the host
    // suite runs the SAME function against an in-memory filesystem with
    // fault injection (tests/persist_test.cpp).
    // ---------------------------------------------------------------------
    namespace {
        // First free <file>.bad.<n> slot, n from 1 up: never overwrites an
        // existing backup. Returns false when all 64 slots are taken or
        // the backup write itself fails; commitStoreWithOps then aborts
        // the commit with the event STILL pending (the original is
        // preserved until a backup succeeds, and the next commit retries).
        bool writeBadBackup(StoreId id, const std::string& bytes, const commitOps& ops) {
            for (int n = 1; n <= 64; n++) {
                std::string path = storePath(id) + ".bad." + std::to_string(n);
                if (!ops.fileExists(path))
                    return ops.writeFile(path, bytes);
            }
            return false;
        }
    }

    bool recoverStoreWithOps(StoreId id, const commitOps& ops) {
        const std::string target = storePath(id);
        if (target.empty()) return false;
        const std::string recovery = target + ".replace-old";
        if (!ops.fileExists(recovery)) return true;
        if (ops.fileExists(target)) {
            // The new target was installed before interruption. The old
            // copy is stale and can be discarded.
            ops.removeFile(recovery);
            return !ops.fileExists(recovery);
        }
        // The target was moved aside but the new file was not installed.
        return ops.renameFile(recovery, target) == 0;
    }

    commitOutcome commitStoreWithOps(StoreId id,
                                     const std::vector<std::string>& items,
                                     corruptState& state,
                                     const commitOps& ops) {
        if (!recoverStoreWithOps(id, ops))
            return commitOutcome::RENAME_FAILED;
        // 1) the corruption-event backup goes FIRST: the original bytes
        //    are kept BEFORE the rewrite (spec section 1.2). A failed
        //    backup write aborts the commit with the event STILL pending:
        //    the original is preserved until a backup succeeds (no
        //    clearing, no rewrite) and the next commit retries it.
        if (state.pending) {
            if (!writeBadBackup(id, state.originalBytes, ops))
                return commitOutcome::BACKUP_FAILED;
            state.pending = false;
            state.originalBytes.clear();
        }
        // 2) write the complete next file before moving the current target.
        ops.mkpath(storeRootDir());
        std::string payload = serializeEnvelope(items);
        std::string tmp = storePath(id) + ".tmp";
        if (!ops.writeFile(tmp, payload))
            return commitOutcome::TMP_WRITE_FAILED;
        const std::string target = storePath(id);
        const std::string recovery = target + ".replace-old";
        const bool hadTarget = ops.fileExists(target);
        // Horizon's SD rename refuses an existing destination. Move the
        // complete old target to a recovery path, then install the tmp.
        if (hadTarget && ops.renameFile(target, recovery) != 0) {
            ops.removeFile(tmp);
            return commitOutcome::RENAME_FAILED;
        }
        if (ops.renameFile(tmp, target) != 0) {
            ops.removeFile(tmp);
            if (hadTarget)
                recoverStoreWithOps(id, ops);
            return commitOutcome::RENAME_FAILED;
        }
        if (hadTarget)
            ops.removeFile(recovery);
        return commitOutcome::OK;
    }

} // namespace persist

// ---------------------------------------------------------------------
// Device half (Switch-only): the thin file edge. UI thread only, at
// commit points - never on the render thread, never from the netq
// worker (see the header's threading note).
// ---------------------------------------------------------------------
#ifdef __SWITCH__

#include "comicnx.hpp"
#include "fs.hpp"

#include <stdio.h>

namespace persist {

    namespace {
        // Per-session corruption-event bookkeeping (spec section 1.2: "the
        // original bytes are kept as <file>.bad.<n> before the rewrite, one
        // backup per distinct corruption event per session"). The corrupt
        // original is retained from loadStore until the next commitStore
        // writes the backup; the pending flag then clears, so a second
        // corruption event in the same session would back up again (a
        // distinct event), while the same event can never be backed up
        // twice. A FAILED backup write keeps the event pending (the
        // original stays preserved): only a successful backup clears it.
        corruptState g_corruptEvents[STORE_COUNT];

        // The device binding of the commit ops table: the thin fs:: file
        // edge the pure, host-tested commitStoreWithOps (persist_io.hpp)
        // runs through. Kept this thin on purpose - every commit decision
        // lives in the pure function the host suite fault-injects.
        bool devMkpath(const std::string& path) { return fs::mkpath(path); }
        bool devWriteFile(const std::string& path, const std::string& bytes) { return fs::writeFile(path, bytes); }
        bool devFileExists(const std::string& path) { return fs::fileExists(path); }
        int devRename(const std::string& from, const std::string& to) { return rename(from.c_str(), to.c_str()); }
        void devRemove(const std::string& path) { remove(path.c_str()); }
        const commitOps kCommitOps = {
            devMkpath, devWriteFile, devFileExists, devRename, devRemove
        };
    }

    bool readStoreFile(StoreId id, std::string& bytesOut) {
        bytesOut.clear();
        std::string path = storePath(id);
        if (path.empty()) return false;
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) return false;
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
            bytesOut.append(buf, n);
        bool ok = (ferror(f) == 0);
        fclose(f);
        return ok;
    }

    loadState loadStore(StoreId id, std::vector<std::string>& itemsOut) {
        itemsOut.clear();
        if (!recoverStoreWithOps(id, kCommitOps))
            PRINTF("ERROR: %s: previous replacement recovery failed\n", storeFileName(id));
        std::string bytes;
        bool fileOk = readStoreFile(id, bytes);
        document doc;
        bool parseOk = fileOk && parseEnvelope(bytes, doc);
        loadState st = classifyLoad(fileOk, parseOk);
        switch (st) {
            case loadState::OK:
                itemsOut = doc.items;
                // "loads keep stored order after the first normalize"
                normalizeNewestFirst(itemsOut);
                break;
            case loadState::MISSING:
                // EMPTY + dirty: the next commit materializes the file;
                // there are no original bytes to back up
                break;
            case loadState::CORRUPT:
                // EMPTY + dirty + one .bad backup per distinct corruption
                // event per session (retained until the next commit)
                if (!g_corruptEvents[id].pending) {
                    g_corruptEvents[id].pending = true;
                    g_corruptEvents[id].originalBytes = bytes;
                }
                PRINTF("WARN: %s: corrupt state file (%d bytes): loading EMPTY, .bad backup pending\n",
                       storeFileName(id), (int)bytes.size());
                break;
        }
        return st;
    }

    bool commitStore(StoreId id, const std::vector<std::string>& items) {
        // The whole decision flow lives in the pure, host-tested
        // commitStoreWithOps (persist_io.hpp, rework card t_6dfad69f); the
        // device side only binds the fs:: edge and maps the outcome to log
        // Failure semantics (host-proven through the injected I/O seam):
        //  * a failed .bad backup write aborts the commit with the event
        //    STILL pending: the corrupt original is preserved until a
        //    backup succeeds (the next commit retries it);
        //  * SD rename cannot replace a target, so it is moved to
        //    .replace-old first; a failed install restores it or leaves it
        //    recoverable under that name for the next load.
        // In every failure the in-memory state still applies for the
        // session (the caller keeps its items); only persistence failed.
        commitOutcome oc = commitStoreWithOps(id, items, g_corruptEvents[id], kCommitOps);
        switch (oc) {
            case commitOutcome::OK:
                return true;
            case commitOutcome::BACKUP_FAILED:
                PRINTF("ERROR: %s: commit: .bad backup write failed: original bytes preserved, commit aborted\n",
                       storeFileName(id));
                return false;
            case commitOutcome::TMP_WRITE_FAILED:
                PRINTF("ERROR: %s: commit: tmp write failed: prior target untouched\n",
                       storeFileName(id));
                return false;
            case commitOutcome::RENAME_FAILED:
                PRINTF("ERROR: %s: commit rename failed: old bytes restored or retained under recovery name\n",
                       storeFileName(id));
                return false;
        }
        return false; // unreachable
    }

} // namespace persist

#endif // __SWITCH__
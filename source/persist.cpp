// Shared SD persistence layer - see include/persist.hpp for the contract
// (G1, card t_0e256f48, v2.0.0 design spec section 1). The pure half below
// is the exact C++ that ships on the Switch and is host-tested by
// tests/persist_test.cpp; the device half (guarded by __SWITCH__) is the
// thin file-I/O edge every store's commit goes through.
#include "persist.hpp"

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
        // twice.
        struct corruptEvent {
            bool pending = false;
            std::string originalBytes;
        };
        corruptEvent g_corruptEvents[STORE_COUNT];

        // First free <file>.bad.<n> slot, n from 1 up: never overwrites an
        // existing backup. Returns false (logged by the caller) when 64
        // backups already exist - the commit then continues without one
        // rather than fail (the in-memory state still applies).
        bool writeBadBackup(StoreId id, const std::string& bytes) {
            for (int n = 1; n <= 64; n++) {
                std::string path = storePath(id) + ".bad." + std::to_string(n);
                if (!fs::fileExists(path))
                    return fs::writeFile(path, bytes);
            }
            return false;
        }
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
        // 1) the corruption-event backup goes FIRST: the original bytes are
        //    kept BEFORE the rewrite (spec section 1.2)
        if (g_corruptEvents[id].pending) {
            if (!writeBadBackup(id, g_corruptEvents[id].originalBytes))
                PRINTF("WARN: %s: could not write .bad backup (commit continues)\n",
                       storeFileName(id));
            g_corruptEvents[id].pending = false;
            g_corruptEvents[id].originalBytes.clear();
        }
        // 2) the atomic commit: write <file>.tmp, rename() over <file>
        //    (same directory, so the rename is the atomic exchange point on
        //    sdmc). A rename failure falls back to the direct write, logged
        //    but never fatal.
        fs::mkpath(storeRootDir());
        std::string payload = serializeEnvelope(items);
        std::string tmp = storePath(id) + ".tmp";
        if (!fs::writeFile(tmp, payload)) {
            PRINTF("ERROR: %s: commit: tmp write failed\n", storeFileName(id));
            return false;
        }
        if (rename(tmp.c_str(), storePath(id).c_str()) == 0)
            return true;
        PRINTF("WARN: %s: commit: rename failed, falling back to direct write\n",
               storeFileName(id));
        bool ok = fs::writeFile(storePath(id), payload);
        remove(tmp.c_str());
        return ok;
    }

} // namespace persist

#endif // __SWITCH__
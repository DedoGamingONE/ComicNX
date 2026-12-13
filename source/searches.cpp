// Saved-search store - see include/searches.hpp for the contract (G2, card
// t_cc2c8dc8). The pure half below is the exact C++ that ships on the
// Switch and is host-tested by tests/searches_test.cpp; the device half
// (guarded by __SWITCH__) owns the searches.json file through the shared
// persistence layer (persist::loadStore/commitStore).
#include "searches.hpp"

#include "rapidjson/document.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

namespace searches {

    using namespace rapidjson;

    // ---------------------------------------------------------------------
    // Record shape
    // ---------------------------------------------------------------------
    std::string entryToJson(const entry& e) {
        StringBuffer sb;
        Writer<StringBuffer> w(sb);
        w.StartObject();
        w.Key("site");
        w.String(e.site.c_str(), e.site.size());
        w.Key("mode");
        w.String(e.mode.c_str(), e.mode.size());
        w.Key("query");
        w.String(e.query.c_str(), e.query.size());
        // tag_id: null when no picked tag exists (spec section 1.3
        // record shape), the integer id otherwise
        w.Key("tag_id");
        if (e.tagId >= 0) {
            w.Int((int)e.tagId);
        } else {
            w.Null();
        }
        w.Key("ts");
        w.Int64(e.ts);
        w.EndObject();
        return std::string(sb.GetString(), sb.GetSize());
    }

    bool jsonToEntry(const std::string& itemJson, entry& out) {
        Document d;
        // length-explicit parse: embedded NULs cannot truncate the document
        d.Parse(itemJson.c_str(), itemJson.size());
        if (d.HasParseError() || !d.IsObject()) return false;
        // site: required non-empty string
        if (!d.HasMember("site") || !d["site"].IsString()) return false;
        out.site = d["site"].GetString();
        if (out.site.empty()) return false;
        // mode: required string, exactly "search" or "tag" (spec 1.3)
        if (!d.HasMember("mode") || !d["mode"].IsString()) return false;
        out.mode = d["mode"].GetString();
        if (out.mode != "search" && out.mode != "tag") return false;
        // query: required non-empty string
        if (!d.HasMember("query") || !d["query"].IsString()) return false;
        out.query = d["query"].GetString();
        if (out.query.empty()) return false;
        // tag_id: missing or null -> none; an integer >= 0 -> the picked
        // tag id. Any other member (a negative integer, a string) makes
        // the item unusable - the record shape pins it to null or >= 0.
        out.tagId = -1;
        if (d.HasMember("tag_id")) {
            const Value& v = d["tag_id"];
            if (v.IsNull()) {
                // explicit null: the default (no picked tag)
            } else if (v.IsInt()) {
                if (v.GetInt() < 0) return false;
                out.tagId = v.GetInt();
            } else {
                return false;
            }
        }
        // ts: the shared persist rule (missing/non-integer -> 0)
        out.ts = persist::itemTs(itemJson);
        return true;
    }

    // ---------------------------------------------------------------------
    // Dedupe
    // ---------------------------------------------------------------------
    std::string dedupeKeyOf(const entry& e) {
        if (e.site.empty() || e.mode.empty() || e.query.empty()) return std::string();
        return e.site + "\x1f" + e.mode + "\x1f" + e.query;
    }

    std::string dedupeKeyOfItem(const std::string& itemJson) {
        Document d;
        d.Parse(itemJson.c_str(), itemJson.size());
        if (d.HasParseError() || !d.IsObject()) return std::string();
        std::string site, mode, query;
        if (d.HasMember("site") && d["site"].IsString())
            site = d["site"].GetString();
        if (d.HasMember("mode") && d["mode"].IsString())
            mode = d["mode"].GetString();
        if (d.HasMember("query") && d["query"].IsString())
            query = d["query"].GetString();
        if (site.empty() || mode.empty() || query.empty()) return std::string();
        return site + "\x1f" + mode + "\x1f" + query;
    }

    // ---------------------------------------------------------------------
    // Record flow
    // ---------------------------------------------------------------------
    void recordIn(std::vector<std::string>& items, const entry& e, std::size_t cap) {
        persist::insertNewest(items, entryToJson(e), cap, dedupeKeyOfItem);
    }

    std::string displayQuery(const std::string& query) {
        std::string out = query;
        for (size_t i = 0; i < out.size(); i++)
            if (out[i] == '+') out[i] = ' ';
        return out;
    }

    // ---------------------------------------------------------------------
    // Save-side builder
    // ---------------------------------------------------------------------
    bool entryFromState(const std::string& siteName,
                        model::searchMode mode,
                        const std::string& searchString,
                        const model::tag& searchTag,
                        long long ts,
                        entry& out) {
        if (siteName.empty()) return false;
        out = entry(); // fresh: no stale fields survive
        out.site = siteName;
        out.ts = ts;
        std::string normalized;
        switch (mode) {
            case model::searchMode::ALL:
                // the browse-all view is not a query: nothing to save
                return false;
            case model::searchMode::SEARCH:
                // the wire query is the normalized input (normalizeInput
                // is idempotent on already-normalized input, so the
                // interactive search() path's value passes through
                // unchanged; the re-normalize pins the spec's "normalized
                // wire format" at the store boundary)
                if (!searchpath::normalizeInput(searchString, normalized))
                    return false;
                out.mode = "search";
                out.query = normalized;
                break;
            case model::searchMode::TAG:
                if (searchTag.id >= 0) {
                    // picked tag (from a comic's tag list): the stored
                    // query is the normalized tag name and tag_id carries
                    // the id (spec section 1.3)
                    if (!searchpath::normalizeInput(searchTag.name, normalized))
                        return false;
                    out.mode = "tag";
                    out.query = normalized;
                    out.tagId = searchTag.id;
                } else {
                    // manual tag search (issue #5): the "tag:<name>"
                    // query, exactly as searchpath::manualTagQuery
                    // produces it; the tag_id stays null
                    if (!searchpath::normalizeInput(searchTag.name, normalized))
                        return false;
                    out.mode = "tag";
                    out.query = searchpath::manualTagQuery(normalized);
                }
                break;
        }
        return true;
    }

    // ---------------------------------------------------------------------
    // Open-side rebuild
    // ---------------------------------------------------------------------
    bool stateFromEntry(const entry& e, searchState& out) {
        if (e.query.empty()) return false;
        out = searchState(); // deterministic fill: no stale fields survive
        if (e.mode == "search") {
            out.mode = model::searchMode::SEARCH;
            out.searchString = e.query;
            // no-tag placeholder (listingRequestFor ignores the tag in
            // SEARCH mode, exactly as the interactive path's state does)
            out.searchTag.id = -1;
            return true;
        }
        if (e.mode == "tag") {
            out.mode = model::searchMode::TAG;
            out.searchTag.id = (e.tagId >= 0) ? (int)e.tagId : -1;
            if (e.tagId >= 0) {
                // picked tag: the stored query IS the tag name
                out.searchTag.name = e.query;
                out.searchTag.type = "picked";
            } else {
                // manual tag: the stored query is "tag:<name>"; strip the
                // prefix so listingRequestFor regenerates it verbatim.
                // A hand-edited query without the prefix stays the whole
                // name (tolerant: it still opens as a manual tag search).
                const std::string prefix = "tag:";
                if (e.query.size() > prefix.size() &&
                    e.query.compare(0, prefix.size(), prefix) == 0) {
                    out.searchTag.name = e.query.substr(prefix.size());
                } else {
                    out.searchTag.name = e.query;
                }
                out.searchTag.type = "manual";
            }
            return true;
        }
        return false; // unknown mode (jsonToEntry rejects these, but the
                      // rebuild must not trust its caller)
    }

    // ---------------------------------------------------------------------
    // Save-result dialog decision (G2 rework, card t_fa86478c): the
    // dialog follows the recordSave commit outcome - success only after
    // a successful commit, an honest session-only message otherwise
    // ---------------------------------------------------------------------
    saveDialog saveDialogFor(bool committed, const entry& e) {
        std::string shown = displayQuery(e.query);
        if (shown.size() > 48) shown = shown.substr(0, 47) + "...";
        saveDialog d;
        if (committed) {
            // the entry is committed to searches.json: it survives an exit
            d.title = "Search saved";
            d.body = e.site + " / " + e.mode + ": " + shown;
        } else {
            // the commit failed (SD I/O): the record stays in the in-memory
            // list for this session only, so the message says exactly that
            // and never claims the search survived
            d.title = "Search not saved";
            d.body = e.site + " / " + e.mode + ": " + shown +
                     " was not written to searches.json: it stays available for this session only";
        }
        return d;
    }

} // namespace searches

// ---------------------------------------------------------------------
// Device half (Switch-only): the searches.json file edge through the
// shared persistence layer. UI thread only, at commit points (explicit
// saves) - never on the render thread, never from the netq worker.
// ---------------------------------------------------------------------
#ifdef __SWITCH__

#include "comicnx.hpp"
#include "site.hpp"

namespace searches {

    namespace {
        // the loaded session state (load() at startup; recordSave()
        // write-throughs; the view parses rows on demand)
        std::vector<std::string> g_items;
        bool g_loaded = false;
    }

    std::size_t load() {
        if (g_loaded) return g_items.size();
        g_loaded = true;
        persist::loadState st = persist::loadStore(persist::STORE_SEARCHES, g_items);
        PRINTF("INFO: searches: loaded %d item(s) (load state %d)\n",
               (int)g_items.size(), (int)st);
        return g_items.size();
    }

    const std::vector<std::string>& items() {
        return g_items;
    }

    std::size_t size() {
        return g_items.size();
    }

    bool entryAt(std::size_t index, entry& out) {
        if (index >= g_items.size()) return false;
        return jsonToEntry(g_items[index], out);
    }

    bool recordSave(const entry& e) {
        if (!g_loaded) load(); // defensive: never record into an unloaded state
        if (e.site.empty() || e.mode.empty() || e.query.empty()) {
            PRINTF("WARN: searches: recordSave with an empty site/mode/query (nothing recorded)\n");
            return false;
        }
        recordIn(g_items, e, persist::storeCap(persist::STORE_SEARCHES));
        bool ok = persist::commitStore(persist::STORE_SEARCHES, g_items);
        if (!ok)
            PRINTF("WARN: searches: commit failed (the record stays in memory for this session)\n");
        return ok;
    }

} // namespace searches

#endif // __SWITCH__
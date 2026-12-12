// Read-history store - see include/history.hpp for the contract (G1, card
// t_0e256f48). The pure half below is the exact C++ that ships on the
// Switch and is host-tested by tests/history_test.cpp; the device half
// (guarded by __SWITCH__) owns the history.json file through the shared
// persistence layer (persist::loadStore/commitStore).
#include "history.hpp"

#include "rapidjson/document.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

namespace history {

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
        w.Key("id");
        w.String(e.id.c_str(), e.id.size());
        // replay fields: omitted when empty (spec section 1.3 record shape:
        // token is e-hentai-only, media_id nhentai-only)
        if (!e.token.empty()) {
            w.Key("token");
            w.String(e.token.c_str(), e.token.size());
        }
        if (!e.mediaId.empty()) {
            w.Key("media_id");
            w.String(e.mediaId.c_str(), e.mediaId.size());
        }
        w.Key("title");
        w.String(e.title.c_str(), e.title.size());
        w.Key("ts");
        w.Int64(e.ts);
        w.EndObject();
        return std::string(sb.GetString(), sb.GetSize());
    }

    bool jsonToEntry(const std::string& itemJson, entry& out) {
        Document d;
        d.Parse(itemJson.c_str(), itemJson.size());
        if (d.HasParseError() || !d.IsObject()) return false;
        // site: required string
        if (!d.HasMember("site") || !d["site"].IsString()) return false;
        out.site = d["site"].GetString();
        // id: required non-empty string
        if (!d.HasMember("id") || !d["id"].IsString()) return false;
        out.id = d["id"].GetString();
        if (out.id.empty()) return false;
        // token / media_id: missing, null or string (the record shape
        // omits them per site; the null-tolerant read keeps hand-edited
        // or future files readable)
        out.token.clear();
        out.mediaId.clear();
        if (d.HasMember("token") && d["token"].IsString())
            out.token = d["token"].GetString();
        if (d.HasMember("media_id") && d["media_id"].IsString())
            out.mediaId = d["media_id"].GetString();
        // title: missing -> empty (the row still opens by id)
        out.title.clear();
        if (d.HasMember("title") && d["title"].IsString())
            out.title = d["title"].GetString();
        // ts: the shared persist rule (missing/non-integer -> 0)
        out.ts = persist::itemTs(itemJson);
        return true;
    }

    // ---------------------------------------------------------------------
    // Dedupe
    // ---------------------------------------------------------------------
    std::string dedupeKeyOf(const entry& e) {
        if (e.site.empty() || e.id.empty()) return std::string();
        return e.site + "\x1f" + e.id;
    }

    std::string dedupeKeyOfItem(const std::string& itemJson) {
        Document d;
        d.Parse(itemJson.c_str(), itemJson.size());
        if (d.HasParseError() || !d.IsObject()) return std::string();
        std::string site, id;
        if (d.HasMember("site") && d["site"].IsString())
            site = d["site"].GetString();
        if (d.HasMember("id") && d["id"].IsString())
            id = d["id"].GetString();
        if (site.empty() || id.empty()) return std::string();
        return site + "\x1f" + id;
    }

    // ---------------------------------------------------------------------
    // Record flow
    // ---------------------------------------------------------------------
    void recordIn(std::vector<std::string>& items, const entry& e, std::size_t cap) {
        persist::insertNewest(items, entryToJson(e), cap, dedupeKeyOfItem);
    }

    std::string formatAge(long long ts, long long now) {
        if (ts <= 0) return "unknown";
        long long age = now - ts;
        if (age < 0) age = 0; // clock skew: show the freshest label
        if (age < 60) return "just now";
        long long mins = age / 60;
        if (mins < 60) return std::to_string(mins) + " min ago";
        long long hours = mins / 60;
        if (hours < 24) return std::to_string(hours) + " h ago";
        return std::to_string(hours / 24) + " d ago";
    }

    // ---------------------------------------------------------------------
    // Reopen
    // ---------------------------------------------------------------------
    bool siteIdFromName(const std::string& siteName, site::SiteId& out) {
        // the pure mirror of site::siteName()'s wire values (site.cpp is
        // the device half of the adapter seam; the names are the contract)
        if (siteName == "nhentai") {
            out = site::SITE_NHENTAI;
            return true;
        }
        if (siteName == "e-hentai") {
            out = site::SITE_EHENTAI;
            return true;
        }
        return false;
    }

    bool comicFromEntry(const entry& e, model::comic& out) {
        site::SiteId siteId;
        if (!siteIdFromName(e.site, siteId)) return false;
        if (e.id.empty()) return false;
        out = model::comic(); // fresh: no listing state survives
        out.name = e.title;
        out.id = e.id;
        out.token = e.token;
        out.mediaId = e.mediaId;
        out.site = (int)siteId;
        // pages/timestamp/mediaFType stay at their defaults: the record
        // shape carries no page count or upload date (spec section 1.3),
        // and the open path tolerates that (nhentai: the lazy detail
        // fetch enriches; e-hentai: the token chain resolves pages)
        return true;
    }

} // namespace history

// ---------------------------------------------------------------------
// Device half (Switch-only): the history.json file edge through the
// shared persistence layer. UI thread only, at commit points (gallery
// opens) - never on the render thread, never from the netq worker.
// ---------------------------------------------------------------------
#ifdef __SWITCH__

#include "comicnx.hpp"

#include <time.h>

namespace history {

    namespace {
        // the loaded session state (load() at startup; recordOpen()
        // write-throughs; the view parses rows on demand)
        std::vector<std::string> g_items;
        bool g_loaded = false;
    }

    std::size_t load() {
        if (g_loaded) return g_items.size();
        g_loaded = true;
        persist::loadState st = persist::loadStore(persist::STORE_HISTORY, g_items);
        PRINTF("INFO: history: loaded %d item(s) (load state %d)\n",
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

    bool recordOpen(const model::comic& comic) {
        if (!g_loaded) load(); // defensive: never record into an unloaded state
        if (comic.id.empty()) {
            PRINTF("WARN: history: recordOpen with an empty id (nothing recorded)\n");
            return false;
        }
        entry e;
        e.site = site::siteName((site::SiteId)comic.site);
        e.id = comic.id;
        e.token = comic.token;
        e.mediaId = comic.mediaId;
        e.title = comic.name;
        e.ts = (long long)time(0);
        recordIn(g_items, e, persist::storeCap(persist::STORE_HISTORY));
        bool ok = persist::commitStore(persist::STORE_HISTORY, g_items);
        if (!ok)
            PRINTF("WARN: history: commit failed (the record stays in memory for this session)\n");
        return ok;
    }

} // namespace history

#endif // __SWITCH__
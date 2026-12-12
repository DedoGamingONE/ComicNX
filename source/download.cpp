// Full-gallery download manager, pure logic - see include/download.hpp for
// the contract (G5, card t_41a1cfee, v2.0.0 design spec sections 1.3 + 4).
// Pure C++17: std + vendored rapidjson + the site_eh cache-candidate probe;
// no libnx/swurl/Plutonium dependency, so the host suite (tests/download_
// test.cpp) compiles and runs the EXACT shipping code against fake probe
// sets. The device half lives in source/download_manager.cpp.
#include "download.hpp"
#include "comicnx.hpp"
#include "site.hpp"
#include "rapidjson/document.h"

#include <algorithm>
#include <cctype>

namespace downloads {

    using namespace rapidjson;

    namespace {
        // Guarded JSON access (the search_path.cpp C11 idiom: unguarded
        // rapidjson operator[] asserts on missing members).
        const Value *member(const Value &obj, const char *name) {
            if(!obj.IsObject()) return nullptr;
            if(!obj.HasMember(name)) return nullptr;
            return &obj[name];
        }
        bool getStr(const Value &obj, const char *name, std::string &out) {
            const Value *m = member(obj, name);
            if(m != nullptr && m->IsString()) {
                out = m->GetString();
                return true; // empty strings are allowed here (title/note)
            }
            return false;
        }
        // string-or-null member; null/missing leaves out untouched
        bool getStrOrNull(const Value &obj, const char *name, std::string &out) {
            const Value *m = member(obj, name);
            if(m == nullptr) return false;
            if(m->IsString()) { out = m->GetString(); return true; }
            if(m->IsNull()) return true;
            return false;
        }
        // id accepts string or integer members (a hand-edited manifest may
        // carry the numeric id; the wire format from the device is string)
        bool getId(const Value &obj, const char *name, std::string &out) {
            const Value *m = member(obj, name);
            if(m == nullptr) return false;
            if(m->IsString()) { out = m->GetString(); return !out.empty(); }
            if(m->IsInt()) { out = std::to_string(m->GetInt()); return true; }
            return false;
        }
        // non-negative integer member with default fallback
        bool getNonNegInt(const Value &obj, const char *name, int &out) {
            const Value *m = member(obj, name);
            if(m == nullptr) return false;
            if(m->IsInt() && m->GetInt() >= 0) { out = m->GetInt(); return true; }
            if(m->IsUint64() && m->GetUint64() <= (uint64_t)2147483647) { out = (int)m->GetUint64(); return true; }
            return false;
        }
        bool getInt64(const Value &obj, const char *name, long long &out) {
            const Value *m = member(obj, name);
            if(m == nullptr) return false;
            if(m->IsInt64()) { out = m->GetInt64(); return true; }
            if(m->IsInt()) { out = m->GetInt(); return true; }
            if(m->IsUint64() && m->GetUint64() <= (uint64_t)9223372036854775807ULL) { out = (long long)m->GetUint64(); return true; }
            return false;
        }
        // Minimal JSON string escaping for the serializer (titles are user
        // data: quotes and backslashes occur; control characters stay \uXX).
        void appendEscaped(std::string &out, const std::string &s) {
            out += '"';
            for(size_t i = 0; i < s.size(); i++) {
                char c = s[i];
                if(c == '"' || c == '\\') { out += '\\'; out += c; }
                else if((unsigned char)c < 0x20) {
                    static const char *hex = "0123456789abcdef";
                    out += "\\u00";
                    out += hex[(unsigned char)c >> 4];
                    out += hex[(unsigned char)c & 0xF];
                }
                else out += c;
            }
            out += '"';
        }
        // site string -> cache subdirectory, mirroring site::siteDir
        // ("ehentai" for e-hentai, "nhentai" otherwise - the same else
        // branch site.cpp uses, so an unknown site string can never point
        // the probe at a third directory)
        const char *siteDirFor(const std::string &site) {
            return site == "e-hentai" ? "ehentai" : "nhentai";
        }
    }

    // ---------------------------------------------------------------------
    // JSON envelope
    // ---------------------------------------------------------------------
    bool parseManifestJson(const std::string &json, std::vector<Item> &out) {
        out.clear();
        if(json.empty()) return false;
        Document d;
        d.Parse(json.c_str());
        if(d.HasParseError()) return false;
        if(!d.IsObject()) return false;
        // schema: integer == 1 only (spec section 1.2: missing, non-integer
        // or greater-than-1 all load as EMPTY + DIRTY)
        const Value *schema = member(d, "schema");
        if(schema == nullptr) return false;
        if(!schema->IsInt() && !schema->IsUint() && !schema->IsInt64() && !schema->IsUint64())
            return false;
        long long schemaVal = 0;
        if(!getInt64(d, "schema", schemaVal)) return false;
        if(schemaVal != 1) return false;
        // items: a present array (a missing/non-array items member is a
        // schema violation, not an empty manifest)
        const Value *items = member(d, "items");
        if(items == nullptr || !items->IsArray()) return false;
        for(SizeType i = 0; i < items->Size(); i++) {
            const Value &v = (*items)[i];
            if(!v.IsObject()) continue; // tolerate non-object rows
            Item it;
            std::string mediaId;
            if(!getStr(v, "site", it.site) || it.site.empty()) continue; // no key, no row
            if(!getId(v, "id", it.id)) continue;
            getStrOrNull(v, "token", it.token);
            getStrOrNull(v, "media_id", mediaId);
            it.mediaId = mediaId;
            getStr(v, "title", it.title);
            getNonNegInt(v, "pages", it.pages);
            std::string state;
            if(getStr(v, "state", state))
                it.state = (state == "paused") ? "paused" : "active";
            getInt64(v, "ts", it.ts);
            getStr(v, "note", it.note);
            out.push_back(it);
        }
        // newest-first normalization (spec section 1.2: loads keep stored
        // order after the first normalize - a stable sort by ts desc)
        std::stable_sort(out.begin(), out.end(), [](const Item &a, const Item &b) {
            return a.ts > b.ts;
        });
        return true;
    }

    std::string serializeManifestJson(const std::vector<Item> &items) {
        std::string out = "{\"schema\":1,\"items\":[";
        for(size_t i = 0; i < items.size(); i++) {
            const Item &it = items[i];
            if(i) out += ',';
            out += "{\"site\":";
            appendEscaped(out, it.site);
            out += ",\"id\":";
            appendEscaped(out, it.id);
            // replay fields: null when empty (the spec example's shape)
            out += ",\"token\":";
            if(it.token.empty()) out += "null"; else appendEscaped(out, it.token);
            out += ",\"media_id\":";
            if(it.mediaId.empty()) out += "null"; else appendEscaped(out, it.mediaId);
            out += ",\"title\":";
            appendEscaped(out, it.title);
            out += ",\"pages\":";
            out += std::to_string(it.pages);
            out += ",\"state\":";
            appendEscaped(out, it.state);
            out += ",\"ts\":";
            out += std::to_string(it.ts);
            out += ",\"note\":";
            appendEscaped(out, it.note);
            out += "}";
        }
        out += "]}";
        return out;
    }

    // ---------------------------------------------------------------------
    // Manifest operations
    // ---------------------------------------------------------------------
    void insertItem(std::vector<Item> &items, const Item &item) {
        for(size_t i = 0; i < items.size(); i++) {
            if(items[i].site == item.site && items[i].id == item.id) {
                items[i] = item; // replace in place ...
                if(i != 0) {
                    Item moved = items[i];
                    items.erase(items.begin() + i);
                    items.insert(items.begin(), moved); // ... then move to front
                }
                return;
            }
        }
        items.insert(items.begin(), item); // newest-first insert
    }

    Item *findItem(std::vector<Item> &items, const std::string &site, const std::string &id) {
        for(size_t i = 0; i < items.size(); i++)
            if(items[i].site == site && items[i].id == id)
                return &items[i];
        return nullptr;
    }

    void removeItem(std::vector<Item> &items, const std::string &site, const std::string &id) {
        for(size_t i = 0; i < items.size(); i++) {
            if(items[i].site == site && items[i].id == id) {
                items.erase(items.begin() + i);
                return;
            }
        }
    }

    // ---------------------------------------------------------------------
    // Cache-slot probing
    // ---------------------------------------------------------------------
    std::string cacheDirFor(const Item &item) {
        return std::string("sdmc:/switch/ComicNX/comics/") + siteDirFor(item.site) +
               "/" + item.id + "/";
    }

    int siteIdForName(const std::string &siteName) {
        if(siteName == "e-hentai") return (int)site::SITE_EHENTAI;
        if(siteName == "nhentai") return (int)site::SITE_NHENTAI;
        return -1;
    }

    bool pageSlotCached(const Item &item, int page,
                        const std::function<bool(const std::string &)> &exists) {
        if(page < 1) return false;
        std::vector<std::string> cands =
            site::eh::cacheCandidates(cacheDirFor(item), std::to_string(page));
        for(size_t i = 0; i < cands.size(); i++)
            if(exists(cands[i])) return true;
        return false;
    }

    int countCachedPages(const Item &item,
                         const std::function<bool(const std::string &)> &exists) {
        if(item.pages <= 0) return 0;
        int done = 0;
        for(int p = 1; p <= item.pages; p++)
            if(pageSlotCached(item, p, exists)) done++;
        return done;
    }

    std::vector<int> missingPages(const Item &item,
                                  const std::function<bool(const std::string &)> &exists,
                                  size_t limit) {
        std::vector<int> miss;
        if(item.pages <= 0 || limit == 0) return miss;
        for(int p = 1; p <= item.pages && miss.size() < limit; p++)
            if(!pageSlotCached(item, p, exists)) miss.push_back(p);
        return miss;
    }

    // ---------------------------------------------------------------------
    // Failure-note formatting (texts mirror searchpath::statusMessage so
    // the manifest note reads like the listing error line; the curl detail
    // is capped at 60 chars so a long transport text can never bloat the
    // manifest - MainLayout caps its status detail the same way)
    // ---------------------------------------------------------------------
    std::string failureNote(bool transportOk, long httpStatus, const std::string &transportError) {
        if(!transportOk) {
            std::string note = "network error - connection stalled or lost";
            if(!transportError.empty()) {
                std::string d = transportError;
                if(d.size() > 60) d = d.substr(0, 60) + "...";
                note += ": " + d;
            }
            return note;
        }
        if(httpStatus == 429)
            return "rate-limited (HTTP 429) - retry later";
        return "server error (HTTP " + std::to_string(httpStatus) + ")";
    }

    // ---------------------------------------------------------------------
    // Scheduler state machine
    // ---------------------------------------------------------------------
    int Scheduler::firstUncachedPage(const Item &item,
                                     const std::function<bool(const std::string &)> &exists) const {
        for(int p = 1; p <= PROBE_SCAN_CAP; p++)
            if(!pageSlotCached(item, p, exists)) return p;
        return 0; // pathological probe set: bounded, skip the item
    }

    Scheduler::Plan Scheduler::plan(const std::function<bool(const std::string &)> &exists,
                                    size_t maxOutstanding, const Outstanding &outstanding) const {
        Plan plan;
        size_t used = outstanding.pages.size();
        if(used >= maxOutstanding) return plan; // queue-depth cap reached
        size_t budget = maxOutstanding - used;
        bool sameItem = !outstanding.site.empty() && !outstanding.id.empty();
        for(size_t i = 0; i < _items.size(); i++) {
            const Item &it = _items[i];
            if(it.state != "active") continue; // paused items wait for user action
            bool same = sameItem && outstanding.site == it.site && outstanding.id == it.id;
            if(it.pages > 0) {
                // known-total mode: missing pages ascending, up to budget
                std::vector<int> jobs;
                for(int p = 1; p <= it.pages && jobs.size() < budget; p++) {
                    if(same && outstanding.pages.count(p) != 0) continue; // already queued
                    if(pageSlotCached(it, p, exists)) continue;           // already on disk
                    jobs.push_back(p);
                }
                if(!jobs.empty()) {
                    plan.site = it.site;
                    plan.id = it.id;
                    plan.pages = std::move(jobs);
                    return plan;
                }
                // no missing work: the item is complete, try the next one
                continue;
            }
            // pages == 0: sequential-probe mode (spec section 4: the item
            // stays pending until the first resolve pass learns the count
            // from the grid chain). One probe job at a time: the first page
            // that is not cached yet; nothing while that probe is in flight.
            int probe = firstUncachedPage(it, exists);
            if(probe == 0) continue;
            if(same && outstanding.pages.count(probe) != 0) continue;
            plan.site = it.site;
            plan.id = it.id;
            plan.pages.push_back(probe);
            return plan;
        }
        return plan; // nothing to do (no active item with missing work)
    }

    bool Scheduler::onOutcome(const std::string &site, const std::string &id, int page, const Outcome &outcome) {
        Item *it = findItem(_items, site, id);
        if(it == nullptr) return false; // removed mid-flight: ignore
        if(outcome.ok) {
            // success: the page's failure budget is spent (it is cached now)
            _failures[key(site, id)].erase(page);
            // learned count applies as a LOWER bound (the e-hentai grid
            // chain learns the count batch by batch); pages == 0 items
            // become plannable once the count lands
            if(outcome.learnedPages > it->pages) {
                it->pages = outcome.learnedPages;
                return true;
            }
            return false;
        }
        int &fails = _failures[key(site, id)][page];
        fails++;
        if(fails < 2) return false; // retry once: the page stays a miss
        // second failure of one page ends the run for this item
        if(outcome.learnedPages > 0 && page > outcome.learnedPages) {
            // end-of-gallery: the resolve chain proved the gallery ends at
            // the learned count (the failed page is beyond it). Every page
            // up to the learned count already succeeded (single-flight, in
            // order), so pages := learned leaves the item complete.
            it->pages = outcome.learnedPages;
            it->note.clear();
            clearFailures(site, id);
            return true;
        }
        it->state = "paused";
        it->note = failureNote(outcome.transportOk, outcome.httpStatus, outcome.transportError);
        if(outcome.learnedPages > it->pages)
            it->pages = outcome.learnedPages;
        return true;
    }

    bool Scheduler::addOrReplace(const Item &item) {
        insertItem(_items, item);
        clearFailures(item.site, item.id); // fresh retry budgets
        return true;
    }

    bool Scheduler::resumeItem(const std::string &site, const std::string &id) {
        Item *it = findItem(_items, site, id);
        if(it == nullptr) return false;
        it->state = "active";
        it->note.clear();
        clearFailures(site, id); // a resumed run retries its failed pages
        return true;
    }

    bool Scheduler::pauseItem(const std::string &site, const std::string &id) {
        Item *it = findItem(_items, site, id);
        if(it == nullptr) return false;
        it->state = "paused";
        it->note.clear(); // user-initiated pause: no error note
        return true;
    }

    void Scheduler::remove(const std::string &site, const std::string &id) {
        removeItem(_items, site, id);
        clearFailures(site, id);
    }

    int Scheduler::failureBudgetUsed(const std::string &site, const std::string &id, int page) const {
        auto kIt = _failures.find(key(site, id));
        if(kIt == _failures.end()) return 0;
        auto pIt = kIt->second.find(page);
        if(pIt == kIt->second.end()) return 0;
        return pIt->second;
    }

} // namespace downloads
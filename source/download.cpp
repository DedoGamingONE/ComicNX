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
    // Item JSON schema (the envelope itself is the shared persist layer's:
    // rework card t_5641a061 - the device half loads/commits through
    // persist::loadStore/commitStore, STORE_DOWNLOADS)
    // ---------------------------------------------------------------------
    bool itemFromJson(const std::string &itemJson, Item &out) {
        out = Item(); // a failed parse must leave no partial row behind
        if(itemJson.empty()) return false;
        Document d;
        // length-explicit parse (the persist layer's rule): embedded NULs
        // cannot truncate the document
        d.Parse(itemJson.c_str(), itemJson.size());
        if(d.HasParseError()) return false;
        if(!d.IsObject()) return false;
        Item it;
        std::string mediaId;
        if(!getStr(d, "site", it.site) || it.site.empty()) return false; // no key, no row
        if(!getId(d, "id", it.id)) return false;
        getStrOrNull(d, "token", it.token);
        getStrOrNull(d, "media_id", mediaId);
        it.mediaId = mediaId;
        getStr(d, "title", it.title);
        getNonNegInt(d, "pages", it.pages);
        std::string state;
        if(getStr(d, "state", state))
            it.state = (state == "paused") ? "paused" : "active";
        getInt64(d, "ts", it.ts);
        getStr(d, "note", it.note);
        out = it;
        return true;
    }

    std::string itemToJson(const Item &it) {
        std::string out = "{";
        out += "\"site\":";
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

    OpenMode openModeFor(const Item &item,
                         const std::function<bool(const std::string &)> &exists) {
        // complete = known total AND every page 1..pages on disk (rework
        // card t_5641a061 gap 2: opening a completed gallery from My
        // Downloads must make zero network requests). An unknown total
        // (pages == 0) can never be proven complete: kNetwork.
        if(item.pages <= 0) return OpenMode::kNetwork;
        return countCachedPages(item, exists) == item.pages ? OpenMode::kCacheOnly
                                                            : OpenMode::kNetwork;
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
    int Scheduler::firstUncachedPageFrom(int fromPage, const Item &item,
                                         const std::function<bool(const std::string &)> &exists) const {
        for(int p = fromPage; p <= PROBE_SCAN_CAP; p++)
            if(!pageSlotCached(item, p, exists)) return p;
        return 0; // pathological probe set: bounded, skip the item
    }

    int Scheduler::lowerBound(const std::string &site, const std::string &id) const {
        auto it = _lowerBound.find(key(site, id));
        return it == _lowerBound.end() ? 0 : it->second;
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
            // pages == 0: the total is UNKNOWN (rework card t_5641a061
            // gap 1). The session-learned lower bound (the grid chain's
            // high-water mark) is NEVER treated as a final total:
            //  * nothing learned yet: sequential-probe mode - one job for
            //    the first uncached page (the resolve pass learns the
            //    grid chain's count from there);
            //  * bound learned: batch the missing pages 1..bound AND probe
            //    the first uncached page ABOVE the bound, so the chain
            //    keeps learning or proves the end - the item settles only
            //    via onOutcome's end-of-gallery proof, never by reaching
            //    the high-water mark.
            int lb = lowerBound(it.site, it.id);
            if(lb > 0) {
                std::vector<int> jobs;
                for(int p = 1; p <= lb && jobs.size() < budget; p++) {
                    if(same && outstanding.pages.count(p) != 0) continue; // already queued
                    if(pageSlotCached(it, p, exists)) continue;           // already on disk
                    jobs.push_back(p);
                }
                if(jobs.size() < budget) {
                    // continuation probe above the high-water mark
                    int probe = firstUncachedPageFrom(lb + 1, it, exists);
                    if(probe != 0 && !(same && outstanding.pages.count(probe) != 0))
                        jobs.push_back(probe);
                }
                if(!jobs.empty()) {
                    plan.site = it.site;
                    plan.id = it.id;
                    plan.pages = std::move(jobs);
                    return plan;
                }
                // bound fully cached and no probe available: next item
                continue;
            }
            // nothing learned yet: one sequential probe at a time (the
            // resolve pass learns the count from the grid chain)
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
            if(outcome.learnedPages <= 0) return false;
            if(it->pages == 0) {
                // unknown-total item (rework card t_5641a061 gap 1): the
                // learned count is the grid chain's high-water mark - a
                // session-scoped LOWER bound, never the final total. The
                // manifest item is NOT touched (no commit): planning
                // continues past the bound until end-of-gallery is proven.
                int &lb = _lowerBound[key(site, id)];
                if(outcome.learnedPages > lb) lb = outcome.learnedPages;
                return false;
            }
            // known-total item: a higher learned count corrects the
            // advisory total (the manifest changes)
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
        int lb = lowerBound(site, id);
        int proven = outcome.learnedPages > lb ? outcome.learnedPages : lb;
        if(it->pages == 0 && outcome.endProofCount > 0 &&
           outcome.endProofCount == proven && page > proven) {
            // END-OF-GALLERY PROOF (rework cards t_5641a061 gap 1 +
            // t_78b5136b, re-count rework t_269bace8): the outcome carries
            // the adapter's explicit clamp proof AND that proof is bound
            // to the CURRENT high-water count - it settles exactly the
            // count it proved. Proof from a LOWER (superseded) count is
            // stale: a later grid-chain advance invalidated it, so the
            // total is not proven and this stays a plain double failure.
            // The requested page is beyond every learned count, and every
            // page up to the proven count already succeeded (single-flight,
            // in order), so pages := proven leaves the item complete and
            // active - the total becomes KNOWN for the first time (this is
            // the only settle path for unknown-total items).
            it->pages = proven;
            it->note.clear();
            clearFailures(site, id);
            _lowerBound.erase(key(site, id)); // the bound is superseded by the total
            return true;
        }
        it->state = "paused";
        it->note = failureNote(outcome.transportOk, outcome.httpStatus, outcome.transportError);
        // G5-rework (t_78b5136b): the higher-learned-count correction applies
        // to KNOWN-total items only. For an unknown total (pages == 0) a
        // generic failure - one without clamp proof, or one at a page that
        // is not beyond every learned count - must NOT convert the learned
        // lower bound into a final total: the total stays unknown and the
        // item waits paused until the user resumes it.
        if(it->pages > 0 && outcome.learnedPages > it->pages)
            it->pages = outcome.learnedPages;
        return true;
    }

    bool Scheduler::addOrReplace(const Item &item) {
        insertItem(_items, item);
        clearFailures(item.site, item.id);   // fresh retry budgets
        _lowerBound.erase(key(item.site, item.id)); // fresh unknown total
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
        _lowerBound.erase(key(site, id));
    }

    int Scheduler::failureBudgetUsed(const std::string &site, const std::string &id, int page) const {
        auto kIt = _failures.find(key(site, id));
        if(kIt == _failures.end()) return 0;
        auto pIt = kIt->second.find(page);
        if(pIt == kIt->second.end()) return 0;
        return pIt->second;
    }

} // namespace downloads
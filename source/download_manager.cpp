// Device half of the download manager - see include/download_manager.hpp.
// All UI-thread state (g_sched, g_outBySeq) is touched by exactly one
// thread; the only worker-thread entry point is prepareComic, and its
// cache is mutex-guarded so the seam stays honest.
#include "download_manager.hpp"

#include "comicnx.hpp"
#include "fs.hpp"
#include "net_queue.hpp"
#include "site.hpp"
#include "web.hpp"

#include <cstdio>
#include <map>
#include <mutex>
#include <time.h>

namespace dlmgr {
namespace {

    const char *MANIFEST_PATH = "sdmc:/switch/ComicNX/downloads.json";
    const char *STORAGE_ROOT = "sdmc:/switch/ComicNX/";

    downloads::Scheduler g_sched;
    bool g_inited = false;

    // Outstanding DL_PAGE jobs: seq -> (item key, page). The plan() call
    // gets a per-item view (single-flight: at most one item's jobs exist at
    // a time); the jobActive() reconciliation re-plans vanished jobs
    // instead of letting a stale outstanding entry eat the queue-depth
    // budget forever. UI thread only.
    struct OutJob { std::string site; std::string id; int page; };
    std::map<int, OutJob> g_outBySeq;

    // Session-cached nhentai detail enrichment (worker thread only).
    std::mutex g_enrichM;
    std::map<std::string, model::comic> g_enriched;

    bool fileExistsFn(const std::string &path) { return fs::fileExists(path); }

    long long nowTs() { return (long long)time(nullptr); }

    // Read the whole manifest file; false when absent/unreadable.
    bool readFileAll(const std::string &path, std::string &out) {
        FILE *f = fopen(path.c_str(), "rb");
        if(!f) return false;
        char buf[4096];
        size_t n;
        while((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
        fclose(f);
        return true;
    }

    // Storage corruption policy (spec section 1.2): the corrupt bytes are
    // kept as <file>.bad.<n> (first free n, 1..9) BEFORE the next commit
    // rewrite; the manifest itself then loads EMPTY.
    void backupCorruptManifest() {
        for(int n = 1; n <= 9; n++) {
            std::string bad = std::string(MANIFEST_PATH) + ".bad." + std::to_string(n);
            if(!fs::fileExists(bad)) {
                if(fs::renameFile(MANIFEST_PATH, bad)) {
                    PRINTF("WARN: downloads.json corrupt - kept as %s\n", bad.c_str());
                }
                return;
            }
        }
        PRINTF("WARN: downloads.json corrupt and all .bad backups exist - loading empty\n");
    }

    void loadManifest() {
        std::string json;
        std::vector<downloads::Item> items;
        if(readFileAll(MANIFEST_PATH, json)) {
            if(!downloads::parseManifestJson(json, items)) {
                PRINTF("WARN: downloads.json failed schema validation - loading empty\n");
                backupCorruptManifest();
                items.clear();
            }
        }
        g_sched.setItems(items);
        PRINTF("INFO: download manifest loaded: %d item(s)\n", (int)items.size());
    }

    // Atomic commit: write X.tmp, rename over X (spec section 1.2 commit
    // policy). Called on manifest CHANGE points only (item add/remove/
    // resume/pause, a page count learned, a pause-after-retries) - never
    // per completed page.
    void commitManifest() {
        fs::mkpath(STORAGE_ROOT);
        std::string tmp = std::string(MANIFEST_PATH) + ".tmp";
        std::string json = downloads::serializeManifestJson(g_sched.items());
        if(!fs::writeFile(tmp, json)) {
            PRINTF("ERROR: download manifest commit: write failed (%s)\n", tmp.c_str());
            return;
        }
        if(!fs::renameFile(tmp, MANIFEST_PATH)) {
            PRINTF("ERROR: download manifest commit: rename failed\n");
            fs::deleteFile(tmp);
        }
    }

    // Rebuild the model::comic a manifest item resolves through (the
    // replay fields: e-hentai token, nhentai media id).
    model::comic comicForItem(const downloads::Item &item) {
        model::comic c;
        c.site = downloads::siteIdForName(item.site);
        c.id = item.id;
        c.token = item.token;
        c.mediaId = item.mediaId;
        c.name = item.title;
        c.pages = item.pages;
        return c;
    }

} // namespace

    void init() {
        if(g_inited) return;
        g_inited = true;
        fs::mkpath(STORAGE_ROOT);
        loadManifest();
        // Resume is desired-state replay: plan() probes cache slots and
        // enqueues only misses; completed pages never re-fetch. Paused
        // items wait for the user (My Downloads resume action).
    }

    void pump() {
        if(!g_inited) return;
        // 1. apply completed DL_PAGE results (this is the only consumer of
        //    the kind; seq -> item/page comes from the tracker).
        netq::Result res;
        while(netq::poll(netq::JobKind::DL_PAGE, res)) {
            std::map<int, OutJob>::iterator oIt = g_outBySeq.find(res.seq);
            if(oIt == g_outBySeq.end())
                continue; // orphan result (reconciled or stale): ignore
            downloads::Scheduler::Outcome outcome;
            outcome.ok = res.ok;
            outcome.learnedPages = res.learnedPages;
            outcome.transportOk = res.transportError.empty();
            outcome.httpStatus = res.httpStatus;
            outcome.transportError = res.transportError;
            bool changed = g_sched.onOutcome(oIt->second.site, oIt->second.id,
                                             oIt->second.page, outcome);
            g_outBySeq.erase(oIt);
            if(changed) commitManifest();
        }
        // 2. reconcile vanished jobs: a DL_PAGE job that is neither pending
        //    nor in flight can never report (purged or backlog-dropped), so
        //    its page re-enters the plan instead of eating the queue-depth
        //    budget forever. (Completed jobs are consumed by step 1 in the
        //    same pump, so this never races a delivered result.)
        for(std::map<int, OutJob>::iterator it = g_outBySeq.begin(); it != g_outBySeq.end(); ) {
            if(!netq::jobActive(it->first)) {
                PRINTF("INFO: download page job %d vanished - re-planned\n", it->first);
                it = g_outBySeq.erase(it);
            } else {
                ++it;
            }
        }
        // 3. plan + enqueue. Single-flight gate: while one item's jobs are
        //    outstanding, only that item's refill is planned; a plan for a
        //    DIFFERENT item defers until the current one drains (netq has
        //    no per-job cancel, so the conservative drain keeps the
        //    one-item-in-flight and queue-depth contracts honest).
        downloads::Scheduler::Outstanding outstanding;
        if(!g_outBySeq.empty()) {
            std::map<int, OutJob>::const_iterator first = g_outBySeq.begin();
            outstanding.site = first->second.site;
            outstanding.id = first->second.id;
            for(std::map<int, OutJob>::const_iterator it = g_outBySeq.begin();
                it != g_outBySeq.end(); ++it) {
                if(it->second.site == outstanding.site && it->second.id == outstanding.id)
                    outstanding.pages.insert(it->second.page);
            }
        }
        downloads::Scheduler::Plan plan = g_sched.plan(
            fileExistsFn, downloads::MAX_PENDING_DOWNLOAD_JOBS, outstanding);
        if(plan.pages.empty()) return;
        if(!outstanding.site.empty() &&
           (plan.site != outstanding.site || plan.id != outstanding.id))
            return; // the next item waits for this one to drain
        downloads::Item *item = downloads::findItem(g_sched.items(), plan.site, plan.id);
        if(item == nullptr) return;
        model::comic c = comicForItem(*item);
        for(size_t i = 0; i < plan.pages.size(); i++) {
            int page = plan.pages[i];
            int seq = netq::enqueueDownloadPage(c, page);
            OutJob oj;
            oj.site = plan.site;
            oj.id = plan.id;
            oj.page = page;
            g_outBySeq[seq] = oj;
        }
        PRINTF("INFO: download manager: enqueued %d page job(s) for %s %s\n",
               (int)plan.pages.size(), plan.site.c_str(), plan.id.c_str());
    }

    bool addComic(const model::comic &comic) {
        if(!g_inited) init();
        if(comic.id.empty()) return false;
        downloads::Item item;
        item.site = site::siteName((site::SiteId)comic.site);
        item.id = comic.id;
        item.token = comic.token;
        item.mediaId = comic.mediaId;
        item.title = comic.name;
        item.pages = comic.pages; // advisory; 0 = learn from the first resolve pass
        item.state = "active";
        item.ts = nowTs();
        bool changed = g_sched.addOrReplace(item);
        if(changed) commitManifest();
        return changed;
    }

    bool resumeItem(const std::string &site, const std::string &id) {
        if(!g_inited) init();
        bool changed = g_sched.resumeItem(site, id);
        if(changed) commitManifest();
        return changed;
    }

    bool pauseItem(const std::string &site, const std::string &id) {
        if(!g_inited) init();
        bool changed = g_sched.pauseItem(site, id);
        if(changed) commitManifest();
        return changed;
    }

    bool removeItem(const std::string &site, const std::string &id) {
        if(!g_inited) init();
        g_sched.remove(site, id);
        commitManifest();
        // Outstanding jobs for the removed item keep running to completion
        // (their outcomes are ignored: onOutcome returns false for items no
        // longer in the manifest); the tracker drains them normally.
        return true;
    }

    const std::vector<downloads::Item> &items() { return g_sched.items(); }

    int donePages(const downloads::Item &item) {
        return downloads::countCachedPages(item, fileExistsFn);
    }

    model::comic prepareComic(const model::comic &comic) {
        // e-hentai needs only the replay fields (gid + gallery token); the
        // resolution chain fetches what it lacks. nhentai needs the
        // per-page extensions (mediaFType) that ONLY the detail endpoint
        // carries: fetch once per gallery per session, cache, reuse.
        if(comic.site != (int)site::SITE_NHENTAI || comic.id.empty() ||
           comic.mediaFType.size() > 1)
            return comic;
        std::string key = comic.id;
        {
            std::lock_guard<std::mutex> lk(g_enrichM);
            std::map<std::string, model::comic>::iterator it = g_enriched.find(key);
            if(it != g_enriched.end()) return it->second;
        }
        model::comic c = comic;
        if(web::fetchComicDetail(c)) {
            std::lock_guard<std::mutex> lk(g_enrichM);
            g_enriched[key] = c;
            return c;
        }
        return c; // failed: do not cache the failure; a later job retries
    }

} // namespace dlmgr
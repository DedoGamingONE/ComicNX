// Device half of the download manager - see include/download_manager.hpp.
// All UI-thread state (g_sched, g_outBySeq) is touched by exactly one
// thread; the only worker-thread entry point is prepareComic, and its
// cache is mutex-guarded so the seam stays honest.
#include "download_manager.hpp"

#include "comicnx.hpp"
#include "fs.hpp"
#include "net_queue.hpp"
#include "persist.hpp"
#include "site.hpp"
#include "web.hpp"

#include <cstdio>
#include <map>
#include <mutex>
#include <time.h>

namespace dlmgr {
namespace {

    const char *STORAGE_ROOT = "sdmc:/switch/ComicNX/";

    downloads::Scheduler g_sched;
    bool g_inited = false;
    ProgressMailbox g_progress;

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

    bool fileExistsFn(const std::string &path) { return fs::imageCacheFilePresent(path); }

    void emitAllProgress() {
        int position = 0;
        const std::vector<downloads::Item> &all = g_sched.items();
        for(size_t i = 0; i < all.size(); ++i) {
            if(all[i].state != "active") continue;
            ++position;
            ProgressEvent event;
            event.site = all[i].site;
            event.id = all[i].id;
            event.title = all[i].title;
            event.imagesTotal = all[i].pages > 0 ? all[i].pages : g_sched.lowerBound(all[i].site, all[i].id);
            event.imagesDone = event.imagesTotal > 0 ? donePages(all[i]) : 0;
            event.queuePosition = position;
            g_progress.publish(event);
        }
    }

    long long nowTs() { return (long long)time(nullptr); }

    // G0 (spec section 1) + rework (card t_5641a061): the manifest file
    // goes through the SHARED persistence layer (persist::loadStore /
    // persist::commitStore, STORE_DOWNLOADS) - the envelope, the schema/
    // corruption policy (a corrupt original is kept as downloads.json.bad.<n>
    // before the rewrite) and the atomic tmp+rename commit are the shared
    // implementation every store uses. This module owns only the item
    // schema (downloads::itemToJson/itemFromJson), schema and note field
    // included. loadStore already applies the newest-first normalize.
    void loadManifest() {
        std::vector<std::string> rawItems;
        persist::loadState st = persist::loadStore(persist::STORE_DOWNLOADS, rawItems);
        std::vector<downloads::Item> items;
        for(size_t i = 0; i < rawItems.size(); i++) {
            downloads::Item it;
            if(downloads::itemFromJson(rawItems[i], it))
                items.push_back(it);
            else
                PRINTF("WARN: downloads.json: skipping an unusable item row\n");
        }
        g_sched.setItems(items);
        PRINTF("INFO: download manifest loaded: %d item(s) (load state %d)\n",
               (int)items.size(), (int)st);
    }

    // Commit the manifest through the shared layer (the corrupt-original
    // .bad backup goes first when one is pending, then the atomic tmp+
    // rename; a failed commit keeps the in-memory state for the session).
    // Called on manifest CHANGE points only (item add/remove/resume/pause,
    // a settled page count, a pause-after-retries) - never per page.
    void commitManifest() {
        std::vector<std::string> itemStrings;
        itemStrings.reserve(g_sched.items().size());
        for(size_t i = 0; i < g_sched.items().size(); i++)
            itemStrings.push_back(downloads::itemToJson(g_sched.items()[i]));
        if(!persist::commitStore(persist::STORE_DOWNLOADS, itemStrings))
            PRINTF("WARN: download manifest commit failed (the state stays in memory for this session)\n");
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
            // G5-rework (t_78b5136b, re-count rework t_269bace8): carry the
            // adapter's count-bound end-of-gallery proof through to the
            // scheduler.
            outcome.endProofCount = res.endProofCount;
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
        if(plan.pages.empty()) {
            emitAllProgress();
            return;
        }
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
        emitAllProgress();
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

    bool pollProgress(ProgressEvent &event) { return g_progress.poll(event); }

    const std::vector<downloads::Item> &items() { return g_sched.items(); }

    int donePages(const downloads::Item &item) {
        // count against the KNOWN total, else the session-learned lower
        // bound (rework card t_5641a061 gap 1: unknown-total items show
        // progress against the grid chain's high-water mark)
        int total = item.pages;
        if(total <= 0) total = g_sched.lowerBound(item.site, item.id);
        if(total <= 0) return 0;
        downloads::Item probeItem = item;
        probeItem.pages = total;
        return downloads::countCachedPages(probeItem, fileExistsFn);
    }

    int lowerBound(const std::string &site, const std::string &id) {
        return g_sched.lowerBound(site, id);
    }

    downloads::OpenMode openMode(const downloads::Item &item) {
        return downloads::openModeFor(item, fileExistsFn);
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
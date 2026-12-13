// Device executor for the async network queue — see netq_device.hpp.
// Runs ONLY on the netq worker thread: every call below may block (bounded
// swurl transfers, paced e-hentai resolution chains) without touching the
// UI/input/render thread (D1 RC-1).
#include "netq_device.hpp"
#include "download_manager.hpp"
#include "web.hpp"
#include "site.hpp"
#include "search_path.hpp"
#include "fs.hpp"
#include <Swurl.hpp>

namespace netq_device {

    netq::Result executor(const netq::Job& job) {
        netq::Result res;
        res.kind = job.kind;
        res.seq = job.seq;
        switch (job.kind) {
        case netq::JobKind::LISTING: {
            // The adapter does the fetch (URL builders + parse + explicit
            // classification all live in the host-tested pure modules now).
            // G4 (t_509ca024): the request carries the persisted hide-AI
            // setting (copied on the UI thread when the job was enqueued),
            // so the worker thread still never touches the settings store.
            model::page p = site::adapterFor(job.site)->search(
                job.req.query, job.req.pageNo, job.req.popular, job.req.tagId,
                job.req.aiExclude, job.req.englishOnly);
            res.page = p;
            res.httpStatus = p.httpStatus;
            res.transportError = p.statusDetail;
            // job-level ok = a usable listing arrived; NO_RESULTS is a
            // SUCCESSFUL fetch with an empty envelope — consumers branch on
            // page.status, not on ok (RC-2: the two must stay distinguishable).
            res.ok = (p.status == model::fetchStatus::OK);
            break;
        }
        case netq::JobKind::DETAIL: {
            // fetchComicDetail mutates its comic argument in place and
            // returns false for e-hentai comics (no detail endpoint) and on
            // any fetch/parse failure — the UI treats false as "degrade to
            // the list-derived data", exactly the pre-D1 behavior, minus the
            // blocked input thread.
            model::comic c = job.comic;
            res.ok = web::fetchComicDetail(c);
            res.comic = c;
            break;
        }
        case netq::JobKind::IMG_DOWNLOAD: {
            // downloadFile paces via the site adapter's throttle and returns
            // false when a valid file already exists (cache hit). Validate
            // the image header either way so corrupt files remain misses.
            web::downloadFile(job.url, job.localPath, job.site);
            bool exists = fs::imageCacheFilePresent(job.localPath);
            res.ok = exists;
            res.path = exists ? job.localPath : std::string();
            break;
        }
        case netq::JobKind::IMG_RESOLVE: {
            // full cache-first resolve chain (adapter URL resolution +
            // immediate paced download for short-TTL signed URLs)
            std::string p = web::getPath(job.comic, job.page, job.thumb);
            res.ok = !p.empty();
            res.path = p;
            break;
        }
        case netq::JobKind::DL_PAGE: {
            // G5: full-gallery download manager page job. prepareComic
            // fills the nhentai per-page extensions ONCE per gallery per
            // session (the detail endpoint is the only source of
            // mediaFType; a manifest-only comic would otherwise re-fetch
            // the detail for EVERY page job).
            model::comic c = dlmgr::prepareComic(job.comic);
            web::pageDownload oc = web::downloadPage(c, job.page);
            res.ok = !oc.path.empty();
            res.path = oc.path;
            res.httpStatus = oc.httpStatus;
            res.transportError = oc.transportError;
            // the adapter-learned gallery page count (the e-hentai grid-
            // token chain): the scheduler applies it as a lower bound and
            // detects the end-of-gallery case. The resolution chain ran on
            // THIS thread inside downloadPage, so its state is current.
            res.learnedPages = site::adapterFor(job.site)->learnedPageCount(c);
            // G5-rework (t_78b5136b, re-count rework t_269bace8): explicit
            // end-of-gallery proof from the parse-proven grid clamp, bound
            // to its exact count (never set for a bare failure).
            res.endProofCount = oc.endProofCount;
            break;
        }
        }
        return res;
    }

    void init() {
        netq::init(executor);
        // D1 (RC-1): snappy exit — netq::shutdown() raises the abort flag
        // and swurl's curl progress hook cuts any in-flight transfer short
        // (CURLE_ABORTED_BY_FUNC) instead of waiting out the bounded but
        // potentially long transfer timeouts.
        swurl::SessionManager::shouldAbort = []() { return netq::abortRequested(); };
    }
}
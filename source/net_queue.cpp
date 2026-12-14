// Async network job queue — see include/net_queue.hpp for the contract.
// Pure C++17 mechanics (thread/mutex/deque); the I/O is the injected
// Executor, so this file compiles and is unit-tested on a host too
// (tests/net_queue_test.cpp wires a fake executor).
#include "net_queue.hpp"
#include "reader_prefetch.hpp"

#include <algorithm>

namespace netq {
namespace {

    // Bounded backlog: a flood of image jobs (fast scrolling) must not grow
    // the queue without limit. On overflow the OLDEST pending job is dropped
    // (the UI re-issues image jobs on demand, so a dropped job degrades to a
    // missing icon/page until the next interaction, never a hang). Listings
    // are never dropped — they are superseded at enqueue instead.
    const size_t MAX_PENDING = 64;
    // Completed-but-unpolled results are also bounded: a consumer that stops
    // polling (screen left) must not leak memory. Oldest results are stale
    // by definition once the backlog grows this far.
    const size_t MAX_DONE = 128;

    struct State {
        std::mutex m;
        std::condition_variable cv;
        std::deque<Job> pending;
        std::deque<Result> done;
        // G5 (t_41a1cfee): seqs the worker is executing right now. With
        // `pending` it defines jobActive(): the download manager reconciles
        // its outstanding-job tracking against it, so a purged or
        // backlog-dropped page job re-enters the plan instead of stalling
        // the queue-depth budget. A job leaves the set when its result is
        // pushed to `done` (same lock section).
        std::set<int> inFlight;
        int nextSeq = 1;
        bool started = false;
        bool stopped = false;
        Executor exec; // set in init() before the worker starts; immutable after
        std::thread worker;
        std::atomic<bool> abort{false};
    };

    State& state() {
        static State s;
        return s;
    }

    void workerLoop() {
        State& s = state();
        for (;;) {
            Job job;
            {
                std::unique_lock<std::mutex> lk(s.m);
                s.cv.wait(lk, [&]() { return s.stopped || !s.pending.empty(); });
                if (s.stopped) return; // shutdown: drop whatever is still queued
                // Interactive work runs before speculative reader pages and
                // DL_PAGE jobs. A DL_PAGE job (download-manager page work) is
                // picked only when no other job is pending, preserving the
                // existing interactive-first queue-depth rule.
                size_t pick = 0;
                bool foundInteractive = false;
                for (size_t i = 0; i < s.pending.size(); i++) {
                    const Job& candidate = s.pending[i];
                    if (candidate.kind != JobKind::DL_PAGE && !candidate.prefetch) {
                        pick = i;
                        foundInteractive = true;
                        break;
                    }
                }
                if (!foundInteractive) {
                    for (size_t i = 0; i < s.pending.size(); i++) {
                        if (s.pending[i].kind != JobKind::DL_PAGE) { pick = i; break; }
                    }
                }
                job = s.pending[pick];
                s.pending.erase(s.pending.begin() + (std::ptrdiff_t)pick);
                s.inFlight.insert(job.seq); // jobActive() truth: pending OR in flight
            }
            // The Executor runs WITHOUT the lock held: the main thread keeps
            // enqueuing and polling while I/O is in flight (RC-1: nothing on
            // the UI thread ever waits on the network).
            Result res = s.exec(job);
            // Enforce identity fields (a sloppy executor can't mislabel):
            res.kind = job.kind;
            res.seq = job.seq;
            {
                std::lock_guard<std::mutex> lk(s.m);
                if (s.done.size() >= MAX_DONE) s.done.pop_front();
                s.done.push_back(res);
                s.inFlight.erase(job.seq); // result is now in `done` until polled
            }
        }
    }

    // Caller holds s.m. Drops the oldest pending job when at capacity.
    void pushPending(State& s, const Job& j) {
        while (s.pending.size() >= MAX_PENDING) s.pending.pop_front();
        s.pending.push_back(j);
    }

    void removeReaderPrefetchLocked(State& s) {
        s.pending.erase(std::remove_if(s.pending.begin(), s.pending.end(),
            [](const Job& job) {
                return job.kind == JobKind::IMG_RESOLVE && job.prefetch;
            }), s.pending.end());
    }

    std::vector<int> addReaderPrefetchLocked(State& s, const model::comic& comic,
                                              const std::vector<int>& pages) {
        std::vector<int> seqs;
        std::set<int> uniquePages;
        for (int page : pages) {
            if (page < 1 || !uniquePages.insert(page).second)
                continue;
            if (seqs.size() >= static_cast<size_t>(readerprefetch::LOOKAHEAD_PAGES) ||
                s.pending.size() >= MAX_PENDING)
                break;

            Job job;
            job.kind = JobKind::IMG_RESOLVE;
            job.seq = s.nextSeq++;
            job.site = static_cast<site::SiteId>(comic.site);
            job.comic = comic;
            job.page = page;
            job.prefetch = true;
            s.pending.push_back(job);
            seqs.push_back(job.seq);
        }
        return seqs;
    }

} // namespace

void init(Executor exec) {
    State& s = state();
    std::lock_guard<std::mutex> lk(s.m);
    if (s.started && !s.stopped) return; // already running
    s.exec = exec;
    s.pending.clear();
    s.done.clear();
    s.stopped = false;
    s.abort.store(false);
    s.started = true;
    s.worker = std::thread(workerLoop);
}

void shutdown() {
    State& s = state();
    {
        std::lock_guard<std::mutex> lk(s.m);
        if (!s.started) return;
        s.stopped = true;
        // Cut any in-flight transfer short: the device wires this flag into
        // swurl's curl progress callback, so exit does NOT wait out bounded-
        // but-long transfer timeouts (snappy B/+/- exit under RC-1).
        s.abort.store(true);
        s.cv.notify_all();
    }
    if (s.worker.joinable()) s.worker.join();
}

bool running() {
    State& s = state();
    return s.started && !s.stopped;
}

bool abortRequested() {
    return state().abort.load();
}

int enqueueListing(site::SiteId siteId, const searchpath::listingRequest& req) {
    State& s = state();
    std::lock_guard<std::mutex> lk(s.m);
    // Priority/supersede semantics: the newest listing intent replaces ALL
    // queued interactive work. Pending listings are stale by definition, and
    // pending image/detail jobs belong to screens that are no longer active
    // (only MainLayout enqueues listings). The newest search always wins.
    // G5 (t_41a1cfee) exception: DL_PAGE jobs SURVIVE - they are
    // desired-state download work owned by the download manager, not screen
    // work, and the worker's interactive-first selection means a listing
    // never queues behind them anyway. Purging them would orphan the
    // manager's outstanding-job tracking (no result would ever arrive for a
    // purged job), stalling downloads until relaunch.
    std::deque<Job> dlJobs;
    for (const Job& j : s.pending)
        if (j.kind == JobKind::DL_PAGE) dlJobs.push_back(j);
    s.pending.clear();
    for (const Job& j : dlJobs) pushPending(s, j);
    Job j;
    j.kind = JobKind::LISTING;
    j.seq = s.nextSeq++;
    j.site = siteId;
    j.req = req;
    pushPending(s, j);
    s.cv.notify_all();
    return j.seq;
}

int enqueueDetail(model::comic comic) {
    State& s = state();
    std::lock_guard<std::mutex> lk(s.m);
    Job j;
    j.kind = JobKind::DETAIL;
    j.seq = s.nextSeq++;
    j.comic = std::move(comic);
    pushPending(s, j);
    s.cv.notify_all();
    return j.seq;
}

int enqueueImageDownload(const std::string& url, const std::string& localPath, site::SiteId siteId) {
    State& s = state();
    std::lock_guard<std::mutex> lk(s.m);
    Job j;
    j.kind = JobKind::IMG_DOWNLOAD;
    j.seq = s.nextSeq++;
    j.site = siteId;
    j.url = url;
    j.localPath = localPath;
    pushPending(s, j);
    s.cv.notify_all();
    return j.seq;
}

int enqueueImageResolve(model::comic comic, int page, bool thumb) {
    State& s = state();
    std::lock_guard<std::mutex> lk(s.m);
    Job j;
    j.kind = JobKind::IMG_RESOLVE;
    j.seq = s.nextSeq++;
    j.site = (site::SiteId)comic.site;
    j.comic = std::move(comic);
    j.page = page;
    j.thumb = thumb;
    pushPending(s, j);
    s.cv.notify_all();
    return j.seq;
}

int enqueueReaderPage(model::comic comic, int page,
                      const std::vector<int>& prefetchPages) {
    State& s = state();
    std::lock_guard<std::mutex> lk(s.m);
    removeReaderPrefetchLocked(s);
    Job job;
    job.kind = JobKind::IMG_RESOLVE;
    job.seq = s.nextSeq++;
    job.site = static_cast<site::SiteId>(comic.site);
    job.comic = std::move(comic);
    job.page = page;
    pushPending(s, job);
    addReaderPrefetchLocked(s, job.comic, prefetchPages);
    s.cv.notify_all();
    return job.seq;
}

std::vector<int> retargetReaderPrefetch(const model::comic& comic,
                                        const std::vector<int>& pages) {
    State& s = state();
    std::lock_guard<std::mutex> lk(s.m);
    removeReaderPrefetchLocked(s);
    std::vector<int> seqs = addReaderPrefetchLocked(s, comic, pages);
    if (!seqs.empty())
        s.cv.notify_all();
    return seqs;
}

void cancelReaderPrefetch() {
    State& s = state();
    std::lock_guard<std::mutex> lk(s.m);
    removeReaderPrefetchLocked(s);
}

// G5 (t_41a1cfee): full-gallery download manager page job. Same mechanics
// as the other image jobs, with two listing-supersede exceptions: DL_PAGE
// jobs SURVIVE enqueueListing's purge (desired-state work owned by the
// download manager, not screen work), and the worker runs interactive jobs
// before them (interactive work slots in between download pages). The
// manager reconciles its outstanding tracking with netq::jobActive(), so a
// backlog-dropped job re-enters the plan instead of stalling the
// queue-depth budget. The download manager is the only producer/consumer.
int enqueueDownloadPage(model::comic comic, int page) {
    State& s = state();
    std::lock_guard<std::mutex> lk(s.m);
    Job j;
    j.kind = JobKind::DL_PAGE;
    j.seq = s.nextSeq++;
    j.site = (site::SiteId)comic.site;
    j.comic = std::move(comic);
    j.page = page;
    pushPending(s, j);
    s.cv.notify_all();
    return j.seq;
}

bool poll(JobKind kind, Result& out) {
    State& s = state();
    std::lock_guard<std::mutex> lk(s.m);
    for (auto it = s.done.begin(); it != s.done.end(); ++it) {
        if (it->kind == kind) {
            out = *it;
            s.done.erase(it);
            return true;
        }
    }
    return false;
}

size_t pendingCount() {
    State& s = state();
    std::lock_guard<std::mutex> lk(s.m);
    return s.pending.size();
}

// G5 (t_41a1cfee): queued or in flight (see include/net_queue.hpp).
bool jobActive(int seq) {
    State& s = state();
    std::lock_guard<std::mutex> lk(s.m);
    for (const Job& j : s.pending)
        if (j.seq == seq) return true;
    return s.inFlight.count(seq) != 0;
}

size_t doneCount() {
    State& s = state();
    std::lock_guard<std::mutex> lk(s.m);
    return s.done.size();
}

} // namespace netq
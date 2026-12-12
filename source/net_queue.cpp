// Async network job queue — see include/net_queue.hpp for the contract.
// Pure C++17 mechanics (thread/mutex/deque); the I/O is the injected
// Executor, so this file compiles and is unit-tested on a host too
// (tests/net_queue_test.cpp wires a fake executor).
#include "net_queue.hpp"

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
                job = s.pending.front();
                s.pending.pop_front();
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
            }
        }
    }

    // Caller holds s.m. Drops the oldest pending job when at capacity.
    void pushPending(State& s, const Job& j) {
        while (s.pending.size() >= MAX_PENDING) s.pending.pop_front();
        s.pending.push_back(j);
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
    // queued work. Pending listings are stale by definition, and pending
    // image/detail jobs belong to screens that are no longer active (only
    // MainLayout enqueues listings). The newest search always wins.
    s.pending.clear();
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

// G5 (t_41a1cfee): full-gallery download manager page job. Same mechanics
// as the other image jobs; note the supersede rule of enqueueListing: a
// new browse intent PURGES pending DL_PAGE jobs too (interactive work
// slots in between pages), and the manager's periodic re-plan re-enqueues
// the cache misses - desired-state replay makes a purged job harmless.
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

size_t doneCount() {
    State& s = state();
    std::lock_guard<std::mutex> lk(s.m);
    return s.done.size();
}

} // namespace netq
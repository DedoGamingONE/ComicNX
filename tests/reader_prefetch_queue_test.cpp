#include "net_queue.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>

static int checks = 0;
static int failures = 0;

#define CHECK(condition, ...) do { \
    ++checks; \
    if (!(condition)) { \
        ++failures; \
        std::printf("FAIL (%s:%d): ", __FILE__, __LINE__); \
        std::printf(__VA_ARGS__); \
        std::printf("\n"); \
    } \
} while (0)

using namespace std::chrono;

static void sleepms(int ms) {
    std::this_thread::sleep_for(milliseconds(ms));
}

struct Recorder {
    std::atomic<int> delayMs{0};
    std::atomic<int> active{0};
    std::atomic<int> maxActive{0};
    std::mutex mutex;
    std::vector<netq::Job> jobs;

    netq::Result operator()(const netq::Job &job) {
        const int nowActive = ++active;
        int seenMax = maxActive.load();
        while (seenMax < nowActive && !maxActive.compare_exchange_weak(seenMax, nowActive)) {}
        {
            std::lock_guard<std::mutex> lock(mutex);
            jobs.push_back(job);
        }
        for (int waited = 0; waited < delayMs.load(); waited += 5) {
            if (netq::abortRequested()) break;
            sleepms(5);
        }
        --active;
        netq::Result result;
        result.ok = true;
        result.path = "/cache/page.webp";
        return result;
    }

    std::vector<netq::Job> snapshot() {
        std::lock_guard<std::mutex> lock(mutex);
        return jobs;
    }
};

static bool waitForCount(Recorder &recorder, size_t count, int timeoutMs = 5000) {
    const auto deadline = steady_clock::now() + milliseconds(timeoutMs);
    while (steady_clock::now() < deadline) {
        if (recorder.snapshot().size() >= count) return true;
        sleepms(2);
    }
    return recorder.snapshot().size() >= count;
}

static long positionOf(const std::vector<netq::Job> &jobs, int seq) {
    for (size_t i = 0; i < jobs.size(); ++i)
        if (jobs[i].seq == seq) return static_cast<long>(i);
    return -1;
}

static void testRetargetAndInteractivePriority() {
    Recorder recorder;
    recorder.delayMs = 30;
    netq::init([&recorder](const netq::Job &job) { return recorder(job); });

    model::comic blocker;
    blocker.id = "blocker";
    const int blockerSeq = netq::enqueueDetail(blocker);
    CHECK(waitForCount(recorder, 1), "blocking job started");

    model::comic gallery;
    gallery.id = "gallery";
    std::vector<int> oversized;
    for (int page = 2; page <= 30; ++page) oversized.push_back(page);
    const std::vector<int> stale = netq::retargetReaderPrefetch(gallery, oversized);
    CHECK(stale.size() == 5, "retarget clamps a caller to five queued pages");
    CHECK(netq::pendingCount() == 5, "first retarget has five pending pages");

    std::vector<int> newWindow;
    for (int page = 4; page <= 20; ++page) newWindow.push_back(page);
    const int currentPageSeq = netq::enqueueReaderPage(gallery, 3, newWindow);
    CHECK(netq::pendingCount() == 6, "current page and at most five retargeted pages are pending");
    bool allStaleInactive = true;
    for (int seq : stale) allStaleInactive = allStaleInactive && !netq::jobActive(seq);
    CHECK(allStaleInactive, "queued pages from the previous window are removed");
    CHECK(netq::jobActive(currentPageSeq), "interactive page turn is active");
    CHECK(waitForCount(recorder, 7), "blocker, current page and five prefetched pages complete");

    const std::vector<netq::Job> jobs = recorder.snapshot();
    CHECK(jobs.size() == 7, "only blocker, current page and the retargeted window ran");
    long firstPrefetchPosition = -1;
    for (size_t i = 0; i < jobs.size(); ++i)
        if (jobs[i].prefetch && jobs[i].page == 4) firstPrefetchPosition = static_cast<long>(i);
    CHECK(positionOf(jobs, currentPageSeq) >= 0 && firstPrefetchPosition >= 0 &&
          positionOf(jobs, currentPageSeq) < firstPrefetchPosition,
          "interactive page load runs before queued speculative work");
    bool sawExpectedPrefetch = true;
    for (int offset = 0; offset < 5; ++offset) {
        bool found = false;
        for (const netq::Job &job : jobs)
            if (job.prefetch && job.kind == netq::JobKind::IMG_RESOLVE &&
                job.page == 4 + offset) found = true;
        sawExpectedPrefetch = sawExpectedPrefetch && found;
    }
    CHECK(sawExpectedPrefetch, "the latest five-page window uses marked IMG_RESOLVE jobs");
    CHECK(positionOf(jobs, stale.front()) < 0, "stale speculative work never runs");
    CHECK(recorder.maxActive == 1, "prefetch shares the existing single-worker concurrency cap");

    netq::Result result;
    while (netq::poll(netq::JobKind::DETAIL, result)) {}
    while (netq::poll(netq::JobKind::IMG_RESOLVE, result)) {}
    netq::shutdown();
    CHECK(!netq::jobActive(blockerSeq), "completed blocker is inactive");
}

static void testCancelReaderPrefetch() {
    Recorder recorder;
    recorder.delayMs = 200;
    netq::init([&recorder](const netq::Job &job) { return recorder(job); });

    model::comic blocker;
    blocker.id = "blocker-cancel";
    netq::enqueueDetail(blocker);
    CHECK(waitForCount(recorder, 1), "cancellation blocker started");

    model::comic gallery;
    gallery.id = "cancel-gallery";
    const std::vector<int> seqs = netq::retargetReaderPrefetch(gallery, {2, 3, 4, 5, 6});
    netq::cancelReaderPrefetch();
    CHECK(netq::pendingCount() == 0, "leaving the reader removes queued prefetch jobs");
    bool allInactive = true;
    for (int seq : seqs) allInactive = allInactive && !netq::jobActive(seq);
    CHECK(allInactive, "cancelled prefetch sequences are inactive");
    CHECK(waitForCount(recorder, 1), "only the already-running blocker completes");
    CHECK(recorder.snapshot().size() == 1, "cancelled page jobs never start");

    netq::Result result;
    while (netq::poll(netq::JobKind::DETAIL, result)) {}
    netq::shutdown();
}

static void testPrefetchDoesNotEvictFullQueue() {
    Recorder recorder;
    recorder.delayMs = 1000;
    netq::init([&recorder](const netq::Job &job) { return recorder(job); });

    model::comic blocker;
    blocker.id = "blocker-full";
    netq::enqueueDetail(blocker);
    CHECK(waitForCount(recorder, 1), "full-queue blocker started");

    const int firstQueued = netq::enqueueImageDownload("https://example.test/0.webp", "/cache/0.webp", site::SITE_NHENTAI);
    for (int i = 1; i < 64; ++i)
        netq::enqueueImageDownload("https://example.test/" + std::to_string(i) + ".webp",
                                   "/cache/item.webp", site::SITE_NHENTAI);
    CHECK(netq::pendingCount() == 64, "ordinary queue remains at its existing 64-job cap");

    model::comic gallery;
    gallery.id = "full-gallery";
    const std::vector<int> accepted = netq::retargetReaderPrefetch(gallery, {2, 3, 4, 5, 6});
    CHECK(accepted.empty(), "speculative pages are skipped when the shared queue is full");
    CHECK(netq::pendingCount() == 64, "prefetch does not grow the shared queue");
    CHECK(netq::jobActive(firstQueued), "prefetch does not evict existing queued work");

    netq::shutdown();
}

int main() {
    testRetargetAndInteractivePriority();
    testCancelReaderPrefetch();
    testPrefetchDoesNotEvictFullQueue();
    std::printf("%s: %d checks, %d failures\n",
                failures == 0 ? "PASSED" : "FAILED", checks, failures);
    return failures == 0 ? 0 : 1;
}
